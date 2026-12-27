// O arquivo de um quadro gravado (quadro.arcq): o que a camada escreve e o ArcspotRepetir lê.
//
// É uma fila de blocos, cada um com {tipo, tamanho} e os dados. Os tipos abaixo de 1000 são as
// funções do device, pelo número da posição delas na tabela; os de 1000 em diante são nossos.
// Aqui só há conta e formato: nada de Windows nem de Direct3D, para poder testar sozinho.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "funcoes_d3d9.h"

namespace arc {
namespace quadro_gravado {

constexpr char kMarca[8] = {'A', 'R', 'C', 'Q', 'U', 'A', 'D', 'R'};
constexpr uint32_t kFormato = 1;  // muda quando um arquivo antigo deixar de poder ser lido

enum Tipo : uint32_t {
    kRecurso = 1000,   // Recurso, e depois o código do shader ou os elementos do formato de vértice
    kConteudo = 1001,  // Conteudo, e depois os pontos ou os bytes: como estava quando o quadro começou
    kMudou = 1002,     // id, início, e os bytes que o jogo trocou num buffer no meio do quadro
    kComeco = 1003,    // daqui em diante são os pedidos do jogo; antes, os ajustes que já estavam na placa
    kImagem = 1004,    // largura, altura, formato, bytes por linha, e a imagem que o jogo entregou
    kTexto = 1005,     // linhas "nome=valor", em UTF-8
    kFim = 1006,       // sem ele, a gravação foi interrompida
};

enum Classe : uint32_t {
    kTextura = 1, kCubo, kVolume, kVertices, kIndices, kAlvo, kProfundidade, kFolha, kTela, kFormatoDeVertice, kShaderV, kShaderP
};

struct Bloco {
    uint32_t tipo, tamanho;
};
struct Recurso {
    uint32_t id, classe;
    uint32_t largura, altura, fatias, niveis;  // num buffer, `largura` é o tamanho em bytes
    uint32_t uso, formato, lugar;              // D3DUSAGE, D3DFORMAT e D3DPOOL do jogo
    uint32_t amostras, qualidade;
};
struct Conteudo {
    uint32_t id, face, nivel, linhas, por_linha;
};
// Um pedaço de textura, ou uma superfície solta. `id` zero é nenhuma.
struct Superficie {
    uint32_t id, face, nivel;
};

constexpr uint32_t quatro_letras(char a, char b, char c, char d) {
    return static_cast<uint32_t>(a) | static_cast<uint32_t>(b) << 8 | static_cast<uint32_t>(c) << 16 | static_cast<uint32_t>(d) << 24;
}

// Quantos bytes ocupa um ponto (ou um bloco de 4x4, nos comprimidos). Zero se não conhecemos.
struct Medida {
    uint32_t bytes, lado;
};
constexpr Medida medida(uint32_t formato) {
    switch (formato) {
        case quatro_letras('D', 'X', 'T', '1'): case quatro_letras('A', 'T', 'I', '1'): return {8, 4};
        case quatro_letras('D', 'X', 'T', '2'): case quatro_letras('D', 'X', 'T', '3'):
        case quatro_letras('D', 'X', 'T', '4'): case quatro_letras('D', 'X', 'T', '5'):
        case quatro_letras('A', 'T', 'I', '2'): return {16, 4};
        case 27: case 28: case 41: case 50: case 52: return {1, 1};                    // R3G3B2 A8 P8 L8 A4L4
        case 23: case 24: case 25: case 26: case 29: case 30: case 40: case 51:        // 16 bits por ponto
        case 60: case 61: case 81: case 111: return {2, 1};
        case 20: return {3, 1};                                                        // R8G8B8
        case 21: case 22: case 31: case 32: case 33: case 34: case 35: case 62: case 63: case 64: case 67:
        case 110: case 112: case 114: return {4, 1};
        case 36: case 113: case 115: return {8, 1};
        case 116: return {16, 1};
        default: return {0, 1};
    }
}
constexpr bool comprimido(uint32_t formato) { return medida(formato).lado == 4; }
constexpr uint32_t bytes_por_linha(uint32_t formato, uint32_t largura) {
    const Medida m = medida(formato);
    return (largura + m.lado - 1) / m.lado * m.bytes;
}
constexpr uint32_t linhas(uint32_t formato, uint32_t altura) {
    const uint32_t lado = medida(formato).lado;
    return (altura + lado - 1) / lado;
}
constexpr uint32_t no_nivel(uint32_t tamanho, uint32_t nivel) { return std::max(1u, nivel < 32 ? tamanho >> nivel : 0u); }

// Quantos índices um desenho de `n` figuras lê, pelo D3DPRIMITIVETYPE.
constexpr uint32_t quantos_indices(uint32_t figura, uint32_t n) {
    return figura == 1 ? n : figura == 2 ? n * 2 : figura == 3 ? n + 1 : figura == 4 ? n * 3 : n + 2;
}

// ---------------------------------------------------------------- o que cada desenho lê dos buffers

struct Fluxo {
    uint32_t id = 0, inicio = 0, passo = 0, frequencia = 1;
};
struct Faixa {
    uint32_t id;
    uint64_t de, ate;  // em bytes; `ate` pode passar do fim do buffer
};

struct Ligacoes {
    static constexpr int kFluxos = 16;
    static constexpr uint32_t kPorInstancia = 0x80000000u, kRepetido = 0x40000000u;  // D3DSTREAMSOURCE_*
    Fluxo fluxos[kFluxos];
    uint32_t indices = 0;

    // `primeiro` pode ser negativo no papel (o BaseVertexIndex), mas nunca no resultado.
    template <class F>
    void vertices(int64_t primeiro, uint32_t quantos, bool com_indices, F f) const {
        const uint32_t vezes = com_indices && (fluxos[0].frequencia & kRepetido) ? fluxos[0].frequencia & 0x3FFFFFFFu : 1;
        for (const Fluxo& s : fluxos) {
            if (!s.id) continue;
            int64_t de = std::max<int64_t>(primeiro, 0), n = quantos;
            if (com_indices && (s.frequencia & kPorInstancia)) {
                const uint32_t cada = std::max(1u, s.frequencia & 0x3FFFFFFFu);
                de = 0;
                n = (static_cast<int64_t>(vezes) + cada - 1) / cada;
            }
            const uint64_t inicio = s.inicio + static_cast<uint64_t>(de) * s.passo;
            // Passo zero: todos os vértices leem o mesmo lugar. O tamanho dele não vem junto; 256 cobre o maior.
            f(Faixa{s.id, inicio, inicio + (s.passo ? static_cast<uint64_t>(n) * s.passo : 256)});
        }
    }
};

// ---------------------------------------------------------------- escrever e ler os números de um pedido

class Pacote {
public:
    // Todo argumento simples do Direct3D 9 cabe em 4 bytes, inclusive float e as enumerações.
    template <class... A>
    Pacote& por(A... a) {
        (um(a), ...);
        return *this;
    }
    Pacote& bytes(const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        dados_.insert(dados_.end(), b, b + n);
        return *this;
    }
    Pacote& por(const Superficie& s) { return bytes(&s, sizeof s); }
    const uint8_t* dados() const { return dados_.data(); }
    size_t tamanho() const { return dados_.size(); }
    void limpar() { dados_.clear(); }

private:
    template <class T>
    void um(T v) {
        static_assert(sizeof(T) == 4, "so valores de 4 bytes");
        bytes(&v, 4);
    }
    std::vector<uint8_t> dados_;
};

template <class T>
T ler_em(const uint8_t* p, size_t posicao = 0) {
    T v;
    std::memcpy(&v, p + posicao, sizeof v);
    return v;
}

}  // namespace quadro_gravado
}  // namespace arc
