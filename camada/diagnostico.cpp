#include "diagnostico.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <map>

namespace arc {

namespace {

// Um quadro está "cheio" de um lado quando esse lado ocupou quase ele todo.
constexpr double kCheio = 0.9;
// Um engasgo é um quadro com mais que isto vezes a mediana.
constexpr double kEngasgo = 1.5;
// A thread que desenha "costuma esperar" quando um décimo dos quadros passa disto no Present.
constexpr double kEsperaMs = 1;
// A partir daqui, o tempo da placa segue o ritmo dos pedidos. Nas gravações do GTA IV deu 0,95 com o
// processador segurando e 0,14 com a placa segurando.
constexpr double kNoRitmo = 0.7;

std::string texto(const char* modelo, ...) {
    char buf[512];
    va_list args;
    va_start(args, modelo);
    std::vsnprintf(buf, sizeof buf, modelo, args);
    va_end(args);
    return buf;
}

// O valor que deixa `parte` dos outros abaixo dele.
double posicao(std::vector<double> v, double parte) {
    if (v.empty()) return 0;
    const size_t i = std::min(v.size() - 1, static_cast<size_t>(static_cast<double>(v.size()) * parte));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(i), v.end());
    return v[i];
}

double mediana(const std::vector<double>& v) { return posicao(v, 0.5); }

// De -1 a 1; zero se um dos lados não varia.
double correlacao(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.empty()) return 0;
    const double n = static_cast<double>(a.size());
    double ma = 0, mb = 0, ab = 0, aa = 0, bb = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        ma += a[i] / n;
        mb += b[i] / n;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        ab += (a[i] - ma) * (b[i] - mb);
        aa += (a[i] - ma) * (a[i] - ma);
        bb += (b[i] - mb) * (b[i] - mb);
    }
    return aa > 1e-9 && bb > 1e-9 ? ab / std::sqrt(aa * bb) : 0;
}

double trabalho(const QuadroMedido& q) { return std::max(0.0, q.total_ms - q.espera_ms); }

double nas_etapas(const QuadroMedido& q) {
    double ms = 0;
    for (const EtapaMedida& e : q.etapas) ms += e.cpu_ms;
    return ms;
}

struct EsperaDaPlaca {
    double sem_espera_ms = -1, ritmo = 0;
};

// Quanto do tempo da placa é espera por pedidos?
//
// Primeiro, o custo de cada etapa sem espera: o décimo mais rápido da mesma etapa em toda a gravação.
// Depois, uma placa de faz de conta com esses custos, que não termina uma etapa antes de o processador
// acabar de pedir. Se o tempo dela sobe e desce junto com o da placa de verdade, a variação da placa
// vem dos pedidos, e não do trabalho dela.
EsperaDaPlaca espera_da_placa(const std::vector<QuadroMedido>& quadros) {
    using Chave = std::pair<std::string, int>;  // o alvo, e a vez dele dentro do quadro
    const auto completo = [](const QuadroMedido& q) {
        return q.total_ms > 0 && q.placa_ms >= 0 && !q.etapas.empty() &&
               std::all_of(q.etapas.begin(), q.etapas.end(), [](const EtapaMedida& e) { return e.placa_ms >= 0; });
    };
    std::map<Chave, std::vector<double>> tempos;
    for (const QuadroMedido& q : quadros) {
        if (!completo(q)) continue;
        std::map<std::string, int> vez;
        for (const EtapaMedida& e : q.etapas) tempos[{e.alvo, vez[e.alvo]++}].push_back(e.placa_ms);
    }
    if (tempos.empty()) return {};
    std::map<Chave, double> custo;
    for (const auto& [chave, v] : tempos) custo[chave] = posicao(v, 0.1);

    std::vector<double> sem_espera, medida, simulada;
    double comeco = 0, livre = 0;  // quando o quadro começa, e quando a placa de faz de conta fica livre
    for (const QuadroMedido& q : quadros) {
        if (q.total_ms <= 0) continue;
        if (completo(q)) {
            std::map<std::string, int> vez;
            double soma = 0, pedido = comeco + q.logica_ms;
            const double inicio = std::max(livre, pedido);
            livre = inicio;
            for (const EtapaMedida& e : q.etapas) {
                const double c = custo[{e.alvo, vez[e.alvo]++}];
                soma += c;
                pedido += e.cpu_ms;
                livre = std::max(livre + c, pedido);
            }
            sem_espera.push_back(soma);
            medida.push_back(q.placa_ms);
            simulada.push_back(livre - inicio);
        }
        comeco += q.total_ms;
    }
    return {mediana(sem_espera), correlacao(medida, simulada)};
}

}  // namespace

Limite limite_do_quadro(const QuadroMedido& q) {
    if (q.total_ms <= 0) return Limite::tela;
    const bool placa = q.placa_ms >= 0 && q.placa_ms >= kCheio * q.total_ms;
    const bool processador = trabalho(q) >= kCheio * q.total_ms;
    if (placa && processador) return Limite::os_dois;
    if (placa) return Limite::placa;
    if (processador) return Limite::processador;
    return q.placa_ms >= 0 ? Limite::tela : Limite::espera;
}

Diagnostico diagnosticar(const std::vector<QuadroMedido>& quadros) {
    Diagnostico d;
    std::vector<double> total, trab, placa, espera, logica, camada;
    double soma_ms = 0, etapas = 0, desenhos = 0;
    std::map<std::string, PesoDoAlvo> por_alvo;
    std::map<std::string, size_t> com_placa_no_alvo;
    for (const QuadroMedido& q : quadros) {
        if (q.total_ms <= 0) continue;
        ++d.quadros;
        soma_ms += q.total_ms;
        total.push_back(q.total_ms);
        trab.push_back(trabalho(q));
        espera.push_back(q.espera_ms);
        logica.push_back(q.logica_ms);
        camada.push_back(q.camada_ms);
        if (q.placa_ms >= 0) {
            ++d.com_placa;
            placa.push_back(q.placa_ms);
        }
        ++d.por_limite[static_cast<int>(limite_do_quadro(q))];
        etapas += static_cast<double>(q.etapas.size());
        for (const EtapaMedida& e : q.etapas) {
            PesoDoAlvo& p = por_alvo[e.alvo];
            p.alvo = e.alvo;
            p.etapas += 1;
            p.cpu_ms += e.cpu_ms;
            p.desenhos += static_cast<double>(e.desenhos);
            desenhos += static_cast<double>(e.desenhos);
            if (e.placa_ms >= 0) {
                p.placa_ms += e.placa_ms;
                ++com_placa_no_alvo[e.alvo];
            }
        }
    }
    if (d.quadros == 0) return d;
    const double n = static_cast<double>(d.quadros);
    d.fps = 1000.0 * n / soma_ms;
    d.quadro_ms = mediana(total);
    d.trabalho_ms = mediana(trab);
    d.placa_ms = placa.empty() ? -1 : mediana(placa);
    d.espera_ms = mediana(espera);
    d.logica_ms = mediana(logica);
    d.camada_ms = mediana(camada);
    d.etapas = etapas / n;
    d.desenhos = desenhos / n;
    const EsperaDaPlaca ep = espera_da_placa(quadros);
    d.placa_sem_espera_ms = ep.sem_espera_ms;
    d.ritmo_dos_pedidos = ep.ritmo;
    // Os quadros com os dois cheios: a gravação inteira diz de quem são.
    size_t& os_dois = d.por_limite[static_cast<int>(Limite::os_dois)];
    if (posicao(espera, 0.9) > kEsperaMs) {
        d.por_limite[static_cast<int>(Limite::placa)] += os_dois;
        os_dois = 0;
    } else if (d.ritmo_dos_pedidos >= kNoRitmo) {
        d.por_limite[static_cast<int>(Limite::processador)] += os_dois;
        os_dois = 0;
    }
    d.limite = static_cast<Limite>(std::max_element(std::begin(d.por_limite), std::end(d.por_limite)) - std::begin(d.por_limite));

    // Engasgos: onde foi parar o tempo a mais, comparado com a mediana de cada parte.
    const double etapas_mediana = [&] {
        std::vector<double> v;
        for (const QuadroMedido& q : quadros) {
            if (q.total_ms > 0) v.push_back(nas_etapas(q));
        }
        return mediana(v);
    }();
    for (const QuadroMedido& q : quadros) {
        if (q.total_ms <= kEngasgo * d.quadro_ms) continue;
        ++d.engasgos;
        const double a_mais[4] = {q.logica_ms - d.logica_ms, nas_etapas(q) - etapas_mediana, q.espera_ms - d.espera_ms,
                                  q.camada_ms - d.camada_ms};
        switch (std::max_element(a_mais, a_mais + 4) - a_mais) {
            case 0: ++d.engasgos_logica; break;
            case 1: ++d.engasgos_etapas; break;
            case 2: ++d.engasgos_espera; break;
            default: ++d.engasgos_camada; break;
        }
    }

    // Por alvo, em média por quadro. O tempo da placa conta só os quadros que têm.
    for (auto& [alvo, p] : por_alvo) {
        const size_t com = com_placa_no_alvo[alvo];
        p.placa_ms = com ? p.placa_ms / static_cast<double>(com) * p.etapas / n : -1;
        p.etapas /= n;
        p.cpu_ms /= n;
        p.desenhos /= n;
        d.alvos.push_back(p);
    }
    const bool pela_placa = d.placa_ms >= 0 && d.limite != Limite::processador;
    std::sort(d.alvos.begin(), d.alvos.end(), [&](const PesoDoAlvo& a, const PesoDoAlvo& b) {
        return pela_placa ? a.placa_ms > b.placa_ms : a.cpu_ms > b.cpu_ms;
    });
    return d;
}

std::string veredito(const Diagnostico& d) {
    if (d.quadros == 0) return "SALVA. SEM QUADROS";
    switch (d.limite) {
        case Limite::placa: return "SALVA. LIMITE NA PLACA";
        case Limite::processador: return "SALVA. LIMITE NO PROCESSADOR";
        case Limite::tela: return "SALVA. LIMITE NA TELA";
        case Limite::os_dois: return "SALVA. LIMITE NOS DOIS";
        default: return "SALVA. ESPERA NO PRESENT";
    }
}

std::string relatorio(const Diagnostico& d, const std::string& titulo) {
    std::string s = titulo + "\n\n";
    if (d.quadros == 0) return s + "Nenhum quadro gravado.\n";
    const double n = static_cast<double>(d.quadros);
    const auto pct = [&](Limite l) { return 100.0 * static_cast<double>(d.por_limite[static_cast<int>(l)]) / n; };
    const auto fps_de = [](double ms) { return ms > 0 ? 1000.0 / ms : 0.0; };

    s += "QUEM SEGURA O QUADRO\n";
    switch (d.limite) {
        case Limite::placa:
            s += texto("  A placa de video. Ela leva %.1f ms por quadro: no maximo uns %.0f FPS, como esta.\n", d.placa_ms,
                       fps_de(d.placa_ms));
            // O nosso relógio só vê a espera no Present; outra espera pela placa conta como trabalho.
            s += d.trabalho_ms < kCheio * d.quadro_ms
                     ? texto("  O processador tem folga: a thread que desenha trabalha %.1f ms.\n", d.trabalho_ms)
                     : texto("  A thread que desenha tambem aparece ocupada, %.1f ms, mas parte disso pode ser espera pela placa.\n",
                             d.trabalho_ms);
            s += "  Ajuda: menos resolucao (a escala), menos efeitos de tela no jogo.\n";
            break;
        case Limite::processador:
            s += texto("  O processador. A thread que desenha trabalha %.1f ms por quadro: no maximo uns %.0f FPS.\n",
                       d.trabalho_ms, fps_de(d.trabalho_ms));
            if (d.placa_ms >= kCheio * d.quadro_ms) {
                s += texto("  A placa aparece com %.1f ms, mas parte disso e espera por pedidos do processador.\n", d.placa_ms);
                s += texto("  Sem esperar, ela precisaria de uns %.1f ms (estimativa). Menos resolucao quase nao ajuda aqui.\n",
                           d.placa_sem_espera_ms);
            } else if (d.placa_ms >= 0) {
                s += texto("  A placa tem folga: leva %.1f ms.\n", d.placa_ms);
            }
            s += "  Ajuda: menos desenhos (distancia de visao, sombras), o Vulkan, a fila em outra thread.\n";
            break;
        case Limite::os_dois:
            s += texto("  Os dois parecem cheios: a thread que desenha %.1f ms, a placa %.1f ms, num quadro de %.1f ms.\n",
                       d.trabalho_ms, d.placa_ms, d.quadro_ms);
            s += "  Esta gravacao nao separa um do outro. Para saber: grave de novo com menos resolucao.\n";
            s += "  Se o FPS subir, era a placa; se ficar igual, era o processador.\n";
            break;
        case Limite::tela:
            s += texto("  Ninguem esta cheio: o quadro espera a tela (vsync ou limitador de FPS), %.1f ms por quadro.\n",
                       d.espera_ms);
            s += texto("  A placa usa %.0f%% do quadro e o processador %.0f%%: da para subir qualidade ou resolucao.\n",
                       100.0 * d.placa_ms / d.quadro_ms, 100.0 * d.trabalho_ms / d.quadro_ms);
            break;
        default:
            s += texto("  O quadro espera %.1f ms no Present. Sem o tempo da placa, nao da para dizer se e a placa ou a tela.\n",
                       d.espera_ms);
            break;
    }
    s += texto("  Quadros: placa %.0f%%, processador %.0f%%, tela %.0f%%", pct(Limite::placa), pct(Limite::processador),
               pct(Limite::tela));
    if (d.por_limite[static_cast<int>(Limite::os_dois)]) s += texto(", os dois %.0f%%", pct(Limite::os_dois));
    s += d.por_limite[static_cast<int>(Limite::espera)] ? texto(", espera sem placa %.0f%%\n", pct(Limite::espera)) : "\n";

    s += "\nO QUADRO (medianas)\n";
    s += texto("  %u quadros, %.1f FPS de media, quadro %.2f ms\n", static_cast<unsigned>(d.quadros), d.fps, d.quadro_ms);
    s += texto("  thread que desenha %.2f ms: logica antes de desenhar %.2f, camada ARCSPOT %.2f\n", d.trabalho_ms,
               d.logica_ms, d.camada_ms);
    s += texto("  espera no Present %.2f ms\n", d.espera_ms);
    s += d.placa_ms >= 0 ? texto("  placa %.2f ms (so o jogo; a camada aparece no painel), em %u quadros\n", d.placa_ms,
                                 static_cast<unsigned>(d.com_placa))
                         : "  placa: sem o tempo\n";
    s += texto("  %.0f etapas e %.0f desenhos por quadro\n", d.etapas, d.desenhos);

    s += texto("\nENGASGOS (quadros com mais de %.1f ms)\n", kEngasgo * d.quadro_ms);
    if (d.engasgos == 0) {
        s += "  nenhum\n";
    } else {
        s += texto("  %u: logica antes de desenhar %u, nas etapas %u, espera no Present %u, camada %u\n",
                   static_cast<unsigned>(d.engasgos), static_cast<unsigned>(d.engasgos_logica),
                   static_cast<unsigned>(d.engasgos_etapas), static_cast<unsigned>(d.engasgos_espera),
                   static_cast<unsigned>(d.engasgos_camada));
    }

    s += "\nONDE VAI O TEMPO, POR ALVO (media por quadro)\n";
    s += texto("  %-26s %7s %9s %9s %9s\n", "alvo", "etapas", "desenhos", "processad", "placa");
    size_t linhas = 0;
    for (const PesoDoAlvo& p : d.alvos) {
        if (++linhas > 12) break;
        s += texto("  %-26s %7.1f %9.0f %7.2fms", p.alvo.c_str(), p.etapas, p.desenhos, p.cpu_ms);
        s += p.placa_ms >= 0 ? texto(" %7.2fms\n", p.placa_ms) : "         -\n";
    }
    if (d.alvos.size() > 12) s += texto("  e mais %u alvos\n", static_cast<unsigned>(d.alvos.size() - 12));
    s += "\nComo ler: README, secao Linha do tempo.\n";
    return s;
}

}  // namespace arc
