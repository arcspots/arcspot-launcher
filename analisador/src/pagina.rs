//! O relatório completo, numa página HTML só, sem nada de fora.

use std::fmt::{self, Display, Write};

use crate::formato::Classe;
use crate::numeros::{decimal, inteiro, megas, por_cento};
use crate::quadro::{Etapa, Quadro};
use crate::tempos::Tempos;

const ESTILO: &str = include_str!("pagina.css");
const TEXTURAS: usize = 15;

/// Texto que veio de um arquivo não pode virar HTML.
struct Seguro<T>(T);

impl<T: Display> Display for Seguro<T> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        for c in self.0.to_string().chars() {
            match c {
                '&' => f.write_str("&amp;")?,
                '<' => f.write_str("&lt;")?,
                '>' => f.write_str("&gt;")?,
                '"' => f.write_str("&quot;")?,
                '\'' => f.write_str("&#39;")?,
                c => f.write_char(c)?,
            }
        }
        Ok(())
    }
}

/// Uma célula com o número e uma barra do tamanho dele.
struct Barra {
    valor: f64,
    maior: f64,
    texto: String,
}

impl Display for Barra {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let largura = por_cento(self.valor, self.maior);
        write!(f, "<td class=\"barra\"><span>{}</span><i style=\"--v:{largura:.1}%\"></i></td>", self.texto)
    }
}

pub fn html(q: &Quadro, tempos: Option<&Tempos>) -> String {
    let mut s = String::new();
    // Escrever numa String não falha.
    let _ = escrever(&mut s, q, tempos);
    s
}

fn escrever(s: &mut String, q: &Quadro, tempos: Option<&Tempos>) -> fmt::Result {
    write!(
        s,
        "<!DOCTYPE html>\n<html lang=\"pt-BR\"><head><meta charset=\"utf-8\">\
         <meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\
         <title>Análise do quadro</title><style>{ESTILO}</style></head><body><main>\n"
    )?;
    writeln!(
        s,
        "<h1>Análise do quadro</h1><p class=\"origem\">ARCSPOT {}, {}, {}, {}</p>",
        Seguro(q.texto("versao")),
        Seguro(q.texto("api")),
        Seguro(q.texto("resolucao")),
        Seguro(q.texto("mods"))
    )?;
    numeros_do_topo(s, q)?;
    trabalho(s, q, tempos)?;
    etapas(s, q)?;
    memoria(s, q)?;
    if !q.avisos.is_empty() {
        s.write_str("<h2>O que a gravação não conseguiu guardar por inteiro</h2><ul>")?;
        for a in &q.avisos {
            write!(s, "<li>{}</li>", Seguro(a))?;
        }
        s.write_str("</ul>")?;
    }
    s.write_str("</main></body></html>\n")
}

fn numeros_do_topo(s: &mut String, q: &Quadro) -> fmt::Result {
    let texturas = q.texturas_lidas();
    let com_trabalho = q.etapas.iter().filter(|e| e.faz_algo()).count();
    s.write_str("<dl class=\"topo\">")?;
    for (nome, valor, nota) in [
        (
            "Desenhos",
            inteiro(q.desenhos()),
            format!("{} pedidos ao todo", inteiro(q.etapas.iter().map(|e| u64::from(e.pedidos)).sum::<u64>())),
        ),
        ("Triângulos", inteiro(q.triangulos()), "contando as repetições".into()),
        ("Etapas que fazem algo", com_trabalho.to_string(), format!("de {} trocas de alvo", q.etapas.len())),
        (
            "Texturas lidas",
            megas(texturas.iter().map(|t| t.2).sum()),
            format!("{} texturas", inteiro(texturas.len() as u64)),
        ),
    ] {
        write!(s, "<div><dt>{nome}</dt><dd>{valor}</dd><dd class=\"nota\">{nota}</dd></div>")?;
    }
    s.write_str("</dl>\n")
}

fn trabalho(s: &mut String, q: &Quadro, tempos: Option<&Tempos>) -> fmt::Result {
    let grupos = q.grupos();
    let maior_desenhos = grupos.iter().map(|g| g.desenhos).max().unwrap_or(0);
    let maior_triangulos = grupos.iter().map(|g| g.triangulos).max().unwrap_or(0);
    // Uma escala só para os dois tempos: assim dá para comparar uma coluna com a outra.
    let maior_ms =
        tempos.map_or(0.0, |t| t.por_alvo.values().fold(0.0, |m, v| v.processador_ms.max(v.placa_ms).max(m)));

    s.write_str("<h2>Onde está o trabalho</h2><p>As etapas que desenham no mesmo tipo de alvo, somadas.</p>\n")?;
    s.write_str("<div class=\"rola\"><table><thead><tr><th>Alvo</th><th class=\"n\">Etapas</th><th>Desenhos</th><th>Triângulos</th>")?;
    if tempos.is_some() {
        s.write_str("<th>Processador</th><th>Placa</th><th class=\"n\">Desenhos na medição</th>")?;
    }
    s.write_str("</tr></thead><tbody>\n")?;
    for g in &grupos {
        let desenhos = Barra { valor: g.desenhos.into(), maior: maior_desenhos.into(), texto: inteiro(g.desenhos) };
        let triangulos =
            Barra { valor: g.triangulos as f64, maior: maior_triangulos as f64, texto: inteiro(g.triangulos) };
        write!(s, "<tr><th>{}</th><td class=\"n\">{}</td>{desenhos}{triangulos}", Seguro(&g.alvo), g.etapas)?;
        match tempos.map(|t| t.por_alvo.get(&g.alvo)) {
            Some(Some(t)) => {
                for ms in [t.processador_ms, t.placa_ms] {
                    write!(s, "{}", Barra { valor: ms, maior: maior_ms, texto: format!("{} ms", decimal(ms, 2)) })?;
                }
                write!(s, "<td class=\"n\">{}</td>", inteiro(t.desenhos.round() as u64))?;
            }
            Some(None) => s.write_str("<td>sem medida</td><td>sem medida</td><td></td>")?,
            None => {}
        }
        s.write_str("</tr>\n")?;
    }
    s.write_str("</tbody></table></div>\n")?;
    match tempos {
        Some(t) => writeln!(
            s,
            "<p class=\"nota\">Os tempos são de outra gravação, não deste quadro: a média de {} quadros de {} ms \
             ({}), em que a thread que desenha esperou {} ms por quadro.</p>",
            t.quadros,
            decimal(t.quadro_ms, 1),
            Seguro(&t.titulo),
            decimal(t.espera_ms, 1)
        ),
        None => s.write_str(
            "<p class=\"nota\">O quadro gravado não tem tempos. Para ver os milissegundos aqui, passe também a \
             linha_do_tempo.json.</p>\n",
        ),
    }
}

fn etapas(s: &mut String, q: &Quadro) -> fmt::Result {
    let maior = q.etapas.iter().map(|e| e.desenhos).max().unwrap_or(0);
    let sobras = q.etapas.iter().filter(|e| e.faz_algo() && !e.aproveitada).count();
    s.write_str("<h2>O quadro, etapa por etapa</h2><p>De onde vem o que cada uma lê, e quem usa o que ela fez. ")?;
    s.write_str(match sobras {
        0 => "Todas chegam na tela ou em outro quadro.",
        _ => "As marcadas com “ninguém usa” não chegam na tela, pelo que dá para ver neste quadro só.",
    })?;
    s.write_str(
        "</p>\n<div class=\"rola\"><table><thead><tr><th class=\"n\">Etapa</th><th>Alvo</th><th>Desenhos</th>",
    )?;
    s.write_str("<th class=\"n\">Triângulos</th><th class=\"n\">Shaders</th><th class=\"n\">Texturas</th><th>Lê da etapa</th><th>Usada pela etapa</th></tr></thead><tbody>\n")?;
    for (i, e) in q.etapas.iter().enumerate().filter(|(_, e)| e.faz_algo()) {
        let n = i + 1;
        let desenhos = Barra { valor: e.desenhos.into(), maior: maior.into(), texto: inteiro(e.desenhos) };
        writeln!(
            s,
            "<tr id=\"e{n}\"><th class=\"n\">{n}</th><td>{}</td>{desenhos}<td class=\"n\">{}</td><td class=\"n\">{}</td><td class=\"n\">{}</td><td class=\"l\">{}</td><td class=\"l\">{}</td></tr>",
            Seguro(e.alvo()),
            inteiro(e.triangulos),
            e.shaders.len(),
            e.texturas.len(),
            le_de(e),
            usada_por(e)
        )?;
    }
    s.write_str("</tbody></table></div>\n")
}

fn ligacoes(etapas: impl Iterator<Item = usize>) -> Vec<String> {
    etapas.map(|i| format!("<a href=\"#e{0}\">{0}</a>", i + 1)).collect()
}

fn le_de(e: &Etapa) -> String {
    let mut de: Vec<usize> = e.le_de.iter().filter_map(|l| l.1).collect();
    de.sort_unstable();
    de.dedup();
    let mut partes = ligacoes(de.into_iter());
    if e.le_de.iter().any(|l| l.1.is_none()) {
        partes.push("quadro anterior".into());
    }
    partes.join(", ")
}

fn usada_por(e: &Etapa) -> String {
    if !e.aproveitada {
        return "<b>ninguém usa</b>".into();
    }
    if !e.usada_por.is_empty() {
        return ligacoes(e.usada_por.iter().copied()).join(", ");
    }
    // Ninguém leu ainda: outra etapa continua no mesmo alvo, ou é o que sobra no fim do quadro.
    match e.segue_na {
        Some(n) => format!("segue na {}", ligacoes(std::iter::once(n)).concat()),
        None => "fim do quadro".into(),
    }
}

fn memoria(s: &mut String, q: &Quadro) -> fmt::Result {
    let texturas = q.texturas_lidas();
    let maior = texturas.first().map_or(0, |t| t.2);
    s.write_str("<h2>A memória que o quadro usa</h2>\n<div class=\"rola\"><table><thead><tr><th>O quê</th><th class=\"n\">Quantos</th><th class=\"n\">Tamanho</th></tr></thead><tbody>")?;
    let de_textura = |c| matches!(c, Classe::Textura | Classe::Cubo | Classe::Volume);
    let de_buffer = |c| matches!(c, Classe::Vertices | Classe::Indices);
    let mut linhas = vec![("Texturas lidas", (texturas.len(), texturas.iter().map(|t| t.2).sum()))];
    let ligadas = q.memoria(|r| de_textura(r.classe) && !r.e_alvo());
    if ligadas.0 > texturas.len() {
        linhas.push(("Texturas gravadas, com as que nenhum shader leu", ligadas));
    }
    linhas.push(("Alvos de desenho", q.memoria(|r| r.e_alvo())));
    linhas.push(("Buffers de vértices e índices", q.memoria(|r| de_buffer(r.classe))));
    for (nome, (quantos, bytes)) in linhas {
        write!(
            s,
            "<tr><th>{nome}</th><td class=\"n\">{}</td><td class=\"n\">{}</td></tr>",
            inteiro(quantos as u64),
            megas(bytes)
        )?;
    }
    write!(
        s,
        "</tbody></table></div>\n<p class=\"nota\">O jogo ainda reescreveu {} de buffers no meio do quadro.</p>\n",
        megas(q.bytes_reescritos)
    )?;

    if texturas.is_empty() {
        return Ok(());
    }
    s.write_str("<h2>As maiores texturas</h2>\n<div class=\"rola\"><table><thead><tr><th class=\"n\">Recurso</th><th>Tamanho</th><th>Formato</th><th class=\"n\">Níveis</th><th>Memória</th></tr></thead><tbody>\n")?;
    for (id, r, bytes) in texturas.iter().take(TEXTURAS) {
        let barra = Barra { valor: *bytes as f64, maior: maior as f64, texto: megas(*bytes) };
        writeln!(
            s,
            "<tr><th class=\"n\">{id}</th><td>{}x{}</td><td>{}</td><td class=\"n\">{}</td>{barra}</tr>",
            r.largura,
            r.altura,
            Seguro(r.formato),
            r.niveis
        )?;
    }
    s.write_str("</tbody></table></div>\n")
}
