//! Anda pelos blocos do arquivo. O conteúdo das texturas e dos buffers é pulado: um quadro de 280 MB
//! é lido sem passar de alguns megabytes de memória.

use std::fmt;
use std::io::{self, BufReader, Read, Seek, SeekFrom};

use crate::formato::{FORMATO, MARCA, bloco};
use crate::quadro::{Montador, Quadro};

#[derive(Debug)]
pub enum Erro {
    NaoEUmQuadro,
    OutraVersao(u32),
    Incompleta,
    /// O bloco que está errado e em que byte do arquivo ele começa.
    Estragado {
        motivo: &'static str,
        posicao: u64,
    },
    Leitura(io::Error),
}

impl fmt::Display for Erro {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Erro::NaoEUmQuadro => write!(f, "não é um quadro gravado pelo ARCSPOT"),
            Erro::OutraVersao(v) => {
                write!(f, "o quadro está no formato {v} e este programa lê o {FORMATO}; grave de novo")
            }
            Erro::Incompleta => write!(f, "a gravação está incompleta"),
            Erro::Estragado { motivo, posicao } => write!(f, "arquivo estragado no byte {posicao}: {motivo}"),
            Erro::Leitura(e) => write!(f, "não deu para ler o arquivo: {e}"),
        }
    }
}

impl std::error::Error for Erro {}

impl From<io::Error> for Erro {
    fn from(e: io::Error) -> Self {
        match e.kind() {
            io::ErrorKind::UnexpectedEof => Erro::Incompleta,
            _ => Erro::Leitura(e),
        }
    }
}

/// Os números de um bloco. Pedir um que não veio é erro, e não leitura fora do lugar.
#[derive(Clone, Copy)]
pub struct Campos<'a>(pub &'a [u8]);

impl<'a> Campos<'a> {
    pub fn u32(self, i: usize) -> Result<u32, &'static str> {
        let (campos, _) = self.0.as_chunks::<4>();
        campos.get(i).map(|&b| u32::from_le_bytes(b)).ok_or("um bloco curto demais")
    }

    pub fn depois_de(self, campos: usize) -> &'a [u8] {
        self.0.get(campos * 4..).unwrap_or_default()
    }
}

pub fn ler(arquivo: impl Read + Seek) -> Result<Quadro, Erro> {
    let mut arquivo = BufReader::with_capacity(1 << 16, arquivo);
    let tamanho_total = arquivo.seek(SeekFrom::End(0))?;
    arquivo.rewind()?;

    let mut marca = [0; 8];
    match arquivo.read_exact(&mut marca) {
        Err(e) if e.kind() != io::ErrorKind::UnexpectedEof => return Err(e.into()),
        _ if &marca != MARCA => return Err(Erro::NaoEUmQuadro),
        _ => {}
    }
    let formato = ler_u32(&mut arquivo)?;
    if formato != FORMATO {
        return Err(Erro::OutraVersao(formato));
    }

    let mut montador = Montador::default();
    let mut dados = Vec::new();
    let mut posicao = 12;
    loop {
        let tipo = ler_u32(&mut arquivo)?;
        let tamanho = ler_u32(&mut arquivo)?;
        let fim = posicao + 8 + u64::from(tamanho);
        // Conferido antes de reservar memória: um tamanho estragado não pede um giga.
        if fim > tamanho_total {
            return Err(Erro::Incompleta);
        }
        let ler_ate = match tipo {
            bloco::CONTEUDO | bloco::MUDOU | bloco::IMAGEM => tamanho.min(20),
            _ => tamanho,
        };
        dados.resize(ler_ate as usize, 0);
        arquivo.read_exact(&mut dados)?;
        arquivo.seek_relative(i64::from(tamanho - ler_ate))?;

        let estragado = |motivo| Erro::Estragado { motivo, posicao };
        if tipo == bloco::FIM {
            return montador.terminar().ok_or(Erro::Incompleta);
        }
        montador.bloco(tipo, tamanho, Campos(&dados)).map_err(estragado)?;
        posicao = fim;
    }
}

fn ler_u32(r: &mut impl Read) -> io::Result<u32> {
    let mut b = [0; 4];
    r.read_exact(&mut b)?;
    Ok(u32::from_le_bytes(b))
}
