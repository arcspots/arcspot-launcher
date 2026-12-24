#include "linha_do_tempo.h"

#include <intrin.h>

#include <algorithm>
#include <iterator>
#include <map>

#include "arquivos.h"
#include "funcoes_d3d9.h"

namespace arc {

std::atomic<bool> g_gravando_linha{false};
std::atomic<bool> g_etapa_pendente{false};

namespace {

template <class T>
void soltar_um(T*& objeto) {
    if (objeto) objeto->Release();
    objeto = nullptr;
}

const char* nome_do_formato(int f) {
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
        default: return nullptr;
    }
}

// Um texto que vai entre aspas no arquivo: aspas e barras invertidas quebrariam o formato.
std::string escapar(std::string t) {
    for (char& c : t) {
        if (c == '"') c = '\'';
        if (c == '\\') c = '/';
        if (static_cast<unsigned char>(c) < 32) c = ' ';
    }
    return t;
}

std::string descrever_alvo(UINT largura, UINT altura, int formato) {
    if (largura == 0) return "sem alvo";
    const char* nome = nome_do_formato(formato);
    return nome ? formatar("%ux%u %s", largura, altura, nome) : formatar("%ux%u formato %d", largura, altura, formato);
}

// Um evento completo ("X") do formato de rastros do Chrome, que o Perfetto lê. Tempo em microssegundos.
void evento(std::string& saida, const std::string& nome, DWORD thread, double inicio_ms, double fim_ms,
            const std::string& argumentos = "") {
    saida += formatar("{\"name\":\"%s\",\"ph\":\"X\",\"pid\":1,\"tid\":%lu,\"ts\":%.3f,\"dur\":%.3f", nome.c_str(),
                      static_cast<unsigned long>(thread), inicio_ms * 1000, std::max(0.0, fim_ms - inicio_ms) * 1000);
    if (!argumentos.empty()) saida += ",\"args\":{" + argumentos + "}";
    saida += "},\n";
}

void nome_da_thread(std::string& saida, DWORD thread, const std::string& nome, int ordem) {
    saida += formatar("{\"name\":\"thread_name\",\"ph\":\"M\",\"pid\":1,\"tid\":%lu,\"args\":{\"name\":\"%s\"}},\n",
                      static_cast<unsigned long>(thread), nome.c_str());
    saida += formatar("{\"name\":\"thread_sort_index\",\"ph\":\"M\",\"pid\":1,\"tid\":%lu,\"args\":{\"sort_index\":%d}},\n",
                      static_cast<unsigned long>(thread), ordem);
}

constexpr DWORD kThreadDoQuadro = 1, kThreadDaPlaca = 2;  // números que o Windows nunca dá a uma thread

}  // namespace

LinhaDoTempo& linha_do_tempo() {
    static LinhaDoTempo l;
    return l;
}

void LinhaDoTempo::comecar(IDirect3DDevice9* d, double agora) {
    soltar();
    quadros_.clear();
    quadros_.reserve(kQuadrosMaximo);
    {
        const std::lock_guard<std::mutex> guarda(trava_);
        outras_.clear();
    }
    // As consultas à placa. Sem elas, a linha do tempo sai só com o processador.
    com_placa_ = true;
    for (Volta& v : voltas_) {
        bool ok = SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &v.disjunto)) &&
                  SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &v.frequencia));
        for (IDirect3DQuery9*& m : v.marcas) ok = ok && SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &m));
        if (!ok) {
            com_placa_ = false;
            break;
        }
    }
    if (!com_placa_) {
        registrar("linha do tempo: a placa nao deu as consultas de tempo; sai so com o processador");
        for (Volta& v : voltas_) {
            soltar_um(v.disjunto);
            soltar_um(v.frequencia);
            for (IDirect3DQuery9*& m : v.marcas) soltar_um(m);
        }
    }
    // O alvo que o jogo deixou ligado: o próximo quadro pode começar desenhando nele.
    largura_ = altura_ = 0;
    formato_ = 0;
    IDirect3DSurface9* alvo = nullptr;
    D3DSURFACE_DESC desc = {};
    if (SUCCEEDED(d->GetRenderTarget(0, &alvo)) && alvo) {
        if (SUCCEEDED(alvo->GetDesc(&desc))) {
            largura_ = desc.Width;
            altura_ = desc.Height;
            formato_ = static_cast<int>(desc.Format);
        }
        alvo->Release();
    }
    inicio_ = agora;
    contadores_.zerar();
    ciclo_inicial_ = __rdtsc();
    esperando_ = 0;
    estado_ = Estado::gravando;
    g_gravando_linha = true;
}

void LinhaDoTempo::nova_etapa(IDirect3DSurface9* alvo, double agora) {
    if (!aberto()) return;
    sem_pendencia();  // trocou de alvo antes de desenhar: não houve etapa no alvo anterior
    D3DSURFACE_DESC desc = {};
    if (!alvo || FAILED(alvo->GetDesc(&desc))) desc = {};
    largura_ = desc.Width;
    altura_ = desc.Height;
    formato_ = static_cast<int>(desc.Format);
    abrir_etapa(agora);
}

void LinhaDoTempo::primeira_chamada(double agora) {
    sem_pendencia();
    if (aberto()) abrir_etapa(agora);
}

void LinhaDoTempo::abrir_etapa(double agora) {
    Quadro& q = quadros_.back();
    const FotoDosContadores c = contadores_.ler();
    q.etapas.push_back({agora, largura_, altura_, formato_, c.chamadas, c.desenhos, c.ciclos});
    if (q.volta < 0) return;
    Volta& v = voltas_[q.volta];
    if (v.marcadas < kEtapasComPlaca) v.marcas[v.marcadas++]->Issue(D3DISSUE_END);
}

void LinhaDoTempo::fim_do_jogo(double agora) {
    sem_pendencia();
    if (!aberto()) return;
    Quadro& q = quadros_.back();
    q.fim_jogo = agora;
    const FotoDosContadores c = contadores_.ler();
    q.chamadas = c.chamadas;
    q.desenhos = c.desenhos;
    q.ciclos = c.ciclos;
    if (q.volta < 0) return;
    Volta& v = voltas_[q.volta];
    if (v.marcadas > 0) v.marcas[v.marcadas++]->Issue(D3DISSUE_END);  // o fim da última etapa
    v.frequencia->Issue(D3DISSUE_END);
    v.disjunto->Issue(D3DISSUE_END);
}

void LinhaDoTempo::trecho(const char* nome, double inicio, double fim) {
    if (aberto() && quadros_.back().fim_jogo > 0) quadros_.back().trechos.push_back({nome, inicio, fim});
}

void LinhaDoTempo::outra_thread(int posicao, DWORD thread, double inicio, double fim) {
    if (!g_gravando_linha.load(std::memory_order_relaxed)) return;
    const std::lock_guard<std::mutex> guarda(trava_);
    if (outras_.size() < 100000) outras_.push_back({posicao, thread, inicio, fim});
}

void LinhaDoTempo::colher() {
    for (int i = 0; i < kVoltas; ++i) {
        Volta& v = voltas_[i];
        if (v.quadro < 0) continue;
        Quadro& q = quadros_[static_cast<size_t>(v.quadro)];
        if (q.fim_jogo == 0) continue;  // ainda sendo gravado
        // S_FALSE quer dizer "ainda não". Sem D3DGETDATA_FLUSH, perguntar não força a placa a nada.
        BOOL pulou = FALSE;
        UINT64 frequencia = 0;
        if (v.disjunto->GetData(&pulou, sizeof pulou, 0) != S_OK || v.frequencia->GetData(&frequencia, sizeof frequencia, 0) != S_OK) {
            continue;
        }
        std::vector<uint64_t> marcas(static_cast<size_t>(v.marcadas));
        bool todas = true;
        for (int m = 0; m < v.marcadas && todas; ++m) {
            UINT64 t = 0;
            todas = v.marcas[m]->GetData(&t, sizeof t, 0) == S_OK;
            marcas[static_cast<size_t>(m)] = t;
        }
        if (!todas) continue;
        if (!pulou && frequencia > 0) {
            q.placa = std::move(marcas);
            q.frequencia = frequencia;
        }
        q.volta = -1;
        v.quadro = -1;
        v.marcadas = 0;
    }
}

bool LinhaDoTempo::fim_do_quadro(double entrou, double saiu) {
    if (estado_ == Estado::parada) return false;
    if (aberto()) {
        Quadro& q = quadros_.back();
        q.entrou = entrou;
        q.saiu = saiu;
        if (q.fim_jogo == 0) q.fim_jogo = entrou;
        if (q.volta >= 0 && q.fim_jogo == entrou) {  // a camada não chegou a marcar o fim: este fica sem placa
            voltas_[q.volta].quadro = -1;
            voltas_[q.volta].marcadas = 0;
            q.volta = -1;
        }
    }
    colher();
    if (estado_ == Estado::gravando) {
        const bool chega = static_cast<int>(quadros_.size()) >= kQuadrosMaximo || saiu - inicio_ >= kMsMaximo;
        if (chega) {
            estado_ = Estado::colhendo;
            g_gravando_linha = false;
            ciclo_final_ = __rdtsc();
            ms_final_ = saiu;
        } else {
            quadros_.emplace_back();
            Quadro& q = quadros_.back();
            q.comeco = saiu;
            for (int i = 0; com_placa_ && i < kVoltas; ++i) {
                if (voltas_[i].quadro >= 0) continue;
                voltas_[i].quadro = static_cast<int>(quadros_.size()) - 1;
                voltas_[i].marcadas = 0;
                voltas_[i].disjunto->Issue(D3DISSUE_BEGIN);
                q.volta = i;
                break;
            }
            const FotoDosContadores c = contadores_.ler();
            q.chamadas0 = c.chamadas;
            q.desenhos0 = c.desenhos;
            q.ciclos0 = c.ciclos;
            g_etapa_pendente.store(true, std::memory_order_relaxed);
            return false;
        }
    }
    const bool faltam = std::any_of(std::begin(voltas_), std::end(voltas_), [](const Volta& v) { return v.quadro >= 0; });
    return !faltam || ++esperando_ >= kQuadrosParaColher;
}

double LinhaDoTempo::ciclos_por_ms() const {
    const double ms = ms_final_ - inicio_;
    return ms > 0 ? static_cast<double>(ciclo_final_ - ciclo_inicial_) / ms : 0;
}

std::vector<QuadroMedido> LinhaDoTempo::medir() const {
    std::vector<QuadroMedido> v;
    v.reserve(quadros_.size());
    for (const Quadro& q : quadros_) {
        if (q.saiu == 0) continue;  // o último pode ter ficado aberto
        QuadroMedido m;
        m.total_ms = q.saiu - q.comeco;
        m.espera_ms = q.saiu - q.entrou;
        m.logica_ms = std::max(0.0, (q.etapas.empty() ? q.fim_jogo : q.etapas.front().inicio) - q.comeco);
        m.camada_ms = q.trechos.empty() ? 0 : std::max(q.trechos.back().fim, q.fim_jogo) - q.fim_jogo;
        const bool com_placa = q.placa.size() >= 2 && q.frequencia;
        const auto placa_ms = [&](size_t de, size_t ate) {
            return 1000.0 * static_cast<double>(q.placa[ate] - q.placa[de]) / static_cast<double>(q.frequencia);
        };
        if (com_placa) m.placa_ms = placa_ms(0, q.placa.size() - 1);
        for (size_t e = 0; e < q.etapas.size(); ++e) {
            const Etapa& a = q.etapas[e];
            const bool ultima = e + 1 == q.etapas.size();
            EtapaMedida em;
            em.alvo = descrever_alvo(a.largura, a.altura, a.formato);
            em.cpu_ms = std::max(0.0, (ultima ? q.fim_jogo : std::min(q.etapas[e + 1].inicio, q.fim_jogo)) - std::max(a.inicio, q.comeco));
            em.desenhos = (ultima ? q.desenhos : q.etapas[e + 1].desenhos) - a.desenhos;
            if (com_placa && e + 1 < q.placa.size()) em.placa_ms = placa_ms(e, e + 1);
            m.etapas.push_back(std::move(em));
        }
        v.push_back(std::move(m));
    }
    return v;
}

std::string LinhaDoTempo::json(const std::string& titulo) const {
    const double velocidade = ciclos_por_ms();
    const auto em_ms = [&](uint64_t ciclos) { return velocidade > 0 ? static_cast<double>(ciclos) / velocidade : 0.0; };
    std::string s;
    s.reserve(quadros_.size() * 400 + 4096);
    s += "{\"displayTimeUnit\":\"ms\",\"otherData\":{\"titulo\":\"" + escapar(titulo) + "\"},\"traceEvents\":[\n";
    s += "{\"name\":\"process_name\",\"ph\":\"M\",\"pid\":1,\"args\":{\"name\":\"GTA IV com a camada ARCSPOT\"}},\n";
    nome_da_thread(s, kThreadDoQuadro, "thread que desenha", 0);
    nome_da_thread(s, kThreadDaPlaca, "placa de video (posicao aproximada)", 1);

    double placa_livre = 0;  // onde a placa terminou o quadro anterior, no desenho
    for (size_t n = 0; n < quadros_.size(); ++n) {
        const Quadro& q = quadros_[n];
        if (q.saiu == 0) continue;  // o último pode ter ficado aberto
        const double t0 = inicio_;
        const auto ms = [&](double t) { return t - t0; };
        evento(s, formatar("quadro %u", static_cast<unsigned>(n + 1)), kThreadDoQuadro, ms(q.comeco), ms(q.saiu),
               formatar("\"quadro_ms\":%.3f,\"espera_ms\":%.3f,\"desenhos\":%llu,\"chamadas\":%llu,\"dentro_dx_ms\":%.3f",
                        q.saiu - q.comeco, q.saiu - q.entrou, static_cast<unsigned long long>(q.desenhos - q.desenhos0),
                        static_cast<unsigned long long>(q.chamadas - q.chamadas0), em_ms(q.ciclos - q.ciclos0)));
        evento(s, "jogo", kThreadDoQuadro, ms(q.comeco), ms(q.fim_jogo));
        for (size_t e = 0; e < q.etapas.size(); ++e) {
            const Etapa& a = q.etapas[e];
            const bool ultima = e + 1 == q.etapas.size();
            const double fim = ultima ? q.fim_jogo : std::min(q.etapas[e + 1].inicio, q.fim_jogo);
            const uint64_t chamadas = (ultima ? q.chamadas : q.etapas[e + 1].chamadas) - a.chamadas;
            const uint64_t desenhos = (ultima ? q.desenhos : q.etapas[e + 1].desenhos) - a.desenhos;
            const uint64_t ciclos = (ultima ? q.ciclos : q.etapas[e + 1].ciclos) - a.ciclos;
            std::string args = formatar("\"alvo\":\"%s\",\"desenhos\":%llu,\"chamadas\":%llu,\"dentro_dx_ms\":%.3f",
                                        descrever_alvo(a.largura, a.altura, a.formato).c_str(),
                                        static_cast<unsigned long long>(desenhos), static_cast<unsigned long long>(chamadas),
                                        em_ms(ciclos));
            if (e + 1 < q.placa.size() && q.frequencia) {
                args += formatar(",\"placa_ms\":%.3f", 1000.0 * static_cast<double>(q.placa[e + 1] - q.placa[e]) /
                                                           static_cast<double>(q.frequencia));
            }
            evento(s, formatar("etapa %u: %s (%llu desenhos)", static_cast<unsigned>(e + 1),
                               descrever_alvo(a.largura, a.altura, a.formato).c_str(), static_cast<unsigned long long>(desenhos)),
                   kThreadDoQuadro, ms(std::max(a.inicio, q.comeco)), ms(fim), args);
        }
        if (!q.trechos.empty()) {
            evento(s, "camada ARCSPOT", kThreadDoQuadro, ms(q.fim_jogo), ms(std::max(q.trechos.back().fim, q.fim_jogo)));
            for (const Trecho& t : q.trechos) evento(s, t.nome, kThreadDoQuadro, ms(t.inicio), ms(t.fim));
        }
        evento(s, "Present (espera)", kThreadDoQuadro, ms(std::max(q.entrou, q.fim_jogo)), ms(q.saiu));

        // A placa: cada etapa dura da sua marca até a seguinte. A posição na linha é aproximada: o
        // relógio da placa não é o do processador, então o quadro começa quando a primeira etapa foi
        // pedida, ou quando a placa terminou o anterior.
        if (q.placa.size() >= 2 && q.frequencia) {
            const auto placa_ms = [&](size_t i) {
                return 1000.0 * static_cast<double>(q.placa[i] - q.placa[0]) / static_cast<double>(q.frequencia);
            };
            const double comeco = std::max(ms(q.etapas.front().inicio), placa_livre);
            evento(s, formatar("quadro %u na placa", static_cast<unsigned>(n + 1)), kThreadDaPlaca, comeco,
                   comeco + placa_ms(q.placa.size() - 1));
            for (size_t e = 0; e + 1 < q.placa.size(); ++e) {
                const Etapa& a = q.etapas[e];
                evento(s, formatar("etapa %u: %s", static_cast<unsigned>(e + 1), descrever_alvo(a.largura, a.altura, a.formato).c_str()),
                       kThreadDaPlaca, comeco + placa_ms(e), comeco + placa_ms(e + 1));
            }
            placa_livre = comeco + placa_ms(q.placa.size() - 1);
        }
    }

    // Outras threads do jogo chamando o DirectX: carregar texturas, criar buffers...
    std::map<DWORD, int> ordem;
    {
        const std::lock_guard<std::mutex> guarda(trava_);
        for (const OutraChamada& o : outras_) {
            if (ordem.emplace(o.thread, static_cast<int>(ordem.size()) + 2).second) {
                nome_da_thread(s, o.thread, formatar("outra thread do jogo (%lu)", static_cast<unsigned long>(o.thread)),
                               static_cast<int>(ordem.size()) + 1);
            }
            evento(s, kNomesDoDevice[o.posicao], o.thread, o.inicio - inicio_, o.fim - inicio_);
        }
    }
    if (s.size() >= 2 && s.compare(s.size() - 2, 2, ",\n") == 0) s.erase(s.size() - 2);
    s += "\n]}\n";
    return s;
}

void LinhaDoTempo::soltar() {
    for (Volta& v : voltas_) {
        soltar_um(v.disjunto);
        soltar_um(v.frequencia);
        for (IDirect3DQuery9*& m : v.marcas) soltar_um(m);
        v.quadro = -1;
        v.marcadas = 0;
    }
    com_placa_ = false;
    estado_ = Estado::parada;
    g_gravando_linha = false;
    sem_pendencia();
}

}  // namespace arc
