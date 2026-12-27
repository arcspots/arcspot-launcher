//! Quadros pequenos, montados aqui pedido por pedido, lidos pelo mesmo caminho dos de verdade.

use std::io::Cursor;

use arcspot_analisar::formato::{FORMATO, FUNCOES, MARCA, bloco, funcao};
use arcspot_analisar::leitor::{Erro, ler};
use arcspot_analisar::quadro::Quadro;
use arcspot_analisar::{pagina, texto};

const TEXTURA: u32 = 1;
const PROFUNDIDADE: u32 = 7;
const TELA: u32 = 9;
const SHADER_P: u32 = 12;
const E_ALVO: u32 = 1;
const TRIANGULOS: u32 = 4;
const COR: u32 = 1;

struct Arquivo {
    bytes: Vec<u8>,
    recursos: u32,
}

impl Arquivo {
    fn novo() -> Self {
        let mut bytes = MARCA.to_vec();
        bytes.extend(FORMATO.to_le_bytes());
        Arquivo { bytes, recursos: 0 }
    }
    fn bloco(&mut self, tipo: u32, dados: &[u8]) {
        self.bytes.extend(tipo.to_le_bytes());
        self.bytes.extend((dados.len() as u32).to_le_bytes());
        self.bytes.extend(dados);
    }
    fn pedir(&mut self, tipo: u32, campos: &[u32]) {
        self.bloco(tipo, &campos.iter().flat_map(|c| c.to_le_bytes()).collect::<Vec<_>>());
    }
    fn recurso(&mut self, classe: u32, lado: u32, uso: u32, extra: &[u32]) -> u32 {
        self.recursos += 1;
        let mut campos = vec![self.recursos, classe, lado, lado, 1, 1, uso, 21, 0, 0, 0];
        campos.extend(extra);
        self.pedir(bloco::RECURSO, &campos);
        self.recursos
    }
    fn alvo(&mut self, id: u32) {
        self.pedir(funcao::SET_RENDER_TARGET, &[0, id, 0, 0]);
    }
    fn textura(&mut self, lugar: u32, id: u32) {
        self.pedir(funcao::SET_TEXTURE, &[lugar, id]);
    }
    fn desenhar(&mut self, triangulos: u32) {
        self.pedir(funcao::DRAW_INDEXED_PRIMITIVE, &[TRIANGULOS, 0, 0, 3, 0, triangulos]);
    }
    fn limpar(&mut self) {
        self.pedir(funcao::CLEAR, &[0, COR, 0, 0, 0]);
    }
    fn fim(mut self) -> Vec<u8> {
        self.bloco(bloco::TEXTO, b"versao=1.2.3\nmods=<b>\naviso=algo (3)\n");
        self.bloco(bloco::FIM, &[]);
        self.bytes
    }
}

fn ler_bytes(b: &[u8]) -> Result<Quadro, Erro> {
    ler(Cursor::new(b))
}

/// ps_3_0 que declara só a textura 0.
const SO_A_ZERO: [u32; 5] = [0xFFFF_0300, 0x0200_001F, 0x9000_0000, 0xA00F_0800, 0xFFFF];

/// Uma sombra lida pela tela, um alvo que ninguém lê, e outro que só estava ligado.
fn completo() -> Vec<u8> {
    let mut a = Arquivo::novo();
    let tela = a.recurso(TELA, 64, E_ALVO, &[]);
    let sombra = a.recurso(TEXTURA, 16, E_ALVO, &[]);
    let esquecido = a.recurso(TEXTURA, 32, E_ALVO, &[]);
    let parede = a.recurso(TEXTURA, 8, 0, &[]);
    let shader = a.recurso(SHADER_P, 0, 0, &SO_A_ZERO);
    a.bloco(bloco::CONTEUDO, &[7; 20 + 256]);
    a.alvo(tela);
    a.bloco(bloco::COMECO, &[]);
    a.alvo(sombra); // etapa 1
    a.limpar();
    a.desenhar(10);
    a.alvo(esquecido); // etapa 2
    a.desenhar(20);
    a.alvo(tela); // etapa 3
    a.pedir(funcao::SET_PIXEL_SHADER, &[shader]);
    a.textura(1, esquecido);
    a.textura(0, sombra);
    a.desenhar(30);
    a.textura(0, parede);
    a.pedir(funcao::SET_STREAM_SOURCE_FREQ, &[0, 0x4000_0000 | 5]);
    a.desenhar(2);
    a.bloco(bloco::MUDOU, &[0; 8 + 100]);
    a.fim()
}

#[test]
fn quem_le_de_quem() {
    let q = ler_bytes(&completo()).unwrap();
    assert_eq!(q.etapas.iter().map(|e| (e.largura, e.desenhos)).collect::<Vec<_>>(), [(16, 1), (32, 1), (64, 2)]);
    assert_eq!(q.triangulos(), 10 + 20 + 30 + 2 * 5);
    assert_eq!(q.etapas[2].le_de.iter().copied().collect::<Vec<_>>(), [(2, Some(0))]);
    assert_eq!(q.etapas[0].usada_por.iter().copied().collect::<Vec<_>>(), [2]);
    assert_eq!(q.etapas.iter().map(|e| e.aproveitada).collect::<Vec<_>>(), [true, false, true]);
    assert_eq!(q.texturas_lidas().iter().map(|t| (t.0, t.2)).collect::<Vec<_>>(), [(4, 8 * 8 * 4)]);
    assert_eq!(q.etapas.iter().map(|e| e.segue_na).collect::<Vec<_>>(), [None; 3]);
    assert_eq!(q.bytes_reescritos, 100);
    assert_eq!(q.avisos, ["algo (3)"]);
}

#[test]
fn o_que_foi_apagado_antes_de_ser_lido_nao_serviu() {
    let montar = |limpar: bool| {
        let mut a = Arquivo::novo();
        let tela = a.recurso(TELA, 64, E_ALVO, &[]);
        let alvo = a.recurso(TEXTURA, 16, E_ALVO, &[]);
        a.bloco(bloco::COMECO, &[]);
        a.alvo(alvo);
        a.desenhar(1);
        a.alvo(tela);
        a.desenhar(1);
        a.alvo(alvo);
        if limpar {
            a.limpar();
        }
        a.desenhar(1);
        a.alvo(tela);
        a.textura(0, alvo);
        a.desenhar(1);
        let q = ler_bytes(&a.fim()).unwrap();
        assert_eq!(q.etapas[0].segue_na, (!limpar).then_some(2));
        q.etapas[0].aproveitada
    };
    assert!(!montar(true));
    assert!(montar(false), "sem limpar, o desenho antigo ainda aparece embaixo");
}

#[test]
fn o_que_vem_do_quadro_anterior_serve_para_o_proximo() {
    let mut a = Arquivo::novo();
    let tela = a.recurso(TELA, 64, E_ALVO, &[]);
    let historia = a.recurso(TEXTURA, 16, E_ALVO, &[]);
    a.bloco(bloco::COMECO, &[]);
    a.alvo(tela);
    a.textura(0, historia);
    a.desenhar(1);
    a.textura(0, 0);
    a.alvo(historia);
    a.desenhar(1);
    let q = ler_bytes(&a.fim()).unwrap();
    assert_eq!(q.etapas[0].le_de.iter().copied().collect::<Vec<_>>(), [(historia, None)]);
    assert!(q.etapas[1].aproveitada);
}

#[test]
fn copiar_tambem_e_ler() {
    let mut a = Arquivo::novo();
    let tela = a.recurso(TELA, 64, E_ALVO, &[]);
    let alvo = a.recurso(TEXTURA, 64, E_ALVO, &[]);
    a.bloco(bloco::COMECO, &[]);
    a.alvo(alvo);
    a.desenhar(1);
    a.alvo(tela);
    let mut copia = [0; 17];
    (copia[0], copia[8]) = (alvo, tela);
    a.pedir(funcao::STRETCH_RECT, &copia);
    let q = ler_bytes(&a.fim()).unwrap();
    assert!(q.etapas[0].aproveitada);
    assert_eq!((q.etapas[1].copias, q.etapas[1].le_de.first()), (1, Some(&(alvo, Some(0)))));
}

/// Uma etapa que só preenche a profundidade serve a quem testa contra ela depois.
#[test]
fn a_profundidade_liga_etapas() {
    const TESTAR: u32 = 7;
    let montar = |testar: u32| {
        let mut a = Arquivo::novo();
        let tela = a.recurso(TELA, 64, E_ALVO, &[]);
        let alvo = a.recurso(TEXTURA, 64, E_ALVO, &[]);
        let profundidade = a.recurso(PROFUNDIDADE, 64, 2, &[]);
        a.pedir(funcao::SET_DEPTH_STENCIL_SURFACE, &[profundidade, 0, 0]);
        a.bloco(bloco::COMECO, &[]);
        a.alvo(alvo);
        a.desenhar(1);
        a.alvo(tela);
        a.pedir(funcao::SET_RENDER_STATE, &[TESTAR, testar]);
        a.desenhar(1);
        ler_bytes(&a.fim()).unwrap().etapas[0].aproveitada
    };
    assert!(montar(1));
    assert!(!montar(0));
}

#[test]
fn a_pagina_nao_deixa_o_arquivo_escrever_html() {
    let q = ler_bytes(&completo()).unwrap();
    let html = pagina::html(&q, None);
    assert!(html.contains("&lt;b&gt;") && html.contains("ninguém usa"));
    assert!(!html.contains(", <b></p>"));
    assert!(texto::resumo(&q, None).contains("etapa 2: 32x32 A8R8G8B8, desenhos: 1"));
}

#[test]
fn arquivo_cortado_em_qualquer_lugar() {
    let b = completo();
    for n in 0..b.len() {
        let esperado = match ler_bytes(&b[..n]) {
            Err(Erro::NaoEUmQuadro) => n < 8,
            Err(Erro::Incompleta) => n >= 8,
            _ => false,
        };
        assert!(esperado, "cortado em {n}");
    }
}

/// Pode dar erro ou não, mas nunca pode quebrar nem pedir memória demais.
#[test]
fn arquivo_estragado_nao_derruba() {
    let b = completo();
    for i in 0..b.len() {
        for valor in [0, 1, 0x7F, 0x80, 0xFF] {
            let mut c = b.clone();
            c[i] = valor;
            if let Ok(q) = ler_bytes(&c) {
                pagina::html(&q, None);
            }
        }
    }
}

#[test]
fn recusa_outro_formato() {
    let mut b = completo();
    b[8] = 9;
    assert!(matches!(ler_bytes(&b), Err(Erro::OutraVersao(9))));
}

/// A camada, em C++, é quem manda no número de cada função.
#[test]
fn os_numeros_sao_os_da_camada() {
    let c = include_str!("../../camada/funcoes_d3d9.h");
    let tabela = c.split_once("kNomesDoDevice[").unwrap().1.split_once("};").unwrap().0;
    let nomes: Vec<&str> = tabela.split('"').skip(1).step_by(2).collect();
    assert_eq!(nomes.len(), 134);
    for (nome, numero) in FUNCOES {
        assert_eq!(nomes[*numero as usize], *nome);
    }
}
