#include "relatorio.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace arc {

using namespace quadro_gravado;

namespace {

std::string linha(const char* molde, ...) {
    char t[400];
    va_list a;
    va_start(a, molde);
    std::vsnprintf(t, sizeof t, molde, a);
    va_end(a);
    return std::string(t) + "\r\n";
}

std::string nome_do_formato(uint32_t f) {
    switch (f) {
        case 21: return "A8R8G8B8";
        case 22: return "X8R8G8B8";
        case 35: return "A2R10G10B10";
        case 36: return "A16B16G16R16";
        case 111: return "R16F";
        case 112: return "G16R16F";
        case 113: return "A16B16G16R16F";
        case 114: return "R32F";
        case 115: return "G32R32F";
        case 116: return "A32B32G32R32F";
        default: break;
    }
    std::string s;
    for (int i = 0; i < 4; ++i) {
        const char c = static_cast<char>(f >> (i * 8));
        if (c < 32 || c > 126) return "formato " + std::to_string(f);
        s += c;
    }
    return s;
}

double por_cento(double parte, double todo) { return todo > 0 ? 100 * parte / todo : 0; }

std::string em_ms(double v) {
    char t[32];
    std::snprintf(t, sizeof t, v < 0 ? "        -" : "%9.3f", v);
    return t;
}

}  // namespace

Diferenca comparar(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, std::vector<uint8_t>* mapa) {
    Diferenca d;
    if (a.empty() || a.size() != b.size()) return d;
    d.comparou = true;
    if (mapa) mapa->assign(a.size(), 255);
    size_t iguais = 0, proximos = 0;
    double quadrados = 0;
    for (size_t i = 0; i < a.size(); i += 4) {
        int maior = 0;
        for (size_t c = 0; c < 3; ++c) {
            const int v = std::abs(static_cast<int>(a[i + c]) - static_cast<int>(b[i + c]));
            maior = std::max(maior, v);
            quadrados += v * v;
            if (mapa) (*mapa)[i + c] = static_cast<uint8_t>(std::min(255, v * 8));
        }
        iguais += maior == 0;
        proximos += maior <= 2;
        d.maior = std::max(d.maior, maior);
    }
    const double pontos = static_cast<double>(a.size() / 4);
    d.iguais = por_cento(static_cast<double>(iguais), pontos);
    d.proximos = por_cento(static_cast<double>(proximos), pontos);
    const double media = quadrados / (pontos * 3);
    d.psnr = media > 0 ? std::min(99.0, 10 * std::log10(255.0 * 255 / media)) : 99;
    return d;
}

std::string veredito(const Diferenca& d) {
    if (!d.comparou) return "SEM COMPARACAO";
    if (d.maior == 0) return "IDENTICA";
    if (d.maior <= 2) return "IGUAL (so arredondamento)";
    return d.proximos >= 99 ? "QUASE IGUAL" : "DIFERENTE";
}

bool aceitavel(const Diferenca& d) { return d.comparou && d.proximos >= 99; }

double mediana(std::vector<double> v) {
    if (v.empty()) return 0;
    const auto meio = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), meio, v.end());
    if (v.size() % 2) return *meio;
    return (*meio + *std::max_element(v.begin(), meio)) / 2;
}

std::string relatorio(const Gravacao& g, const Resultado& r) {
    const auto texto = [&](const char* nome) {
        const auto t = g.textos.find(nome);
        return t == g.textos.end() ? std::string("?") : t->second;
    };
    const auto imagem = [&](const char* nome, const Diferenca& d) {
        if (!d.comparou) return linha("  %-34s sem comparacao", nome);
        return linha("  %-34s %s: %.2f%% dos pontos identicos, %.2f%% ate 2/255, maior diferenca %d, PSNR %.1f dB", nome,
                     veredito(d).c_str(), d.iguais, d.proximos, d.maior, d.psnr);
    };
    std::string t = "IMAGEM: " + veredito(r.com_o_jogo) + "\r\n";
    t += linha("QUADRO: %.2f ms no processador", r.inteiro.cpu_ms);
    t += "\r\nARCSPOT " + texto("versao") + ", quadro gravado no jogo em " + texto("api") + ", " + texto("resolucao") + ", " + texto("mods") + "\r\n";
    t += "Repetido em " + r.placa + ", com " + r.dll + "\r\n";
    if (!r.nota.empty()) t += r.nota + "\r\n";

    t += "\r\nA imagem\r\n";
    t += imagem("com a do jogo", r.com_o_jogo);
    t += imagem("primeira e ultima repeticao", r.entre_repeticoes);
    t += imagem("sem os pedidos repetidos", r.sem_repetidos);

    t += "\r\nO tempo (medianas, em ms)             processador     placa     total\r\n";
    const auto tempo = [&](const char* nome, const Medidas& m) {
        return linha("  %-34s %s    %s %s  (%u vezes)", nome, em_ms(m.cpu_ms).c_str(), em_ms(m.placa_ms).c_str(), em_ms(m.total_ms).c_str(), m.vezes);
    };
    t += tempo("o quadro inteiro", r.inteiro);
    if (r.enxuto.vezes) {
        t += tempo("sem os pedidos repetidos", r.enxuto);
        t += linha("  %-34s %8.1f%%", "diferenca no processador", por_cento(r.enxuto.cpu_ms - r.inteiro.cpu_ms, r.inteiro.cpu_ms));
    }
    t += "  Processador: so a thread que faz os pedidos, sem a logica do jogo e sem escrever nos buffers.\r\n";
    t += "  Total: do primeiro pedido ate a placa terminar. Nao da para virar FPS.\r\n";

    uint32_t todos = 0, repetidos = 0, desenhos = 0;
    const auto c = contar(g);
    std::vector<std::pair<uint32_t, Contagem>> ordem(c.begin(), c.end());
    std::sort(ordem.begin(), ordem.end(), [](const auto& a, const auto& b) { return a.second.vezes > b.second.vezes; });
    for (const auto& f : ordem) {
        todos += f.second.vezes;
        repetidos += f.second.repetidos;
        if (e_um_desenho(f.first)) desenhos += f.second.vezes;
    }
    t += linha("\r\nOs pedidos: %u, sendo %u desenhos. Repetidos a toa: %u (%.1f%%)", todos, desenhos, repetidos, por_cento(repetidos, todos));
    t += "  Funcao                                 vezes   repetidos\r\n";
    for (const auto& f : ordem) {
        t += linha("  %-34s %9u   %9u  %5.1f%%", kNomesDoDevice[f.first], f.second.vezes, f.second.repetidos, por_cento(f.second.repetidos, f.second.vezes));
    }

    t += "\r\nAs etapas (cada troca do alvo de desenho)\r\n";
    t += "    n  alvo                               desenhos   pedidos   repetidos\r\n";
    const auto e = etapas(g);
    constexpr size_t kMostrar = 150;
    for (size_t i = 0; i < std::min(e.size(), kMostrar); ++i) {
        const std::string alvo = std::to_string(e[i].largura) + "x" + std::to_string(e[i].altura) + " " + nome_do_formato(e[i].formato);
        t += linha("  %3u  %-34s %8u  %8u   %8u", static_cast<unsigned>(i + 1), alvo.c_str(), e[i].desenhos, e[i].pedidos, e[i].repetidos);
    }
    if (e.size() > kMostrar) t += linha("  e mais %u etapas", static_cast<unsigned>(e.size() - kMostrar));

    if (!g.avisos.empty()) t += "\r\nO que a gravacao nao conseguiu guardar por inteiro\r\n";
    for (const std::string& a : g.avisos) t += "  " + a + "\r\n";
    if (!r.problemas.empty()) t += "\r\nO que nao deu para repetir\r\n";
    for (const std::string& p : r.problemas) t += "  " + p + "\r\n";
    return t;
}

}  // namespace arc
