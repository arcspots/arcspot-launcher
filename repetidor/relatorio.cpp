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

double por_cento(double parte, double todo) { return todo > 0 ? 100 * parte / todo : 0; }

std::string em_ms(double v) {
    char t[32];
    std::snprintf(t, sizeof t, v < 0 ? "        -" : "%9.3f", v);
    return t;
}

}  // namespace

Imagem32 abrir_pontos(uint32_t largura, uint32_t altura, uint32_t formato, const uint8_t* p, size_t passo) {
    Imagem32 i;
    const bool oito = formato == 21 || formato == 22;
    const bool dez = formato == 35, dez_invertido = formato == 31, cinco = formato == 23;
    const bool invertido = formato == 32 || formato == 33;
    const bool real = formato == 114, meio = formato == 113;
    if (!oito && !dez && !dez_invertido && !cinco && !invertido && !real && !meio) return i;
    i.largura = largura;
    i.altura = altura;
    i.px.resize(static_cast<size_t>(largura) * altura * 4);
    // Um float de 16 bits, só o bastante para mostrar na tela.
    const auto de_meio = [](uint16_t h) {
        const int e = h >> 10 & 31;
        const float m = static_cast<float>(h & 1023) / 1024;
        const float v = e == 0 ? m / 16384 : std::ldexp(1 + m, e - 15);
        return h & 0x8000 || e == 31 ? 0.f : v;
    };
    const auto byte = [](float v) { return static_cast<uint8_t>(std::lround(std::min(std::max(v, 0.f), 1.f) * 255)); };
    for (uint32_t y = 0; y < altura; ++y) {
        const uint8_t* l = p + y * passo;
        uint8_t* s = i.px.data() + static_cast<size_t>(y) * largura * 4;
        for (uint32_t x = 0; x < largura; ++x, s += 4) {
            if (meio) {
                for (int c = 0; c < 3; ++c) s[2 - c] = byte(de_meio(quadro_gravado::ler_em<uint16_t>(l, static_cast<size_t>(x) * 8 + static_cast<size_t>(c) * 2)));
            } else if (real) {
                s[0] = s[1] = s[2] = byte(quadro_gravado::ler_em<float>(l, static_cast<size_t>(x) * 4));
            } else if (cinco) {
                const uint16_t v = quadro_gravado::ler_em<uint16_t>(l, static_cast<size_t>(x) * 2);
                s[0] = static_cast<uint8_t>((v & 31) * 255 / 31);
                s[1] = static_cast<uint8_t>((v >> 5 & 63) * 255 / 63);
                s[2] = static_cast<uint8_t>((v >> 11) * 255 / 31);
            } else {
                const uint32_t v = quadro_gravado::ler_em<uint32_t>(l, static_cast<size_t>(x) * 4);
                if (oito || invertido) {
                    for (int c = 0; c < 3; ++c) s[oito ? c : 2 - c] = static_cast<uint8_t>(v >> (c * 8));
                } else {
                    for (int c = 0; c < 3; ++c) s[dez ? c : 2 - c] = static_cast<uint8_t>(v >> (c * 10 + 2));
                }
            }
            s[3] = 255;
        }
    }
    return i;
}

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
    if (!r.parou.empty()) t += "INCOMPLETO: parou em " + r.parou + "\r\n";
    t += "\r\nARCSPOT " + texto("versao") + ", quadro gravado no jogo em " + texto("api") + ", " + texto("resolucao") + ", " + texto("mods") + "\r\n";
    t += "Repetido em " + r.placa + ", com " + r.dll + "\r\n";
    if (!r.quando.empty()) t += "Repetido por " + r.quando + "\r\n";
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

    if (!r.cortes.empty()) {
        t += "\r\nQuanto pesam as etapas em imagens pequenas (o quadro sem os desenhos delas)\r\n";
        t += "                                      desenhos  processador     placa     total   pontos que mudam\r\n";
        const auto menos = [](double sem, double com) {
            char v[32];
            std::snprintf(v, sizeof v, sem < 0 || com < 0 ? "       -" : "%+8.2f", sem - com);
            return std::string(v);
        };
        t += linha("  %-34s %8s  %11.2f  %8.2f  %8.2f", "o quadro inteiro", "", r.base_dos_cortes.cpu_ms, r.base_dos_cortes.placa_ms, r.base_dos_cortes.total_ms);
        for (const MedidaDoCorte& c : r.cortes) {
            t += linha("  %-34s %8u     %s  %s  %s   %15.1f%%", c.nome.c_str(), c.desenhos, menos(c.tempo.cpu_ms, r.base_dos_cortes.cpu_ms).c_str(),
                       menos(c.tempo.placa_ms, r.base_dos_cortes.placa_ms).c_str(), menos(c.tempo.total_ms, r.base_dos_cortes.total_ms).c_str(),
                       c.imagem.comparou ? 100 - c.imagem.proximos : 0.0);
        }
        t += "  E o maximo que da para ganhar pulando essas etapas; atualizar um quadro sim, outro nao, da a metade.\r\n";
        t += "  A logica do jogo que prepara esses desenhos nao esta aqui, e a camada nao consegue pular ela.\r\n";
    }

    if (r.motor.tentou) {
        t += "\r\nO motor proprio (Vulkan direto, sem Direct3D)\r\n";
        if (!r.motor.erro.empty()) {
            t += "  nao desenhou: " + r.motor.erro + "\r\n";
        } else {
            t += imagem("com a do jogo", r.motor.com_o_jogo);
            t += imagem("com a repetida pelo Direct3D 9", r.motor.com_o_d3d9);
            if (r.motor.nucleos > 1) t += imagem("com um nucleo e com varios", r.motor.um_e_varios);
            t += "                                       processador     placa     total\r\n";
            t += tempo("pelo Direct3D 9", r.motor.d3d9);
            t += tempo("pelo motor, um nucleo", r.motor.motor);
            if (r.motor.nucleos > 1) t += tempo(("pelo motor, " + std::to_string(r.motor.nucleos) + " nucleos").c_str(), r.motor.varios);
            t += linha("  Com um nucleo, %.2f ms do processador sao a conta do motor, sem o driver. Mandou %.1f MB para a placa.", r.motor.conta_ms, r.motor.enviados_mb);
            t += "  Medidos alternados. No motor, o processador inclui todo o trabalho. No Direct3D 9 pelo DXVK, uma\r\n";
            t += "  parte vai para outra thread e nao aparece aqui: por isso, compare tambem o total.\r\n";
            t += linha("  %u desenhos, %u etapas, %u pipelines", r.motor.desenhos, r.motor.etapas, r.motor.pipelines);
            for (const std::string& p : r.motor.problemas) t += "  FALTA NO MOTOR: " + p + "\r\n";
        }
    }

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
    const std::vector<EtapaGravada> e = etapas(g);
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
