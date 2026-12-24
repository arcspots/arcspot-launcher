// Desenho no processador: retângulos, letras e a pintura de uma imagem. Nada do Direct3D.
//
// Não usa textura nem fonte do Windows, então não sobra nada na placa para dar problema quando
// o jogo troca de resolução.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace arc {

// Quantos pixels vale um ponto das letras: 2 em 1080p, 1 em 720p.
inline float escala(unsigned altura_tela) { return static_cast<float>(std::max(1u, (altura_tela + 270) / 540)); }

namespace paleta {
constexpr uint32_t kFundo = 0xFF0E1116, kTexto = 0xFFE5E7EB, kFraco = 0xFF9CA3AF, kLinha = 0x50FFFFFF;
constexpr uint32_t kVerde = 0xFF58D68D, kAmarelo = 0xFFF4D03F, kVermelho = 0xFFEC7063, kTrilho = 0xFF2A2F3A;
}  // namespace paleta

struct Retangulo {
    float x, y, l, a;  // posição, largura e altura em pixels
    uint32_t cor;      // 0xAARRGGBB
};

namespace fonte {
// Letras de 5x7 pontos, uma linha por byte (o bit 4 é a coluna da esquerda).
struct Letra {
    char c;
    uint8_t linhas[7];
};
constexpr Letra kLetras[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}}, {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}}, {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'/', {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}}, {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}}, {'>', {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10}},
};
}  // namespace fonte

// Escreve `texto` (maiúsculas, sem acento) e devolve onde ele termina.
inline float escrever(std::vector<Retangulo>& saida, float x, float y, float ponto, uint32_t cor,
                      const std::string& texto) {
    for (char c : texto) {
        for (const fonte::Letra& l : fonte::kLetras) {
            if (l.c != c) continue;
            for (int linha = 0; linha < 7; ++linha) {
                // Pontos vizinhos viram um retângulo só.
                for (int col = 0; col < 5;) {
                    if (!(l.linhas[linha] >> (4 - col) & 1)) {
                        ++col;
                        continue;
                    }
                    const int inicio = col;
                    while (col < 5 && (l.linhas[linha] >> (4 - col) & 1)) ++col;
                    saida.push_back({x + static_cast<float>(inicio) * ponto, y + static_cast<float>(linha) * ponto,
                                     static_cast<float>(col - inicio) * ponto, ponto, cor});
                }
            }
            break;
        }
        x += 6 * ponto;
    }
    return x;
}

// Uma imagem pronta para copiar para a tela, na posição (x, y).
struct Imagem {
    int x = 0, y = 0, largura = 0, altura = 0;
    std::vector<uint32_t> pontos;  // 0xFFRRGGBB, linha por linha
};

// Pinta os retângulos na ordem. O primeiro é o fundo: ele dá o tamanho da imagem e fica opaco,
// porque uma cópia não tem como misturar com o que já está na tela.
inline Imagem pintar(const std::vector<Retangulo>& r, unsigned largura_tela, unsigned altura_tela) {
    Imagem img;
    if (r.empty()) return img;
    const auto corta = [](float v, unsigned limite) {
        return static_cast<int>(std::min(std::max(v, 0.f), static_cast<float>(limite)));
    };
    img.x = corta(r[0].x, largura_tela);
    img.y = corta(r[0].y, altura_tela);
    img.largura = corta(r[0].x + r[0].l, largura_tela) - img.x;
    img.altura = corta(r[0].y + r[0].a, altura_tela) - img.y;
    img.pontos.assign(static_cast<size_t>(img.largura) * static_cast<size_t>(img.altura), r[0].cor | 0xFF000000u);
    for (size_t i = 1; i < r.size(); ++i) {
        const int x0 = std::max(corta(r[i].x, largura_tela) - img.x, 0);
        const int y0 = std::max(corta(r[i].y, altura_tela) - img.y, 0);
        const int x1 = std::min(corta(r[i].x + r[i].l, largura_tela) - img.x, img.largura);
        const int y1 = std::min(corta(r[i].y + r[i].a, altura_tela) - img.y, img.altura);
        const uint32_t cor = r[i].cor, a = cor >> 24;
        for (int y = y0; y < y1; ++y) {
            uint32_t* linha = img.pontos.data() + static_cast<size_t>(y) * static_cast<size_t>(img.largura);
            for (int x = x0; x < x1; ++x) {
                uint32_t novo = 0xFF;
                for (int canal = 16; canal >= 0; canal -= 8) {
                    const uint32_t de = linha[x] >> canal & 0xFF, para = cor >> canal & 0xFF;
                    novo = novo << 8 | (de * (255 - a) + para * a + 127) / 255;
                }
                linha[x] = novo;
            }
        }
    }
    return img;
}

}  // namespace arc
