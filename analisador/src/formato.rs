//! O formato do arquivo, igual ao que `camada/gravacao.h` escreve.

use std::fmt;

pub const MARCA: &[u8; 8] = b"ARCQUADR";
pub const FORMATO: u32 = 1;

/// Os blocos que são nossos. Abaixo de 1000, o tipo é a posição da função no device.
pub mod bloco {
    pub const RECURSO: u32 = 1000;
    pub const CONTEUDO: u32 = 1001;
    pub const MUDOU: u32 = 1002;
    pub const COMECO: u32 = 1003;
    pub const IMAGEM: u32 = 1004;
    pub const TEXTO: u32 = 1005;
    pub const FIM: u32 = 1006;
}

/// Só as funções que esta análise precisa entender. Um teste confere os números com o
/// `camada/funcoes_d3d9.h`.
macro_rules! funcoes {
    ($($constante:ident = $numero:literal, $nome:literal;)*) => {
        pub mod funcao {
            $(pub const $constante: u32 = $numero;)*
        }
        pub const FUNCOES: &[(&str, u32)] = &[$(($nome, $numero)),*];
    };
}
funcoes! {
    STRETCH_RECT = 34, "StretchRect";
    COLOR_FILL = 35, "ColorFill";
    SET_RENDER_TARGET = 37, "SetRenderTarget";
    SET_DEPTH_STENCIL_SURFACE = 39, "SetDepthStencilSurface";
    CLEAR = 43, "Clear";
    SET_VIEWPORT = 47, "SetViewport";
    SET_RENDER_STATE = 57, "SetRenderState";
    SET_TEXTURE = 65, "SetTexture";
    DRAW_PRIMITIVE = 81, "DrawPrimitive";
    DRAW_INDEXED_PRIMITIVE = 82, "DrawIndexedPrimitive";
    DRAW_PRIMITIVE_UP = 83, "DrawPrimitiveUP";
    DRAW_INDEXED_PRIMITIVE_UP = 84, "DrawIndexedPrimitiveUP";
    SET_VERTEX_SHADER = 92, "SetVertexShader";
    SET_STREAM_SOURCE_FREQ = 102, "SetStreamSourceFreq";
    SET_PIXEL_SHADER = 107, "SetPixelShader";
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord)]
pub enum Classe {
    Textura,
    Cubo,
    Volume,
    Vertices,
    Indices,
    Alvo,
    Profundidade,
    Folha,
    Tela,
    FormatoDeVertice,
    ShaderV,
    ShaderP,
}

impl Classe {
    pub fn de_numero(n: u32) -> Option<Self> {
        use Classe::*;
        const TODAS: [Classe; 12] = [
            Textura,
            Cubo,
            Volume,
            Vertices,
            Indices,
            Alvo,
            Profundidade,
            Folha,
            Tela,
            FormatoDeVertice,
            ShaderV,
            ShaderP,
        ];
        TODAS.get(n.checked_sub(1)? as usize).copied()
    }

    pub fn tem_pontos(self) -> bool {
        use Classe::*;
        matches!(self, Textura | Cubo | Volume | Alvo | Profundidade | Folha | Tela)
    }
}

/// Um D3DFORMAT.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Default)]
pub struct Formato(pub u32);

impl Formato {
    /// Bytes por ponto e o lado do bloco: 4 nos comprimidos, 1 nos outros.
    fn medida(self) -> Option<(u64, u32)> {
        match &self.0.to_le_bytes() {
            b"DXT1" | b"ATI1" => return Some((8, 4)),
            b"DXT2" | b"DXT3" | b"DXT4" | b"DXT5" | b"ATI2" => return Some((16, 4)),
            b"INTZ" | b"RAWZ" | b"DF24" => return Some((4, 1)),
            b"DF16" => return Some((2, 1)),
            b"NULL" => return Some((0, 1)),
            _ => {}
        }
        let bytes = match self.0 {
            27 | 28 | 41 | 50 | 52 => 1,
            23..=26 | 29 | 30 | 40 | 51 | 60 | 61 | 70 | 73 | 80 | 81 | 82 | 111 => 2,
            20 => 3,
            21 | 22 | 31..=35 | 62..=64 | 67 | 71 | 75 | 77 | 79 | 83 | 84 | 110 | 112 | 114 => 4,
            36 | 113 | 115 => 8,
            116 => 16,
            _ => return None,
        };
        Some((bytes, 1))
    }

    /// Quantos bytes ocupa uma imagem deste formato. Nada, se não conhecemos o formato.
    pub fn bytes(self, largura: u32, altura: u32) -> Option<u64> {
        let (bytes, lado) = self.medida()?;
        Some(u64::from(largura.div_ceil(lado)) * u64::from(altura.div_ceil(lado)) * bytes)
    }

    /// Se apagar só a profundidade deixa alguma coisa para trás. Na dúvida, sim.
    pub fn pode_ter_estencil(self) -> bool {
        !matches!(self.0, 70 | 71 | 77 | 80 | 82 | 84)
    }
}

impl fmt::Display for Formato {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let nome = match self.0 {
            20 => "R8G8B8",
            21 => "A8R8G8B8",
            22 => "X8R8G8B8",
            23 => "R5G6B5",
            28 => "A8",
            32 => "A8B8G8R8",
            34 => "G16R16",
            35 => "A2R10G10B10",
            36 => "A16B16G16R16",
            50 => "L8",
            51 => "A8L8",
            71 => "D32",
            75 => "D24S8",
            77 => "D24X8",
            80 => "D16",
            81 => "L16",
            111 => "R16F",
            112 => "G16R16F",
            113 => "A16B16G16R16F",
            114 => "R32F",
            115 => "G32R32F",
            116 => "A32B32G32R32F",
            n => {
                let letras = n.to_le_bytes();
                return if letras.iter().all(|c| c.is_ascii_alphanumeric()) {
                    letras.iter().try_for_each(|&c| write!(f, "{}", char::from(c)))
                } else {
                    write!(f, "formato {n}")
                };
            }
        };
        f.write_str(nome)
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Recurso {
    pub classe: Classe,
    /// Num buffer, a largura é o tamanho em bytes.
    pub largura: u32,
    pub altura: u32,
    pub fatias: u32,
    pub niveis: u32,
    pub uso: u32,
    pub formato: Formato,
}

impl Recurso {
    /// A placa pode desenhar nele: o conteúdo pode sair de uma etapa do próprio quadro.
    pub fn e_alvo(&self) -> bool {
        const ALVO_OU_PROFUNDIDADE: u32 = 3;
        matches!(self.classe, Classe::Alvo | Classe::Profundidade | Classe::Tela)
            || (self.classe.tem_pontos() && self.uso & ALVO_OU_PROFUNDIDADE != 0)
    }

    pub fn tem_uma_imagem_so(&self) -> bool {
        self.classe != Classe::Cubo && self.niveis <= 1 && self.fatias <= 1
    }

    pub fn no_nivel(&self, nivel: u32) -> (u32, u32) {
        let menor = |n: u32| n.checked_shr(nivel).unwrap_or(0).max(1);
        (menor(self.largura), menor(self.altura))
    }

    /// O que ele ocupa na placa, com todos os níveis e faces e sem contar o MSAA.
    pub fn bytes(&self) -> Option<u64> {
        if matches!(self.classe, Classe::Vertices | Classe::Indices) {
            return Some(self.largura.into());
        }
        if !self.classe.tem_pontos() {
            return Some(0);
        }
        let faces = if self.classe == Classe::Cubo { 6 } else { 1 };
        (0..self.niveis.max(1))
            .map(|nivel| {
                let (largura, altura) = self.no_nivel(nivel);
                let fatias = if self.classe == Classe::Volume { (self.fatias >> nivel).max(1) } else { 1 };
                Some(self.formato.bytes(largura, altura)? * u64::from(fatias) * faces)
            })
            .sum()
    }
}

/// Um pedaço de textura, ou uma superfície solta.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Superficie {
    pub id: u32,
    pub nivel: u32,
}
