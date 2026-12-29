#include "fixa.h"

#include <initializer_list>

namespace arc {

namespace {

enum Tipo : uint32_t { kTemporario = 0, kEntrada = 1, kAjuste = 2, kSaida = 6, kCor = 8, kTextura = 10 };
constexpr uint32_t registrador(uint32_t tipo, uint32_t n) { return 0x80000000u | (tipo & 7) << 28 | (tipo & 0x18) << 8 | n; }
constexpr uint32_t para(uint32_t tipo, uint32_t n, uint32_t mascara = 15) { return registrador(tipo, n) | mascara << 16; }
constexpr uint32_t de(uint32_t tipo, uint32_t n, uint32_t troca = 0xE4) { return registrador(tipo, n) | troca << 16; }
constexpr uint32_t uma(uint32_t parte) { return parte * 0x55; }

struct Codigo {
    std::vector<uint32_t>& c;
    void por(uint32_t instrucao, std::initializer_list<uint32_t> a) {
        c.push_back(instrucao | static_cast<uint32_t>(a.size()) << 24);
        c.insert(c.end(), a);
    }
    void declarar(uint32_t uso, uint32_t numero, uint32_t registrador_) { por(31, {0x80000000u | numero << 16 | uso, registrador_}); }
};
constexpr uint32_t kMov = 1, kMad = 4, kMul = 5, kRcp = 6, kDp4 = 9, kLerTextura = 66, kDef = 81, kAdd = 2;
constexpr uint32_t kUm = 0x3F800000u;

}  // namespace

std::string shaders_da_fixa(const Fixa& f, std::vector<uint32_t>& vertices, std::vector<uint32_t>& pontos) {
    vertices = {0xFFFE0300};
    Codigo v{vertices};
    v.por(kDef, {para(kAjuste, 5), 0, kUm, 0, 0});
    v.declarar(f.ja_na_tela ? 9 : 0, 0, para(kEntrada, 0));
    if (f.com_cor) v.declarar(10, 0, para(kEntrada, 1));
    if (f.com_brilho) v.declarar(10, 1, para(kEntrada, 2));
    const auto tem = [&](uint32_t i) { return f.texturas >> i & 1; };
    for (uint32_t i = 0; i < 8; ++i) {
        if (tem(i)) v.declarar(5, i, para(kEntrada, 3 + i));
    }
    v.declarar(0, 0, para(kSaida, 0));
    v.declarar(10, 0, para(kSaida, 1));
    v.declarar(10, 1, para(kSaida, 2));
    for (uint32_t i = 0; i < 8; ++i) {
        if (tem(i)) v.declarar(5, i, para(kSaida, 3 + i));
    }
    if (f.ja_na_tela) {
        v.por(kMad, {para(kTemporario, 0, 3), de(kEntrada, 0), de(kAjuste, 0), de(kAjuste, 0, 0xEE)});
        v.por(kMov, {para(kTemporario, 0, 4), de(kEntrada, 0)});
        v.por(kMov, {para(kTemporario, 0, 8), de(kAjuste, 5, uma(1))});
        v.por(kRcp, {para(kTemporario, 1), de(kEntrada, 0, uma(3))});
        v.por(kMul, {para(kSaida, 0), de(kTemporario, 0), de(kTemporario, 1)});
    } else {
        for (uint32_t i = 0; i < 4; ++i) v.por(kDp4, {para(kSaida, 0, 1u << i), de(kEntrada, 0), de(kAjuste, i)});
    }
    if (f.com_cor) v.por(kMov, {para(kSaida, 1), de(kEntrada, 1)});
    else v.por(kMov, {para(kSaida, 1), de(kAjuste, 5, uma(1))});  // sem cor no vértice, branco
    if (f.com_luz) v.por(kMov, {para(kSaida, 1, 7), de(kAjuste, 4)});
    v.por(kMov, {para(kSaida, 2), f.com_brilho ? de(kEntrada, 2) : de(kAjuste, 5, 0)});
    for (uint32_t i = 0; i < 8; ++i) {
        if (tem(i)) v.por(kMov, {para(kSaida, 3 + i), de(kEntrada, 3 + i)});
    }
    vertices.push_back(0xFFFF);

    pontos = {0xFFFF0300};
    Codigo p{pontos};
    p.declarar(10, 0, para(kEntrada, 0));
    const auto usa = [](uint32_t op, uint32_t a, uint32_t b) { return (op != 3 && a == 2) || (op != 2 && b == 2); };
    if (usa(f.cor, f.cor1, f.cor2) || usa(f.alfa, f.alfa1, f.alfa2)) {
        p.declarar(5, 0, para(kEntrada, 1));
        p.por(31, {0x90000000u, para(kTextura, 0)});
        p.por(kLerTextura, {para(kTemporario, 0), de(kEntrada, 1), de(kTextura, 0)});
    }
    std::string falta;
    const auto fonte = [&](uint32_t arg) {
        if (arg == 0 || arg == 1) return de(kEntrada, 0);  // no estágio 0, a cor atual é a do vértice
        if (arg != 2) falta = "um desenho sem shader com o argumento " + std::to_string(arg);
        return de(kTemporario, 0);
    };
    const auto juntar = [&](uint32_t op, uint32_t a, uint32_t b, uint32_t mascara) {
        if (op == 2) p.por(kMov, {para(kCor, 0, mascara), fonte(a)});
        else if (op == 3) p.por(kMov, {para(kCor, 0, mascara), fonte(b)});
        else if (op == 4) p.por(kMul, {para(kCor, 0, mascara), fonte(a), fonte(b)});
        else if (op == 5) {  // multiplica e dobra
            p.por(kMul, {para(kTemporario, 1, mascara), fonte(a), fonte(b)});
            p.por(kAdd, {para(kCor, 0, mascara), de(kTemporario, 1), de(kTemporario, 1)});
        } else falta = "um desenho sem shader com a operacao " + std::to_string(op);
    };
    juntar(f.cor, f.cor1, f.cor2, 7);
    juntar(f.alfa, f.alfa1, f.alfa2, 8);
    pontos.push_back(0xFFFF);
    return falta;
}

}  // namespace arc
