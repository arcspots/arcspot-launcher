//! O pouco que precisamos do código compilado de um shader do Direct3D 9: quais texturas ele lê.
//!
//! Uma textura que ficou ligada de um desenho anterior não conta como lida. Do shader model 2 em
//! diante, cada textura usada é declarada no começo do código (`dcl_2d s0`), então dá para saber.

const COMENTARIO: u32 = 0xFFFE;
const FIM: u32 = 0xFFFF;
const DECLARAR: u32 = 31;
const AMOSTRADOR: u32 = 10;

/// Um bit por textura declarada. Nada, se o código é do shader model 1 ou não dá para entender.
pub fn texturas_lidas(codigo: &[u8]) -> Option<u16> {
    let mut palavras = codigo.as_chunks::<4>().0.iter().map(|&b| u32::from_le_bytes(b));
    let versao = palavras.next()?;
    if !matches!(versao >> 16, 0xFFFE | 0xFFFF) || (versao >> 8) & 0xFF < 2 {
        return None;
    }
    let mut lidas = 0;
    loop {
        let instrucao = palavras.next()?;
        let codigo = instrucao & 0xFFFF;
        let tamanho = match codigo {
            FIM => return Some(lidas),
            COMENTARIO => (instrucao >> 16) & 0x7FFF,
            _ => (instrucao >> 24) & 0xF,
        };
        if codigo == DECLARAR && tamanho == 2 {
            palavras.next()?;
            let registro = palavras.next()?;
            // O tipo do registro vem partido em dois pedaços.
            let tipo = (registro >> 28) & 7 | (registro >> 8) & 0x18;
            if tipo == AMOSTRADOR {
                lidas |= 1u16.checked_shl(registro & 0x7FF)?;
            }
        } else {
            for _ in 0..tamanho {
                palavras.next()?;
            }
        }
    }
}

#[cfg(test)]
mod testes {
    use super::*;

    fn codigo(palavras: &[u32]) -> Vec<u8> {
        palavras.iter().flat_map(|p| p.to_le_bytes()).collect()
    }

    #[test]
    fn acha_as_texturas_declaradas() {
        let c = codigo(&[
            0xFFFF_0300, // ps_3_0
            0x0002_FFFE,
            0x0200_001F,
            0xA00F_0807, // um comentário que parece uma declaração
            0x0200_001F,
            0x9000_0000,
            0xA00F_0800, // dcl_2d s0
            0x0200_001F,
            0x9800_0000,
            0xA00F_0805, // dcl_cube s5
            0x0200_001F,
            0x8000_0005,
            0x9003_0000, // dcl_texcoord v0
            0x0000_FFFF,
        ]);
        assert_eq!(texturas_lidas(&c), Some(1 | 1 << 5));
    }

    #[test]
    fn nao_adivinha() {
        assert_eq!(texturas_lidas(&codigo(&[0xFFFF_0101, 0xFFFF])), None); // ps_1_1 não declara
        assert_eq!(texturas_lidas(&codigo(&[0xFFFF_0300, 0x0200_001F])), None); // cortado
        assert_eq!(texturas_lidas(&codigo(&[0xFFFF_0300, 0x0200_001F, 0, 0xA00F_081F, 0xFFFF])), None);
        assert_eq!(texturas_lidas(b"abc"), None);
    }
}
