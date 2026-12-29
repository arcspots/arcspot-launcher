// Desenhos sem shader de vértices ou de pontos: o Direct3D 9 ainda aceita, e o texto do FusionFix usa. Aqui eles viram um par de
// shaders comuns, escritos na mesma linguagem dos do jogo, e seguem pelo mesmo caminho.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace arc {

struct Fixa {
    // A posição já vem em pontos da tela (POSITIONT). Aí o Direct3D 9 ignora o shader de vértices, mesmo com
    // um ligado: o jogo faz isso nas passagens de tela cheia.
    bool ja_na_tela = false;
    bool com_cor = false, com_brilho = false;  // COLOR0 e COLOR1
    uint32_t texturas = 0;                     // um bit por TEXCOORD que o vértice traz
    bool com_luz = false;     // a cor vem do material (c4), e só o alfa do vértice
    uint32_t cor = 4, cor1 = 2, cor2 = 1;     // D3DTOP e os dois D3DTA, do estágio 0
    uint32_t alfa = 2, alfa1 = 2, alfa2 = 1;
};
// Os números que o shader de vértices espera: c0 a c3 é a matriz inteira, uma coluna em cada um. Com
// `ja_na_tela`, c0 é {2/largura, -2/altura, -1 - 2x/largura, 1 + 2y/altura}. c4 é a cor do material.
constexpr uint32_t kAjustesDaFixa = 5;

// Vazio se deu certo; senão, o que esse desenho pede e não existe aqui.
std::string shaders_da_fixa(const Fixa& f, std::vector<uint32_t>& vertices, std::vector<uint32_t>& pontos);

}  // namespace arc
