//! O resumo que sai no terminal.

use std::fmt::Write;

use crate::numeros::{decimal, inteiro, megas, por_cento};
use crate::quadro::Quadro;
use crate::tempos::Tempos;

const GRUPOS: usize = 12;

pub fn resumo(q: &Quadro, tempos: Option<&Tempos>) -> String {
    let mut s = String::new();
    // Escrever numa String não falha.
    let _ = escrever(&mut s, q, tempos);
    s
}

fn escrever(s: &mut String, q: &Quadro, tempos: Option<&Tempos>) -> std::fmt::Result {
    let desenhos = q.desenhos();
    let com_trabalho = q.etapas.iter().filter(|e| e.faz_algo()).count();
    let texturas = q.texturas_lidas();
    writeln!(s, "ARCSPOT {}, {}, {}, {}", q.texto("versao"), q.texto("api"), q.texto("resolucao"), q.texto("mods"))?;
    writeln!(
        s,
        "{} desenhos, {} triângulos, {com_trabalho} etapas que fazem algo (de {})",
        inteiro(desenhos),
        inteiro(q.triangulos()),
        q.etapas.len()
    )?;
    writeln!(s, "{} texturas lidas, {}", inteiro(texturas.len() as u64), megas(texturas.iter().map(|t| t.2).sum()))?;

    let grupos = q.grupos();
    writeln!(s, "\nOnde está o trabalho, por tipo de alvo")?;
    write!(s, "  {:<26} {:>6} {:>9} {:>6} {:>12}", "alvo", "etapas", "desenhos", "", "triângulos")?;
    writeln!(s, "{}", if tempos.is_some() { "  processador      placa  desenhos lá" } else { "" })?;
    for g in grupos.iter().take(GRUPOS) {
        write!(
            s,
            "  {:<26} {:>6} {:>9} {:>5}% {:>12}",
            g.alvo,
            g.etapas,
            inteiro(g.desenhos),
            decimal(por_cento(g.desenhos.into(), desenhos.into()), 1),
            inteiro(g.triangulos)
        )?;
        match tempos.map(|t| t.por_alvo.get(&g.alvo)) {
            Some(Some(t)) => write!(
                s,
                "  {:>8} ms {:>7} ms {:>12}",
                decimal(t.processador_ms, 2),
                decimal(t.placa_ms, 2),
                inteiro(t.desenhos.round() as u64)
            )?,
            Some(None) => write!(s, "  {:>8}    {:>7}", "-", "-")?,
            None => {}
        }
        writeln!(s)?;
    }
    if grupos.len() > GRUPOS {
        writeln!(s, "  e mais {} tipos de alvo menores", grupos.len() - GRUPOS)?;
    }
    match tempos {
        Some(t) => writeln!(
            s,
            "  Tempos de outra gravação, não deste quadro: média de {} quadros, {} ms cada ({}).",
            t.quadros,
            decimal(t.quadro_ms, 1),
            t.titulo
        )?,
        None => writeln!(s, "  Sem tempos: o quadro gravado não tem. Passe a linha_do_tempo.json com --tempos.")?,
    }

    let sobras: Vec<_> = q.etapas.iter().zip(1..).filter(|(e, _)| e.faz_algo() && !e.aproveitada).collect();
    writeln!(s, "\nEtapas que ninguém aproveita neste quadro: {}", sobras.len())?;
    for (e, n) in sobras {
        writeln!(s, "  etapa {n}: {}, desenhos: {}", e.alvo(), inteiro(e.desenhos))?;
    }
    if !q.avisos.is_empty() {
        writeln!(s, "\nO que a gravação não conseguiu guardar por inteiro")?;
        for a in &q.avisos {
            writeln!(s, "  {a}")?;
        }
    }
    Ok(())
}
