#include "raio_x.h"

#include <d3d9.h>
#include <intrin.h>

#include <algorithm>
#include <cstdio>
#include <iterator>

#include "arquivos.h"
#include "linha_do_tempo.h"
#include "quadro.h"

namespace arc {

ContadoresDoRaioX g_contadores;  // zerados ao abrir, por serem globais
std::atomic<DWORD> g_thread_do_quadro{0};

namespace {

// Mede uma função e segue para a verdadeira com os mesmos argumentos. Os tipos vêm do próprio
// d3d9.h, por isso não há como errar a quantidade de argumentos.
template <int Posicao, class Resposta, class... Argumentos>
Resposta STDMETHODCALLTYPE cronometrar(Capa* eu, Argumentos... argumentos) {
    void* d = eu->verdadeiro;
    using Funcao = Resposta(STDMETHODCALLTYPE*)(void*, Argumentos...);
    const auto verdadeira = reinterpret_cast<Funcao>((*static_cast<void***>(d))[Posicao]);
    // Chamadas de outra thread (carregar texturas, criar buffers) são contadas à parte e, se a
    // linha do tempo estiver gravando, vão para ela com o horário.
    const DWORD thread = GetCurrentThreadId();
    const bool outra = thread != g_thread_do_quadro.load(std::memory_order_relaxed);
    const bool anotar = outra && g_gravando_linha.load(std::memory_order_relaxed);
    const double comecou = anotar ? agora_ms() : 0;
    if (!outra && g_etapa_pendente.load(std::memory_order_relaxed)) linha_do_tempo().primeira_chamada(agora_ms());
    const uint64_t inicio = __rdtsc();
    const Resposta r = verdadeira(d, argumentos...);
    g_contadores.ciclos[Posicao].fetch_add(static_cast<uint32_t>(__rdtsc() - inicio), std::memory_order_relaxed);
    g_contadores.vezes[Posicao].fetch_add(1, std::memory_order_relaxed);
    if (outra) g_contadores.outras_threads.fetch_add(1, std::memory_order_relaxed);
    if (anotar) linha_do_tempo().outra_thread(Posicao, thread, comecou, agora_ms());
    return r;
}

// A troca de alvo também marca o começo de uma etapa na linha do tempo.
constexpr int kSetRenderTarget = posicao_de("SetRenderTarget");
HRESULT STDMETHODCALLTYPE trocar_alvo(Capa* eu, DWORD indice, IDirect3DSurface9* alvo) {
    if (indice == 0 && g_gravando_linha.load(std::memory_order_relaxed) &&
        GetCurrentThreadId() == g_thread_do_quadro.load(std::memory_order_relaxed)) {
        linha_do_tempo().nova_etapa(alvo, agora_ms());
    }
    return cronometrar<kSetRenderTarget, HRESULT, DWORD, IDirect3DSurface9*>(eu, indice, alvo);
}

template <int Posicao, class Resposta, class Classe, class... Argumentos>
Nossa cronometro(Resposta (STDMETHODCALLTYPE Classe::*)(Argumentos...)) {
    static_assert(Posicao >= 0, "essa funcao nao existe no d3d9.h");
    return {Posicao, reinterpret_cast<void*>(&cronometrar<Posicao, Resposta, Argumentos...>)};
}

// O d3d9.h da Microsoft marca as funções como "nothrow", e no C++17 isso pode fazer parte do tipo.
template <int Posicao, class Resposta, class Classe, class... Argumentos>
Nossa cronometro(Resposta (STDMETHODCALLTYPE Classe::*)(Argumentos...) noexcept) {
    static_assert(Posicao >= 0, "essa funcao nao existe no d3d9.h");
    return {Posicao, reinterpret_cast<void*>(&cronometrar<Posicao, Resposta, Argumentos...>)};
}

#define CRONOMETRAR(nome) cronometro<posicao_de(#nome)>(&IDirect3DDevice9::nome)

bool comeca_com(const char* texto, const char* inicio) {
    while (*inicio && *texto == *inicio) ++texto, ++inicio;
    return *inicio == 0;
}

bool desenho[kFuncoesDoDevice] = {};
const bool calculado = [] {
    for (int i = 0; i < kFuncoesDoDevice; ++i) desenho[i] = comeca_com(kNomesDoDevice[i], "Draw");
    return true;
}();

uint32_t diferenca(std::atomic<uint32_t>& contador, uint32_t& antes) {
    const uint32_t agora = contador.load(std::memory_order_relaxed);
    const uint32_t d = agora - antes;  // certo mesmo quando o contador dá a volta
    antes = agora;
    return d;
}

}  // namespace

const std::vector<Nossa>& funcoes_cronometradas() {
    // As que um jogo de DirectX 9 chama milhares de vezes por quadro, e as que mexem na placa toda.
    static const std::vector<Nossa> lista = {
        CRONOMETRAR(DrawPrimitive),
        CRONOMETRAR(DrawIndexedPrimitive),
        CRONOMETRAR(DrawPrimitiveUP),
        CRONOMETRAR(DrawIndexedPrimitiveUP),
        CRONOMETRAR(SetRenderState),
        CRONOMETRAR(SetSamplerState),
        CRONOMETRAR(SetTextureStageState),
        CRONOMETRAR(SetTexture),
        CRONOMETRAR(SetVertexShader),
        CRONOMETRAR(SetPixelShader),
        CRONOMETRAR(SetVertexShaderConstantF),
        CRONOMETRAR(SetVertexShaderConstantI),
        CRONOMETRAR(SetVertexShaderConstantB),
        CRONOMETRAR(SetPixelShaderConstantF),
        CRONOMETRAR(SetPixelShaderConstantI),
        CRONOMETRAR(SetPixelShaderConstantB),
        CRONOMETRAR(SetVertexDeclaration),
        CRONOMETRAR(SetFVF),
        CRONOMETRAR(SetStreamSource),
        CRONOMETRAR(SetStreamSourceFreq),
        CRONOMETRAR(SetIndices),
        CRONOMETRAR(SetTransform),
        {kSetRenderTarget, reinterpret_cast<void*>(&trocar_alvo)},
        CRONOMETRAR(SetDepthStencilSurface),
        CRONOMETRAR(SetViewport),
        CRONOMETRAR(SetScissorRect),
        CRONOMETRAR(Clear),
        CRONOMETRAR(BeginScene),
        CRONOMETRAR(EndScene),
        CRONOMETRAR(StretchRect),
        CRONOMETRAR(UpdateSurface),
        CRONOMETRAR(UpdateTexture),
        // Criar recursos: raro, mas é o que outras threads do jogo fazem ao carregar a cidade.
        CRONOMETRAR(CreateTexture),
        CRONOMETRAR(CreateCubeTexture),
        CRONOMETRAR(CreateVertexBuffer),
        CRONOMETRAR(CreateIndexBuffer),
        CRONOMETRAR(CreateVertexDeclaration),
        CRONOMETRAR(CreateVertexShader),
        CRONOMETRAR(CreatePixelShader),
    };
    return lista;
}

bool e_desenho(int posicao) { return calculado && desenho[posicao]; }

void Acumulador::zerar() {
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        vezes_[i] = g_contadores.vezes[i].load(std::memory_order_relaxed);
        ciclos_[i] = g_contadores.ciclos[i].load(std::memory_order_relaxed);
    }
    soma_ = FotoDosContadores();
}

FotoDosContadores Acumulador::ler() {
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        const uint32_t v = diferenca(g_contadores.vezes[i], vezes_[i]);
        soma_.chamadas += v;
        if (desenho[i]) soma_.desenhos += v;
        soma_.ciclos += diferenca(g_contadores.ciclos[i], ciclos_[i]);
    }
    return soma_;
}

bool tem_relogio(int posicao) {
    const auto& l = funcoes_cronometradas();
    return std::any_of(l.begin(), l.end(), [&](const Nossa& n) { return n.posicao == posicao; });
}

void RaioX::comecar(double agora_ms) {
    *this = RaioX();
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        vezes_antes_[i] = g_contadores.vezes[i].load(std::memory_order_relaxed);
        ciclos_antes_[i] = g_contadores.ciclos[i].load(std::memory_order_relaxed);
    }
    outras_antes_ = g_contadores.outras_threads.load(std::memory_order_relaxed);
    ciclo_inicial_ = __rdtsc();
    ms_inicial_ = agora_ms;
    primeiro_ = true;
}

void RaioX::zerar() {
    std::fill(std::begin(vezes_), std::end(vezes_), 0);
    std::fill(std::begin(ciclos_), std::end(ciclos_), 0);
    quadros_ = 0;
    tempo_ms_ = espera_ms_ = 0;
    outras_ = 0;
}

double RaioX::ciclos_por_ms(double agora_ms) const {
    // O relógio do processador não diz a própria velocidade: compara com o do Windows. Com menos
    // de 50 ms a conta ainda é imprecisa.
    const double passou = agora_ms - ms_inicial_;
    return passou < 50 ? 0 : static_cast<double>(__rdtsc() - ciclo_inicial_) / passou;
}

FotoDoQuadro RaioX::fechar_quadro(double agora_ms, float quadro_ms, float espera_ms) {
    uint64_t chamadas = 0, desenhos = 0, ciclos = 0;
    const bool primeiro = primeiro_;
    primeiro_ = false;
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        const uint32_t v = diferenca(g_contadores.vezes[i], vezes_antes_[i]);
        const uint32_t c = diferenca(g_contadores.ciclos[i], ciclos_antes_[i]);
        if (primeiro) continue;
        vezes_[i] += v;
        ciclos_[i] += c;
        chamadas += v;
        ciclos += c;
        if (desenho[i]) desenhos += v;
    }
    const uint32_t outras = diferenca(g_contadores.outras_threads, outras_antes_);
    if (primeiro) return {};
    ++quadros_;
    tempo_ms_ += quadro_ms;
    espera_ms_ += espera_ms;
    outras_ += outras;
    const double velocidade = ciclos_por_ms(agora_ms);
    if (velocidade > 0) velocidade_ = velocidade;
    FotoDoQuadro f;
    f.chamadas = static_cast<float>(chamadas);
    f.desenhos = static_cast<float>(desenhos);
    if (velocidade > 0) f.dentro_ms = static_cast<float>(static_cast<double>(ciclos) / velocidade);
    return f;
}

std::string RaioX::relatorio(const std::string& titulo) const {
    const double velocidade = velocidade_;
    const double q = quadros_ ? static_cast<double>(quadros_) : 1;
    uint64_t chamadas = 0, desenhos = 0, ciclos = 0;
    std::vector<int> usadas;
    for (int i = 0; i < kFuncoesDoDevice; ++i) {
        chamadas += vezes_[i];
        ciclos += ciclos_[i];
        if (desenho[i]) desenhos += vezes_[i];
        if (vezes_[i]) usadas.push_back(i);
    }
    std::sort(usadas.begin(), usadas.end(), [&](int a, int b) { return vezes_[a] > vezes_[b]; });
    const auto em_ms = [&](uint64_t c) { return velocidade > 0 ? static_cast<double>(c) / velocidade / q : 0; };

    std::string t = titulo + "\r\n";
    t += formatar("%llu quadros, %.1f s\r\n\r\n", static_cast<unsigned long long>(quadros_), tempo_ms_ / 1000);
    t += "Por quadro, em media\r\n";
    t += formatar("  quadro                %8.2f ms\r\n", tempo_ms_ / q);
    t += formatar("  espera no Present     %8.2f ms  (placa de video ou vsync)\r\n", espera_ms_ / q);
    t += formatar("  chamadas ao device    %8.0f\r\n", static_cast<double>(chamadas) / q);
    t += formatar("  desenhos              %8.0f\r\n", static_cast<double>(desenhos) / q);
    t += formatar("  dentro do DirectX     %8.2f ms  (%.0f%% do quadro, so nas funcoes com relogio)\r\n", em_ms(ciclos),
                  tempo_ms_ > 0 ? 100 * em_ms(ciclos) * q / tempo_ms_ : 0);
    t += formatar("  de outras threads     %8.1f chamadas  (as com relogio; o resto vem da thread que desenha)\r\n\r\n",
                  static_cast<double>(outras_) / q);
    t += "Funcao                            vezes/quadro   ms/quadro   us/chamada\r\n";
    for (int i : usadas) {
        const double vezes = static_cast<double>(vezes_[i]) / q;
        if (!tem_relogio(i)) {
            t += formatar("%-32s %13.1f           -            -\r\n", kNomesDoDevice[i], vezes);
            continue;
        }
        const double ms = em_ms(ciclos_[i]);
        t += formatar("%-32s %13.1f %11.3f %12.2f\r\n", kNomesDoDevice[i], vezes, ms, vezes > 0 ? 1000 * ms / vezes : 0);
    }
    t += formatar("\r\n%u funcoes diferentes foram chamadas. As sem relogio sao so contadas.\r\n",
                  static_cast<unsigned>(usadas.size()));
    t += "Nao entram Present, PresentEx, Reset, GetSwapChain e QueryInterface, que passam pela camada.\r\n";
    return t;
}

}  // namespace arc
