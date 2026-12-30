// O motor próprio, na parte que não precisa de placa: o tradutor de shaders, os desenhos sem shader e os formatos.
// Os códigos daqui foram escritos à mão para o teste. Com um argumento, guarda os SPIR-V nessa pasta, para o spirv-val.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../motor/fixa.h"
#include "../motor/formatos.h"
#include "../motor/livro.h"
#include "../motor/ritmo.h"
#include "../motor/tradutor.h"
#include "comum.h"

using namespace arc;

namespace {

const char* pasta = nullptr;
int guardados = 0;

enum Tipo : uint32_t { R = 0, V = 1, C = 2, A = 3, O = 6, I = 7, CO = 8, S = 10, B = 14, MISC = 17 };
uint32_t reg(uint32_t t, uint32_t n) { return 0x80000000u | (t & 7) << 28 | (t & 0x18) << 8 | n; }
uint32_t para(uint32_t t, uint32_t n, uint32_t mascara = 15) { return reg(t, n) | mascara << 16; }
uint32_t de(uint32_t t, uint32_t n, uint32_t troca = 0xE4) { return reg(t, n) | troca << 16; }
uint32_t real(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
struct Codigo {
    std::vector<uint32_t> c;
    explicit Codigo(bool pontos) : c{pontos ? 0xFFFF0300 : 0xFFFE0300} {}
    Codigo& por(uint32_t op, std::vector<uint32_t> a = {}) {
        c.push_back(op | static_cast<uint32_t>(a.size()) << 24);
        c.insert(c.end(), a.begin(), a.end());
        return *this;
    }
    Codigo& dcl(uint32_t uso, uint32_t numero, uint32_t r) { return por(31, {0x80000000u | numero << 16 | uso, r}); }
    std::vector<uint32_t> fim() const {
        std::vector<uint32_t> t = c;
        t.push_back(0xFFFF);
        return t;
    }
};

std::string tudo(const std::vector<uint32_t>& c, const Jeito& j, std::vector<uint32_t>* saida = nullptr) {
    Shader s;
    std::string erro = examinar(c.data(), c.size(), s);
    std::vector<uint32_t> spirv;
    if (erro.empty()) erro = traduzir(s, j, spirv);
    if (erro.empty() && saida) *saida = spirv;
    if (erro.empty() && pasta && saida) {
        const std::string nome = std::string(pasta) + "/" + std::to_string(guardados++) + ".spv";
        if (std::FILE* f = std::fopen(nome.c_str(), "wb")) {
            std::fwrite(spirv.data(), 4, spirv.size(), f);
            std::fclose(f);
        }
    }
    return erro;
}

// Posição por uma matriz escolhida com a0, uma condição, e duas saídas.
std::vector<uint32_t> vertices() {
    Codigo c(false);
    c.por(81, {para(C, 4), real(0), real(1), real(3), real(0.5f)});
    c.dcl(0, 0, para(V, 0)).dcl(5, 0, para(V, 1)).dcl(0, 0, para(O, 0)).dcl(5, 0, para(O, 1, 3)).dcl(10, 0, para(O, 2));
    c.por(31, {0x90000000u, para(S, 0)});
    c.por(46, {para(A, 0, 1), de(V, 1)});
    for (uint32_t i = 0; i < 4; ++i) c.por(9, {para(O, 0, 1u << i), de(V, 0), de(C, i) | 1u << 13, de(A, 0, 0)});
    c.por(40, {de(B, 3)});
    c.por(1, {para(O, 1, 3), de(V, 1)});
    c.por(42);
    c.por(95, {para(R, 0), de(C, 4, 0), de(S, 0)});
    c.por(12, {para(O, 1, 3), de(R, 0), de(V, 1)});
    c.por(43);
    c.por(13, {para(O, 2), de(C, 4), de(V, 1) | 1u << 24});
    return c.fim();
}
// Uma de cada: textura de todo jeito e forma, repetição, comparação, descarte, contas e duas cores.
std::vector<uint32_t> pontos() {
    Codigo c(true);
    c.por(81, {para(C, 0), real(0.5f), real(2), real(-1), real(0)});
    c.por(48, {para(I, 0), 3, 0, 0, 0});
    c.dcl(5, 0, para(V, 0, 3)).dcl(10, 0, para(V, 1)).dcl(0, 0, para(MISC, 0, 3)).dcl(0, 0, para(MISC, 1));
    c.por(31, {0x90000000u, para(S, 0)}).por(31, {0x98000000u, para(S, 1)}).por(31, {0xA0000000u, para(S, 2)});
    c.por(66, {para(R, 0), de(V, 0), de(S, 0)});
    c.por(66 | 1u << 16, {para(R, 1), de(V, 1), de(S, 0, 0)});
    c.por(66 | 2u << 16, {para(R, 1), de(V, 1), de(S, 1)});
    c.por(95, {para(R, 2), de(V, 1), de(S, 2)});
    c.por(91, {para(R, 3), de(V, 0)}).por(92, {para(R, 4), de(V, 0)});
    c.por(93, {para(R, 2), de(V, 0), de(S, 0), de(R, 3), de(R, 4)});
    c.por(38, {de(I, 0)}).por(2, {para(R, 5), de(R, 5), de(R, 0)}).por(39);
    c.por(41 | 1u << 16, {de(MISC, 1, 0), de(C, 0, 0xFF)}).por(35, {para(R, 5), de(R, 5)}).por(43);
    for (const uint32_t op : {6u, 7u, 14u, 15u, 19u, 36u}) c.por(op, {para(R, 6, 7), de(R, 5, op == 6 || op == 7 ? 0 : 0xE4) | 11u << 24});
    for (const uint32_t op : {3u, 5u, 8u, 10u, 11u, 32u}) c.por(op, {para(R, 6, 8), de(R, 6), de(R, 5)});
    for (const uint32_t op : {4u, 18u, 88u, 90u}) c.por(op, {para(R, 7), de(R, 6), de(R, 5), de(C, 0, op == 90 ? 0 : 0xE4)});
    c.por(37, {para(R, 7, 3), de(MISC, 0, 0)});
    c.por(65, {para(R, 7, 7)});
    c.por(1, {para(CO, 0) | 1u << 20, de(R, 7)}).por(1, {para(CO, 1), de(C, 9)});
    return c.fim();
}

}  // namespace

TESTE("motor: traduz um shader de vertices com endereco relativo, condicao e planos de corte") {
    Shader s;
    const auto c = vertices();
    EXIGE(examinar(c.data(), c.size(), s) == "");
    EXIGE(!s.dos_pontos && s.por_endereco && s.ajustes == kAjustesDosVertices && s.lidos.size() == kAjustesDosVertices && s.entradas.size() == 2 && s.saidas.size() == 3 && s.texturas == 1);
    Jeito j;
    std::vector<uint32_t> spirv, com_planos;
    j.le = 1u << lugar_entre(5, 0) | 1u << lugar_entre(3, 0);  // NORMAL ele nao escreve: tem que sair zero
    EXIGE(tudo(c, j, &spirv) == "" && spirv[0] == 0x07230203);
    j.planos = 5;
    EXIGE(tudo(c, j, &com_planos) == "" && com_planos.size() > spirv.size());
}

TESTE("motor: traduz um shader de pontos com texturas de toda forma, repeticao, descarte e teste de alfa") {
    Shader s;
    const auto c = pontos();
    EXIGE(examinar(c.data(), c.size(), s) == "");
    EXIGE(s.dos_pontos && s.cores == 3 && s.texturas == 7 && s.formas[1] == 3 && s.formas[2] == 4 && s.ajustes == 10);
    // So o que ele le vai para a placa; um ajuste escrito no proprio shader fica de fora.
    EXIGE(!s.lidos.empty() && s.lidos.size() < 10 && s.lidos.back() == 9 && std::is_sorted(s.lidos.begin(), s.lidos.end()));
    for (const Shader::Fixo& f : s.fixos) EXIGE(!std::count(s.lidos.begin(), s.lidos.end(), f.qual));
    EXIGE(s.le == (1u << lugar_entre(5, 0) | 1u << lugar_entre(10, 0)));
    for (uint32_t f = 1; f <= 8; ++f) {
        for (const uint32_t b : {0u, 8u}) {
            Jeito j;
            std::vector<uint32_t> spirv;
            j.teste_de_alfa = f;
            j.bits_do_alfa = b;
            j.cores = b ? 1 : 3;
            EXIGE(tudo(c, j, &spirv) == "");
        }
    }
}

TESTE("motor: sai de uma repeticao pelo meio, como o SMAA faz") {
    Codigo c(true);
    c.por(48, {para(I, 0), 8, 0, 0, 0}).por(81, {para(C, 0), real(0.5f), real(2), real(-1), real(0)});
    c.por(1, {para(R, 0), de(C, 0)});
    c.por(38, {de(I, 0)});
    c.por(45 | 1u << 16, {de(R, 0, 0), de(C, 1, 0)});                                // breakc_gt
    c.por(41 | 4u << 16, {de(R, 0, 0), de(C, 0, 0xFF)}).por(44).por(42).por(2, {para(R, 0), de(R, 0), de(C, 0)}).por(43);  // if_lt, break, else
    c.por(39).por(1, {para(CO, 0), de(R, 0)});
    std::vector<uint32_t> spirv;
    EXIGE(tudo(c.fim(), {}, &spirv) == "" && !spirv.empty());
    EXIGE(tudo(Codigo(true).por(44).fim(), {}) != "");                                       // sai do que nao repete
    EXIGE(tudo(Codigo(true).por(45 | 1u << 16, {de(R, 0), de(R, 0)}).fim(), {}) != "");
}

TESTE("motor: o que ele nao conhece vira um erro com nome") {
    Shader s;
    const uint32_t velho[] = {0xFFFE0101, 0xFFFF};
    EXIGE(examinar(velho, 2, s) != "" && examinar(velho, 0, s) != "");
    EXIGE(tudo(Codigo(true).por(25, {1, 2}).fim(), {}) == "a instrucao 25");
    EXIGE(tudo(Codigo(true).por(39).fim(), {}) != "");                                       // fecha o que nao abriu
    EXIGE(tudo(Codigo(false).por(40, {de(B, 0)}).fim(), {}) == "um bloco que nao fecha");
    EXIGE(tudo(Codigo(true).por(38, {de(I, 2)}).fim(), {}) != "");                           // repete sem numero
    EXIGE(tudo(Codigo(true).por(66, {para(R, 0), de(R, 0), de(S, 3)}).fim(), {}) != "");     // textura sem declarar
}

TESTE("motor: um shader estragado em qualquer lugar nunca derruba o programa") {
    for (const auto& c : {vertices(), pontos()}) {
        for (size_t n = 0; n <= c.size(); ++n) tudo(std::vector<uint32_t>(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(n)), {});
        for (size_t i = 0; i < c.size(); ++i) {
            for (int bit = 0; bit < 32; ++bit) {
                auto t = c;
                t[i] ^= 1u << bit;
                tudo(t, {});
            }
            for (const uint32_t v : {0u, 0xFFFFFFFFu, 0xFFFFu, 0x7FFFFFFFu}) {
                auto t = c;
                t[i] = v;
                tudo(t, {});
            }
        }
    }
}

TESTE("motor: os desenhos sem shader viram shaders") {
    for (int k = 0; k < 64; ++k) {
        Fixa f;
        f.ja_na_tela = k & 1, f.com_cor = k & 2, f.com_brilho = k & 4, f.com_luz = k & 8, f.texturas = k & 16 ? 0xFF : 1;
        f.cor = k & 32 ? 5 : 4;
        std::vector<uint32_t> v, p, spirv;
        EXIGE(shaders_da_fixa(f, v, p) == "");
        Jeito j;
        j.le = 1u << lugar_entre(5, 0) | 1u << lugar_entre(10, 0);
        EXIGE(tudo(v, j, &spirv) == "" && tudo(p, {}, &spirv) == "");
    }
    Fixa f;
    std::vector<uint32_t> v, p;
    f.cor = 24;
    EXIGE(shaders_da_fixa(f, v, p) == "um desenho sem shader com a operacao 24");
}

TESTE("motor: cada uso tem o seu lugar, sem dois no mesmo") {
    uint32_t vistos = 0;
    for (uint32_t uso = 0; uso < 16; ++uso) {
        for (uint32_t n = 0; n < 16; ++n) {
            const uint32_t l = lugar_entre(uso, n);
            if (l >= kSemLugar) continue;
            EXIGE(!(vistos >> l & 1));
            vistos |= 1u << l;
        }
    }
    EXIGE(vistos >> lugar_entre(3, 0) & 1);
}

TESTE("motor: formatos e ajustes do Direct3D 9") {
    EXIGE(formato_de(21).f == VK_FORMAT_B8G8R8A8_UNORM && formato_de(22).leitura.a == VK_COMPONENT_SWIZZLE_ONE);
    EXIGE(formato_de(114).leitura.g == VK_COMPONENT_SWIZZLE_ONE && formato_de(50).leitura.b == VK_COMPONENT_SWIZZLE_R);
    EXIGE(formato_de(75).profundidade && !formato_de(113).profundidade && formato_de(9999).f == VK_FORMAT_UNDEFINED);
    EXIGE(formato_do_elemento(4) == VK_FORMAT_B8G8R8A8_UNORM && formato_do_elemento(17) == VK_FORMAT_UNDEFINED);
    EXIGE(comparacao(4) == VK_COMPARE_OP_LESS_OR_EQUAL && comparacao(0) == VK_COMPARE_OP_ALWAYS);
    EXIGE(fator(5) == VK_BLEND_FACTOR_SRC_ALPHA && fator(14) == VK_BLEND_FACTOR_CONSTANT_COLOR && mistura(3) == VK_BLEND_OP_REVERSE_SUBTRACT);
    EXIGE(figura(6) == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN && familia_da_figura(5) == 2 && familia_da_figura(3) == 1);
    EXIGE(operacao_do_estencil(3) == VK_STENCIL_OP_REPLACE && endereco(3) == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
}

namespace {
// Um livro num arquivo que o Livro pode fechar sem que ele suma.
struct Caderno {
    std::string nome = "/tmp/livro_de_teste_" + std::to_string(reinterpret_cast<uintptr_t>(this)) + ".bin";
    ~Caderno() { std::remove(nome.c_str()); }
    FILE* abrir() const {
        FILE* const f = std::fopen(nome.c_str(), "r+b");
        return f ? f : std::fopen(nome.c_str(), "w+b");
    }
    std::vector<char> tudo() const {
        std::vector<char> t(1 << 20);
        FILE* const f = std::fopen(nome.c_str(), "rb");
        t.resize(std::fread(t.data(), 1, t.size(), f));
        std::fclose(f);
        return t;
    }
    void trocar(const std::vector<char>& t) const {
        FILE* const f = std::fopen(nome.c_str(), "wb");
        if (!t.empty()) std::fwrite(t.data(), 1, t.size(), f);
        std::fclose(f);
    }
};
const Palavras kDono = {1, 2, 3}, kOutro = {1, 2, 4};
}  // namespace

TESTE("motor: o livro de materiais lembra, sem repetir") {
    const Caderno c;
    {
        Livro l;
        EXIGE(l.abrir(c.abrir(), kDono) && l.receitas.empty());
        for (int i = 0; i < 2; ++i) l.conteudo({7, 8, 9}), l.conteudo({}), l.receita({1, 2}), l.receita({3, 4});
    }
    const size_t antes = c.tudo().size();
    for (int i = 0; i < 2; ++i) {
        Livro l;
        EXIGE(l.abrir(c.abrir(), kDono));
        EXIGE((l.receitas == std::vector<Palavras>{{1, 2}, {3, 4}}));
        const Palavras p = {7, 8, 9};
        EXIGE(l.conteudos.size() == 2 && l.conteudos.at(marca_de(p.data(), 3)) == p);
        l.preparando(true);
        l.conteudo(p), l.receita({3, 4});
        l.preparando(false);
    }
    EXIGE(c.tudo().size() == antes);
}

TESTE("motor: livro cortado, estragado, de outra placa ou que derrubou o jogo") {
    const Caderno c;
    {
        Livro l;
        l.abrir(c.abrir(), kDono);
        l.receita({1, 2}), l.receita({3, 4}), l.receita({5, 6});
    }
    const std::vector<char> bom = c.tudo();
    for (size_t n = 0; n < bom.size(); ++n) {  // cortado em qualquer lugar: vale o que veio inteiro, e dá para seguir
        c.trocar(std::vector<char>(bom.begin(), bom.begin() + static_cast<std::ptrdiff_t>(n)));
        const size_t inteiras = n < 16 ? 0 : (n - 16) / 24;
        for (int vez = 0; vez < 2; ++vez) {
            Livro l;
            l.abrir(c.abrir(), kDono);
            EXIGE(l.receitas.size() == inteiras + (vez ? 1 : 0));
            l.receita({9, 9});
        }
    }
    for (size_t n = 0; n < bom.size(); ++n) {  // um byte trocado: nunca lê o que não foi escrito
        std::vector<char> ruim = bom;
        ruim[n] = static_cast<char>(ruim[n] ^ 0x41);
        c.trocar(ruim);
        Livro l;
        l.abrir(c.abrir(), kDono);
        for (const Palavras& r : l.receitas) EXIGE(r.size() == 2 && r[1] == r[0] + 1);
        EXIGE(l.receitas.size() < 3);
    }
    c.trocar(bom);
    {
        Livro l;
        EXIGE(!l.abrir(c.abrir(), kOutro) && l.receitas.empty());
        l.receita({1, 1});
    }
    {
        Livro l;
        EXIGE(l.abrir(c.abrir(), kOutro) && l.receitas.size() == 1);  // e nada do antigo dono volta
        l.preparando(true);
    }
    Livro l;
    EXIGE(!l.abrir(c.abrir(), kOutro) && l.receitas.empty());
}

TESTE("motor: livro cheio fica com a metade mais nova") {
    const Caderno c;
    {
        Livro l;
        l.abrir(c.abrir(), kDono);
        for (uint32_t i = 0; i < Livro::kReceitas + 50; ++i) l.receita({i, i});
    }
    for (int vez = 0; vez < 2; ++vez) {
        Livro l;
        EXIGE(l.abrir(c.abrir(), kDono) && l.receitas.size() == Livro::kReceitas / 2);
        EXIGE(l.receitas.back()[0] == Livro::kReceitas - 1 && l.receitas.front()[0] == Livro::kReceitas / 2);
    }
}

TESTE("motor: o ritmo acha o quadro lento e o motivo") {
    Ritmo r;
    Ritmo::Contas c;
    for (int i = 0; i < 100; ++i) r.quadro(20 + i % 3, 5, c);
    EXIGE(r.lentos == 0 && r.tirar().empty());
    c.materiais = 3, c.us_materiais = 41000;
    r.quadro(21, 5, c);
    r.quadro(21, 5, c);
    r.quadro(60, 45, c);  // dois depois do material novo
    EXIGE(r.lentos == 1 && r.com_material == 1);
    const std::vector<std::string> l = r.tirar();
    EXIGE(l.size() == 1 && l[0].find("60 ms") != std::string::npos && l[0].find("3 materiais novos (41 ms)") != std::string::npos);
    r.quadro(60, 45, c);
    EXIGE(r.lentos == 2 && r.com_material == 1);  // este já não tem material por perto
    for (int i = 0; i < 200; ++i) r.quadro(50, 5, c);
    r.tirar();
    const uint32_t antes = r.lentos;
    for (int i = 0; i < 50; ++i) r.quadro(50, 5, c);
    EXIGE(r.lentos == antes);  // ficou lento de vez: é o novo normal
}

int main(int n, char** a) {
    if (n > 1) pasta = a[1];
    return rodar_testes();
}
