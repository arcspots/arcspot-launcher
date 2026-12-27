use std::error::Error;
use std::fs::{self, File};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::process::ExitCode;

use arcspot_analisar::{leitor, pagina, tempos, texto};

const USO: &str = "\
Lê um quadro gravado pelo ARCSPOT e mostra onde está o trabalho dele.

  arcspot-analisar quadro.arcq [--tempos linha_do_tempo.json] [--html saida.html]

No Windows, também dá para arrastar o quadro.arcq para cima do programa.
Sem --tempos, usa a linha_do_tempo.json que estiver na mesma pasta do quadro.
Sem --html, a página sai ao lado do quadro, com o nome dele e _analise.html no fim.";

#[derive(Debug, PartialEq)]
struct Pedido {
    quadro: PathBuf,
    tempos: Option<PathBuf>,
    html: Option<PathBuf>,
}

/// Nada quando é para mostrar a ajuda.
fn ler_argumentos(args: impl IntoIterator<Item = std::ffi::OsString>) -> Result<Option<Pedido>, String> {
    let (mut quadro, mut tempos, mut html) = (None, None, None);
    let mut args = args.into_iter();
    while let Some(a) = args.next() {
        let onde = match a.to_str() {
            Some("-h" | "--help" | "--ajuda") => return Ok(None),
            Some("--tempos") => &mut tempos,
            Some("--html") => &mut html,
            Some(opcao) if opcao.starts_with("--") => return Err(format!("não conheço a opção {opcao}")),
            _ if quadro.is_some() => return Err("só dá para analisar um quadro por vez".into()),
            _ => {
                quadro = Some(a.into());
                continue;
            }
        };
        let valor = args.next().ok_or_else(|| format!("falta o arquivo depois de {}", a.display()))?;
        *onde = Some(valor.into());
    }
    let quadro = quadro.ok_or("falta dizer qual é o quadro.arcq")?;
    Ok(Some(Pedido { quadro, tempos, html }))
}

fn analisar(p: &Pedido) -> Result<PathBuf, Box<dyn Error>> {
    let com_nome = |arquivo: &Path, e: &dyn std::fmt::Display| format!("{}: {e}", arquivo.display());
    let arquivo = File::open(&p.quadro).map_err(|e| com_nome(&p.quadro, &e))?;
    let quadro = leitor::ler(arquivo).map_err(|e| com_nome(&p.quadro, &e))?;

    let ao_lado = p.quadro.with_file_name("linha_do_tempo.json");
    let tempos = match p.tempos.as_ref().or(ao_lado.is_file().then_some(&ao_lado)) {
        Some(t) => {
            let json = fs::read_to_string(t).map_err(|e| com_nome(t, &e))?;
            Some(tempos::ler(&json).map_err(|e| com_nome(t, &e))?)
        }
        None => None,
    };

    let saida = p.html.clone().unwrap_or_else(|| {
        let nome = p.quadro.file_stem().unwrap_or_default().to_string_lossy();
        p.quadro.with_file_name(format!("{nome}_analise.html"))
    });
    fs::write(&saida, pagina::html(&quadro, tempos.as_ref())).map_err(|e| com_nome(&saida, &e))?;
    // Quem lê a saída pode fechar antes do fim, como o `head`: a página já está escrita.
    let resumo = texto::resumo(&quadro, tempos.as_ref());
    let _ = writeln!(io::stdout(), "{resumo}\nRelatório completo: {}", saida.display());
    Ok(saida)
}

fn main() -> ExitCode {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    // Arrastar um arquivo abre uma janela que some no fim: a página abre sozinha, e um erro espera.
    let arrastado = cfg!(windows) && args.len() == 1;
    let resultado = match ler_argumentos(args) {
        Ok(None) => {
            println!("{USO}");
            return ExitCode::SUCCESS;
        }
        Ok(Some(p)) => analisar(&p),
        Err(e) => Err(format!("{e}\n\n{USO}").into()),
    };
    match resultado {
        Ok(saida) => {
            if arrastado {
                // Se não abrir, o caminho dela já está na tela.
                let _ = std::process::Command::new("explorer").arg(saida).spawn();
            }
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("{e}");
            if arrastado {
                eprintln!("\nAperte Enter para fechar.");
                let _ = std::io::stdin().read_line(&mut String::new());
            }
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    fn ler(args: &[&str]) -> Result<Option<Pedido>, String> {
        ler_argumentos(args.iter().map(Into::into))
    }

    #[test]
    fn argumentos() {
        let p = ler(&["--html", "s.html", "q.arcq"]).unwrap().unwrap();
        assert_eq!(p, Pedido { quadro: "q.arcq".into(), tempos: None, html: Some("s.html".into()) });
        assert_eq!(ler(&["--ajuda"]), Ok(None));
        for errado in [&[][..], &["a", "b"], &["a", "--tempos"], &["a", "--outra"]] {
            assert!(ler(errado).is_err());
        }
    }
}
