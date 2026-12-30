// Traduz um shader do Direct3D 9 (modelo 3) para SPIR-V, a linguagem do Vulkan. Só conta: nada de placa aqui.
//
// Entende as instruções que o GTA IV usa, tiradas de quadros gravados. O que não conhece vira um erro com
// o nome do problema, nunca um palpite.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace arc {

// Por onde os vértices falam com os pontos: cada par {uso, número} do Direct3D 9 tem um lugar fixo.
constexpr uint32_t kSemLugar = 32;
constexpr uint32_t lugar_entre(uint32_t uso, uint32_t numero) {
    if (uso == 5) return numero < 16 ? numero : kSemLugar;       // TEXCOORD
    if (uso == 10) return numero < 4 ? 16 + numero : kSemLugar;  // COLOR
    if (uso == 0 || uso == 4 || uso > 13 || numero) return numero ? kSemLugar : uso == 0 ? 20u : kSemLugar;
    return 20 + uso - (uso > 4);                                 // NORMAL, TANGENT e outros
}

// Os números que o jogo ajusta chegam num bloco: primeiro os nossos, depois os que o shader lê (Shader::lidos).
constexpr uint32_t kPlanos = 6;
constexpr uint32_t kNossosDosVertices = kPlanos + 4;  // os planos de corte e os 16 sim ou não
constexpr uint32_t kNossosDosPontos = 1;              // x é o limite do teste de alfa
constexpr uint32_t kAjustesDosVertices = 256, kAjustesDosPontos = 224;

struct Shader {
    struct Ligacao {
        uint32_t registrador, uso, numero;
    };
    struct Fixo {  // um ajuste escrito no próprio código
        uint32_t qual;
        std::array<float, 4> v;
    };
    bool dos_pontos = false;
    std::vector<uint32_t> codigo;
    std::vector<Ligacao> entradas, saidas;
    std::vector<Fixo> fixos;
    std::vector<std::array<uint32_t, 5>> inteiros;  // qual, e os quatro valores
    uint32_t texturas = 0;       // um bit por lugar que o código lê
    std::array<uint8_t, 16> formas = {};  // de cada textura: 2 plana, 3 cubo, 4 volume, como no D3DSTT
    uint32_t cores = 0;          // um bit por cor que o shader de pontos escreve
    uint32_t le = 0;             // lugares entre vértices e pontos que o shader de pontos lê
    uint32_t ajustes = 0;        // até qual c ele lê, mais um
    std::vector<uint32_t> lidos; // quais c o bloco traz, na ordem do bloco: só os lidos, ou todos com `por_endereco`
    bool por_endereco = false;   // lê c[a0 + n]: precisa de todos, com os fixos no meio
    bool escreve_profundidade = false;
};

// Vazio se deu certo; senão, o que falta.
std::string examinar(const uint32_t* codigo, size_t palavras, Shader& s);

struct Jeito {
    uint32_t le = 0;            // vértices: o que o shader de pontos vai ler
    uint32_t planos = 0;        // vértices: um bit por plano de corte ligado
    uint32_t teste_de_alfa = 8; // pontos: D3DCMPFUNC; 8 é sempre passa
    uint32_t cores = 15;        // pontos: um bit por alvo que existe; o que vai para os outros é jogado fora
    uint32_t bits_do_alfa = 0;  // pontos: em quantos bits o alvo guarda o alfa; 0 é número real
};
std::string traduzir(const Shader& s, const Jeito& j, std::vector<uint32_t>& spirv);

}  // namespace arc
