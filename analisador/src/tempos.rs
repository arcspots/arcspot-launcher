//! Os tempos da `linha_do_tempo.json`, que a camada grava no jogo.
//!
//! O quadro gravado não tem tempo nenhum: gravar deixa tudo lento. Os tempos vêm de outra gravação, de
//! outro momento, e só se juntam com o quadro pelo tipo de alvo de cada etapa.

use std::collections::BTreeMap;

use serde::Deserialize;

#[derive(Debug, Default, Clone, Copy, PartialEq)]
pub struct Tempo {
    /// Médias por quadro: assim as partes somam o todo.
    pub processador_ms: f64,
    pub placa_ms: f64,
    pub desenhos: f64,
}

#[derive(Debug, Default)]
pub struct Tempos {
    pub titulo: String,
    pub quadros: u32,
    pub quadro_ms: f64,
    /// Quanto de cada quadro a thread que desenha passou parada, esperando.
    pub espera_ms: f64,
    pub por_alvo: BTreeMap<String, Tempo>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct Arquivo {
    #[serde(default)]
    other_data: Outros,
    trace_events: Vec<Evento>,
}
#[derive(Deserialize, Default)]
struct Outros {
    #[serde(default)]
    titulo: String,
}
#[derive(Deserialize)]
struct Evento {
    #[serde(default)]
    dur: f64,
    #[serde(default)]
    args: Argumentos,
}
#[derive(Deserialize, Default)]
struct Argumentos {
    quadro_ms: Option<f64>,
    #[serde(default)]
    espera_ms: f64,
    alvo: Option<String>,
    #[serde(default)]
    desenhos: f64,
    #[serde(default)]
    placa_ms: f64,
}

pub fn ler(json: &str) -> Result<Tempos, String> {
    let arquivo: Arquivo =
        serde_json::from_str(json).map_err(|e| format!("não é uma linha do tempo do ARCSPOT: {e}"))?;
    let mut t = Tempos { titulo: arquivo.other_data.titulo, ..Tempos::default() };
    for e in arquivo.trace_events {
        if let Some(ms) = e.args.quadro_ms {
            t.quadros += 1;
            t.quadro_ms += ms;
            t.espera_ms += e.args.espera_ms;
        } else if let Some(alvo) = e.args.alvo {
            let soma = t.por_alvo.entry(nome_do_alvo(alvo)).or_default();
            soma.processador_ms += e.dur / 1000.0;
            soma.placa_ms += e.args.placa_ms;
            soma.desenhos += e.args.desenhos;
        }
    }
    if t.quadros == 0 {
        return Err("a linha do tempo não tem nenhum quadro".into());
    }
    let n = f64::from(t.quadros);
    t.quadro_ms /= n;
    t.espera_ms /= n;
    for soma in t.por_alvo.values_mut() {
        soma.processador_ms /= n;
        soma.placa_ms /= n;
        soma.desenhos /= n;
    }
    Ok(t)
}

/// A camada escreve "formato 50" onde nós escrevemos "L8".
fn nome_do_alvo(alvo: String) -> String {
    match alvo.split_once(" formato ").and_then(|(tamanho, n)| Some((tamanho, n.parse().ok()?))) {
        Some((tamanho, n)) => format!("{tamanho} {}", crate::formato::Formato(n)),
        None => alvo,
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    #[test]
    fn soma_por_alvo_e_divide_pelos_quadros() {
        let t = ler(r#"{"displayTimeUnit":"ms","otherData":{"titulo":"ARCSPOT 1.0.1"},"traceEvents":[
            {"name":"thread_name","ph":"M","pid":1,"tid":1,"args":{"name":"x"}},
            {"name":"quadro 1","ph":"X","ts":0,"dur":20000,"args":{"quadro_ms":20,"espera_ms":4,"desenhos":9}},
            {"name":"etapa 1","ph":"X","ts":0,"dur":3000,"args":{"alvo":"8x8 formato 50","desenhos":4,"placa_ms":2}},
            {"name":"etapa 2","ph":"X","ts":0,"dur":1000,"args":{"alvo":"8x8 formato 50","desenhos":2,"placa_ms":0}},
            {"name":"etapa 1: na placa","ph":"X","ts":0,"dur":9000},
            {"name":"quadro 2","ph":"X","ts":0,"dur":10000,"args":{"quadro_ms":10,"espera_ms":0}}]}"#)
        .unwrap();
        assert_eq!((t.quadros, t.quadro_ms, t.espera_ms), (2, 15.0, 2.0));
        assert_eq!(t.por_alvo["8x8 L8"], Tempo { processador_ms: 2.0, placa_ms: 1.0, desenhos: 3.0 });
        assert_eq!(t.por_alvo.len(), 1);
    }

    #[test]
    fn recusa_o_que_nao_e() {
        assert!(ler("{}").is_err());
        assert!(ler(r#"{"traceEvents":[]}"#).is_err());
    }
}
