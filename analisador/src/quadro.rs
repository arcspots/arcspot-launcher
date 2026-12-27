//! Refaz o quadro pedido por pedido, sem desenhar, e separa ele em etapas.
//!
//! Uma etapa vai de uma troca do alvo principal até a próxima, como na linha do tempo e no
//! ArcspotRepetir. De cada uma sabemos o que ela lê e escreve, e daí sai quem depende de quem.

use std::collections::{BTreeMap, BTreeSet, HashSet};

use crate::formato::{Classe, Formato, Recurso, Superficie, bloco, funcao};
use crate::leitor::Campos;
use crate::shader;

type Resultado<T = ()> = Result<T, &'static str>;

#[derive(Debug, Default, Clone)]
pub struct Etapa {
    pub largura: u32,
    pub altura: u32,
    pub formato: Formato,
    pub pedidos: u32,
    pub desenhos: u32,
    pub limpezas: u32,
    pub copias: u32,
    pub triangulos: u64,
    /// As texturas que os shaders dela leem, sem contar as que só estavam ligadas.
    pub texturas: BTreeSet<u32>,
    pub shaders: BTreeSet<(u32, u32)>,
    pub escreve: BTreeSet<u32>,
    /// Cada alvo lido e a etapa que desenhou nele por último. Sem etapa, sobrou do quadro anterior.
    pub le_de: BTreeSet<(u32, Option<usize>)>,
    /// As etapas que leem o que esta fez.
    pub usada_por: BTreeSet<usize>,
    /// A próxima etapa que desenha por cima do que esta fez, sem apagar.
    pub segue_na: Option<usize>,
    /// Falso quando nada que chega na tela, nem no próximo quadro, saiu dela.
    pub aproveitada: bool,
    /// O que esta etapa apagou por inteiro antes de usar.
    apaga: HashSet<u32>,
    /// O que precisava estar pronto quando ela começou.
    precisa: HashSet<u32>,
}

impl Etapa {
    pub fn alvo(&self) -> String {
        if self.largura == 0 { "sem alvo".into() } else { format!("{}x{} {}", self.largura, self.altura, self.formato) }
    }

    /// O jogo troca de alvo muitas vezes sem fazer nada nele.
    pub fn faz_algo(&self) -> bool {
        self.desenhos + self.limpezas + self.copias > 0
    }
}

/// As etapas que desenham no mesmo tipo de alvo, somadas.
#[derive(Debug, Default, Clone, PartialEq, Eq)]
pub struct Grupo {
    pub alvo: String,
    pub etapas: u32,
    pub desenhos: u32,
    pub triangulos: u64,
}

#[derive(Debug, Default)]
pub struct Quadro {
    /// O id de um recurso é a posição dele mais um.
    pub recursos: Vec<Recurso>,
    pub etapas: Vec<Etapa>,
    pub textos: BTreeMap<String, String>,
    pub avisos: Vec<String>,
    /// O que o jogo reescreveu em buffers no meio do quadro.
    pub bytes_reescritos: u64,
}

impl Quadro {
    pub fn recurso(&self, id: u32) -> Option<&Recurso> {
        self.recursos.get(id.checked_sub(1)? as usize)
    }

    pub fn texto(&self, nome: &str) -> &str {
        self.textos.get(nome).map_or("?", String::as_str)
    }

    pub fn desenhos(&self) -> u32 {
        self.etapas.iter().map(|e| e.desenhos).sum()
    }

    pub fn triangulos(&self) -> u64 {
        self.etapas.iter().map(|e| e.triangulos).sum()
    }

    /// Dos que mais desenham para os que menos desenham. Só as etapas que fazem algo.
    pub fn grupos(&self) -> Vec<Grupo> {
        let mut por_alvo = BTreeMap::<String, Grupo>::new();
        for e in self.etapas.iter().filter(|e| e.faz_algo()) {
            let g = por_alvo.entry(e.alvo()).or_default();
            g.etapas += 1;
            g.desenhos += e.desenhos;
            g.triangulos += e.triangulos;
        }
        let mut grupos: Vec<_> = por_alvo.into_iter().map(|(alvo, g)| Grupo { alvo, ..g }).collect();
        grupos.sort_by_key(|g| std::cmp::Reverse((g.desenhos, g.triangulos)));
        grupos
    }

    /// Texturas do jogo que o quadro leu mesmo, da maior para a menor. Os alvos ficam de fora.
    pub fn texturas_lidas(&self) -> Vec<(u32, &Recurso, u64)> {
        let ids: BTreeSet<u32> = self.etapas.iter().flat_map(|e| &e.texturas).copied().collect();
        let mut lista: Vec<_> = ids
            .into_iter()
            .filter_map(|id| Some((id, self.recurso(id)?)))
            .filter(|(_, r)| !r.e_alvo())
            .map(|(id, r)| (id, r, r.bytes().unwrap_or(0)))
            .collect();
        lista.sort_by_key(|&(id, _, bytes)| (std::cmp::Reverse(bytes), id));
        lista
    }

    /// Quantos recursos passam no filtro e quanto ocupam.
    pub fn memoria(&self, filtro: impl Fn(&Recurso) -> bool) -> (usize, u64) {
        self.recursos.iter().filter(|r| filtro(r)).fold((0, 0), |(n, bytes), r| (n + 1, bytes + r.bytes().unwrap_or(0)))
    }

    /// De trás para frente: uma etapa foi aproveitada se escreveu algo de que alguém depois dela, a tela
    /// ou o próximo quadro ainda precisa. Na dúvida, foi.
    fn marcar_aproveitadas(&mut self, do_quadro_anterior: &HashSet<u32>) {
        let telas = self.recursos.iter().zip(1u32..).filter(|(r, _)| r.classe == Classe::Tela).map(|(_, id)| id);
        // O que este quadro leu do anterior, o próximo vai ler deste.
        let mut precisos: HashSet<u32> = telas.chain(do_quadro_anterior.iter().copied()).collect();
        for e in self.etapas.iter_mut().rev() {
            e.aproveitada = e.escreve.iter().any(|id| precisos.contains(id));
            if e.aproveitada {
                precisos.retain(|id| !e.apaga.contains(id));
                precisos.extend(&e.precisa);
            }
        }
    }

    fn ligar_quem_usa(&mut self) {
        for n in 0..self.etapas.len() {
            for de in self.etapas[n].le_de.iter().filter_map(|l| l.1).collect::<BTreeSet<_>>() {
                self.etapas[de].usada_por.insert(n);
            }
            let (antes, depois) = self.etapas.split_at_mut(n + 1);
            let e = &mut antes[n];
            let segue = |d: &Etapa| e.escreve.iter().any(|id| d.escreve.contains(id) && !d.apaga.contains(id));
            e.segue_na = depois.iter().position(segue).map(|i| n + 1 + i);
        }
    }
}

/// Os D3DRENDERSTATETYPE que dizem se um desenho escreve no alvo e na profundidade.
#[derive(Debug, Clone, Copy)]
struct Ajustes {
    testa_profundidade: bool,
    escreve_profundidade: bool,
    estencil: bool,
    recorte: bool,
    /// Se cada um dos quatro alvos recebe alguma cor.
    cores: [bool; 4],
}

/// As texturas dos pixel shaders, e depois as quatro dos vertex shaders.
const TEXTURAS_DO_PIXEL: usize = 16;
const TEXTURAS: usize = TEXTURAS_DO_PIXEL + 4;
const PRIMEIRA_DO_VERTEX: u32 = 257; // D3DVERTEXTEXTURESAMPLER0

/// Recebe os blocos na ordem do arquivo e guarda o que está ligado na placa em cada momento.
#[derive(Debug)]
pub struct Montador {
    quadro: Quadro,
    comecou: bool,
    atual: Etapa,
    /// Por id de shader: um bit por textura que ele lê. Nada quando não dá para saber.
    lidas_pelo_shader: BTreeMap<u32, Option<u16>>,
    alvos: [Option<Superficie>; 4],
    profundidade: Option<Superficie>,
    texturas: [u32; TEXTURAS],
    shader_v: u32,
    shader_p: u32,
    frequencia: u32,
    /// Nada quando a área de desenho é o alvo inteiro.
    area: Option<[u32; 4]>,
    ajustes: Ajustes,
    ultima_que_escreveu: BTreeMap<u32, usize>,
    do_quadro_anterior: HashSet<u32>,
}

impl Default for Montador {
    fn default() -> Self {
        Montador {
            quadro: Quadro::default(),
            comecou: false,
            atual: Etapa::default(),
            lidas_pelo_shader: BTreeMap::new(),
            alvos: [None; 4],
            profundidade: None,
            texturas: [0; TEXTURAS],
            shader_v: 0,
            shader_p: 0,
            frequencia: 1,
            area: None,
            ajustes: Ajustes {
                testa_profundidade: true,
                escreve_profundidade: true,
                estencil: false,
                recorte: false,
                cores: [true; 4],
            },
            ultima_que_escreveu: BTreeMap::new(),
            do_quadro_anterior: HashSet::new(),
        }
    }
}

impl Montador {
    /// `tamanho` é o do arquivo; de texturas e buffers, só o começo vem em `c`.
    pub fn bloco(&mut self, tipo: u32, tamanho: u32, c: Campos) -> Resultado {
        match tipo {
            bloco::RECURSO => self.recurso(c),
            bloco::CONTEUDO | bloco::IMAGEM => Ok(()),
            bloco::MUDOU => {
                self.quadro.bytes_reescritos += u64::from(tamanho.checked_sub(8).ok_or("uma mudança curta demais")?);
                Ok(())
            }
            bloco::COMECO => {
                self.comecou = true;
                Ok(())
            }
            bloco::TEXTO => {
                self.textos(&String::from_utf8_lossy(c.0));
                Ok(())
            }
            0..bloco::RECURSO => self.pedido(tipo, c),
            _ => Err("um tipo de bloco desconhecido"),
        }
    }

    /// Nada se a gravação acabou antes de o quadro começar.
    pub fn terminar(mut self) -> Option<Quadro> {
        if !self.comecou {
            return None;
        }
        self.fechar_etapa();
        self.quadro.ligar_quem_usa();
        self.quadro.marcar_aproveitadas(&self.do_quadro_anterior);
        Some(self.quadro)
    }

    fn textos(&mut self, t: &str) {
        for (nome, valor) in t.lines().filter_map(|l| l.split_once('=')) {
            if nome == "aviso" {
                self.quadro.avisos.push(valor.into());
            } else {
                self.quadro.textos.insert(nome.into(), valor.into());
            }
        }
    }

    fn recurso(&mut self, c: Campos) -> Resultado {
        const CAMPOS: usize = 11;
        let id = c.u32(0)?;
        c.u32(CAMPOS - 1)?;
        let r = Recurso {
            classe: Classe::de_numero(c.u32(1)?).ok_or("uma classe de recurso desconhecida")?,
            largura: c.u32(2)?,
            altura: c.u32(3)?,
            fatias: c.u32(4)?,
            niveis: c.u32(5)?,
            uso: c.u32(6)?,
            formato: Formato(c.u32(7)?),
        };
        if id as usize != self.quadro.recursos.len() + 1 {
            return Err("um recurso fora de ordem");
        }
        let cabe = |n: u32| (1..=16384).contains(&n);
        if r.niveis > 16 || (r.classe.tem_pontos() && !(cabe(r.largura) && cabe(r.altura) && r.fatias <= 4096)) {
            return Err("um recurso com tamanho impossível");
        }
        if matches!(r.classe, Classe::ShaderV | Classe::ShaderP) {
            self.lidas_pelo_shader.insert(id, shader::texturas_lidas(c.depois_de(CAMPOS)));
        }
        self.quadro.recursos.push(r);
        Ok(())
    }

    fn achar(&self, id: u32) -> Resultado<&Recurso> {
        self.quadro.recurso(id).ok_or("um pedido usa algo que não foi gravado")
    }

    /// Lê id, face e nível a partir do campo `i`. O id zero é nenhuma superfície.
    fn superficie(&self, c: Campos, i: usize) -> Resultado<Option<Superficie>> {
        let s = Superficie { id: c.u32(i)?, nivel: c.u32(i + 2)? };
        if s.id == 0 {
            return Ok(None);
        }
        if !self.achar(s.id)?.classe.tem_pontos() {
            return Err("um alvo que não é imagem");
        }
        Ok(Some(s))
    }

    fn pedido(&mut self, tipo: u32, c: Campos) -> Resultado {
        if tipo == funcao::SET_RENDER_TARGET {
            self.trocar_alvo(c)?;
        }
        self.atual.pedidos += u32::from(self.comecou);
        match tipo {
            funcao::SET_DEPTH_STENCIL_SURFACE => self.profundidade = self.superficie(c, 0)?,
            funcao::SET_VIEWPORT => self.area = Some([c.u32(0)?, c.u32(1)?, c.u32(2)?, c.u32(3)?]),
            funcao::SET_RENDER_STATE => self.ajustar(c.u32(0)?, c.u32(1)?),
            funcao::SET_TEXTURE => {
                let (lugar, id) = (c.u32(0)?, c.u32(1)?);
                if id != 0 {
                    self.achar(id)?;
                }
                let lugar = match lugar.checked_sub(PRIMEIRA_DO_VERTEX) {
                    Some(n) => TEXTURAS_DO_PIXEL + n as usize,
                    None => lugar as usize,
                };
                // A 256 é do tesselador, que não usamos.
                if let Some(t) = self.texturas.get_mut(lugar) {
                    *t = id;
                }
            }
            funcao::SET_VERTEX_SHADER => self.shader_v = c.u32(0)?,
            funcao::SET_PIXEL_SHADER => self.shader_p = c.u32(0)?,
            funcao::SET_STREAM_SOURCE_FREQ if c.u32(0)? == 0 => self.frequencia = c.u32(1)?,
            funcao::DRAW_PRIMITIVE => self.desenhar(c.u32(0)?, c.u32(2)?, 1),
            funcao::DRAW_INDEXED_PRIMITIVE => {
                const REPETIDO: u32 = 0x4000_0000; // D3DSTREAMSOURCE_INDEXEDDATA
                let vezes = if self.frequencia & REPETIDO != 0 { self.frequencia & 0x3FFF_FFFF } else { 1 };
                self.desenhar(c.u32(0)?, c.u32(5)?, vezes);
            }
            funcao::DRAW_PRIMITIVE_UP => self.desenhar(c.u32(0)?, c.u32(1)?, 1),
            funcao::DRAW_INDEXED_PRIMITIVE_UP => self.desenhar(c.u32(0)?, c.u32(3)?, 1),
            funcao::CLEAR => self.limpar(c.u32(0)?, c.u32(1)?),
            funcao::STRETCH_RECT => {
                let (de, para) = (self.superficie(c, 0)?, self.superficie(c, 8)?);
                let inteiro = c.u32(11)? == 0;
                self.atual.copias += 1;
                if let Some(de) = de {
                    self.ler(de.id);
                }
                if let Some(para) = para {
                    self.escrever(para.id, inteiro);
                }
            }
            funcao::COLOR_FILL => {
                self.atual.limpezas += 1;
                if let Some(s) = self.superficie(c, 0)? {
                    self.escrever(s.id, c.u32(3)? == 0);
                }
            }
            _ => {}
        }
        Ok(())
    }

    fn trocar_alvo(&mut self, c: Campos) -> Resultado {
        let qual = c.u32(0)? as usize;
        let s = self.superficie(c, 1)?;
        *self.alvos.get_mut(qual).ok_or("um alvo que não existe")? = s;
        if let (0, Some(s)) = (qual, s) {
            self.fechar_etapa();
            self.area = None; // o Direct3D volta a área para o alvo inteiro
            let r = self.achar(s.id)?;
            let (largura, altura) = r.no_nivel(s.nivel);
            self.atual = Etapa { largura, altura, formato: r.formato, ..Etapa::default() };
        }
        Ok(())
    }

    fn fechar_etapa(&mut self) {
        let e = std::mem::take(&mut self.atual);
        if e.pedidos > 0 {
            self.quadro.etapas.push(e);
        }
    }

    fn ajustar(&mut self, qual: u32, valor: u32) {
        let ligado = valor != 0;
        let a = &mut self.ajustes;
        match qual {
            7 => a.testa_profundidade = ligado,
            14 => a.escreve_profundidade = ligado,
            52 => a.estencil = ligado,
            168 => a.cores[0] = ligado,
            174 => a.recorte = ligado,
            190..=192 => a.cores[qual as usize - 189] = ligado,
            _ => {}
        }
    }

    fn desenhar(&mut self, figura: u32, quantas: u32, vezes: u32) {
        self.atual.desenhos += 1;
        // Pontos e linhas não têm triângulos.
        if (4..=6).contains(&figura) {
            self.atual.triangulos += u64::from(quantas) * u64::from(vezes);
        }
        self.atual.shaders.insert((self.shader_v, self.shader_p));

        // Sem pixel shader vale o caminho fixo, com até 8 texturas. Sem saber, todas as ligadas contam.
        let do_pixel = match self.shader_p {
            0 => 0xFF,
            p => self.lidas_pelo_shader.get(&p).copied().flatten().unwrap_or(u16::MAX),
        };
        let do_vertex = match self.shader_v {
            0 => 0,
            v => self.lidas_pelo_shader.get(&v).copied().flatten().unwrap_or(0),
        };
        let lidas = u32::from(do_pixel) | u32::from(do_vertex) << TEXTURAS_DO_PIXEL;
        for lugar in (0..TEXTURAS).filter(|l| lidas >> l & 1 != 0) {
            let id = self.texturas[lugar];
            if id != 0 {
                self.atual.texturas.insert(id);
                self.ler(id);
            }
        }

        let a = self.ajustes;
        for (alvo, _) in self.alvos.into_iter().zip(a.cores).filter(|(_, cor)| *cor) {
            if let Some(s) = alvo {
                self.escrever(s.id, false);
            }
        }
        if let Some(p) = self.profundidade
            && (a.testa_profundidade || a.estencil)
        {
            self.precisar(p.id);
            if a.escreve_profundidade || a.estencil {
                self.escrever(p.id, false);
            }
        }
    }

    fn limpar(&mut self, retangulos: u32, o_que: u32) {
        const COR: u32 = 1;
        const PROFUNDIDADE: u32 = 2;
        const ESTENCIL: u32 = 4;
        self.atual.limpezas += 1;
        let area_inteira = self.area.is_none_or(|a| a == [0, 0, self.atual.largura, self.atual.altura]);
        let tudo = retangulos == 0 && area_inteira && !self.ajustes.recorte;
        if o_que & COR != 0 {
            for s in self.alvos.into_iter().flatten() {
                self.escrever(s.id, tudo);
            }
        }
        if let Some(p) = self.profundidade
            && o_que & (PROFUNDIDADE | ESTENCIL) != 0
        {
            let sobra = self.quadro.recurso(p.id).is_none_or(|r| r.formato.pode_ter_estencil());
            let mesmo_tamanho = self
                .quadro
                .recurso(p.id)
                .is_some_and(|r| (r.largura, r.altura) == (self.atual.largura, self.atual.altura));
            let apagou = o_que & PROFUNDIDADE != 0 && (o_que & ESTENCIL != 0 || !sobra);
            self.escrever(p.id, tudo && mesmo_tamanho && apagou);
        }
    }

    /// O conteúdo de antes importa para esta etapa, a não ser que ela mesma o tenha apagado.
    fn precisar(&mut self, id: u32) {
        if !self.atual.apaga.contains(&id) {
            self.atual.precisa.insert(id);
        }
    }

    fn ler(&mut self, id: u32) {
        if !self.comecou || !self.quadro.recurso(id).is_some_and(Recurso::e_alvo) {
            return;
        }
        self.precisar(id);
        let de = self.ultima_que_escreveu.get(&id).copied();
        if de.is_none() {
            self.do_quadro_anterior.insert(id);
        }
        if de != Some(self.quadro.etapas.len()) {
            self.atual.le_de.insert((id, de));
        }
    }

    fn escrever(&mut self, id: u32, inteiro: bool) {
        if !self.comecou {
            return;
        }
        // Só vale como apagado se nada do conteúdo antigo foi usado antes, nesta mesma etapa.
        let intocado = !self.atual.escreve.contains(&id) && !self.atual.precisa.contains(&id);
        if inteiro && intocado && self.quadro.recurso(id).is_some_and(Recurso::tem_uma_imagem_so) {
            self.atual.apaga.insert(id);
        }
        self.atual.escreve.insert(id);
        self.ultima_que_escreveu.insert(id, self.quadro.etapas.len());
    }
}
