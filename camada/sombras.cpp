#include "sombras.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "arquivos.h"
#include "comparacao.h"
#include "funcoes_d3d9.h"
#include "raio_x.h"

namespace arc {

std::atomic<void**> g_embaixo_das_sombras{nullptr};

// ---------------------------------------------------------------- a conta

namespace {

constexpr UINT kMundo = 0, kVista = 60;  // o primeiro ajuste de cada matriz, nos shaders do GTA IV
constexpr float kFolga = 2;              // em pontos, na borda do mapa
constexpr float kFolgaDoCentro = 1 / 32.f;  // a placa arredonda as posições para 1/256 de ponto

}  // namespace

bool nao_pinta(const Caixa& c, const float* mundo, const float* vista, const Janela& j) {
    for (int eixo = 0; eixo < 2; ++eixo) {
        const auto levar = [&](const float* m) { return m[0] * vista[eixo] + m[1] * vista[4 + eixo] + m[2] * vista[8 + eixo]; };
        float meio = levar(mundo + 12) + vista[12 + eixo], metade = 0;
        for (int i = 0; i < 3; ++i) {
            const float a = levar(mundo + 4 * i);
            meio += a * c.meio[i];
            metade += std::fabs(a) * c.metade[i];
        }
        // Escrito assim, um número inválido dá falso, e o objeto é desenhado.
        const float meia_janela = j.tamanho[eixo] / 2, borda = 1 + kFolga / meia_janela;
        if (meio - metade > borda || meio + metade < -borda) return true;
        // No Direct3D 9 o centro de cada ponto é um número inteiro. Sem nenhum inteiro no caminho, nada é pintado.
        const float raio = metade * meia_janela + kFolgaDoCentro;
        if (!j.por_centro || !(raio < 0.5f)) continue;
        const float onde = j.inicio[eixo] + (1 + (eixo ? -meio : meio)) * meia_janela;
        if (std::floor(onde + raio) < std::ceil(onde - raio)) return true;
    }
    return false;
}

// ---------------------------------------------------------------- reconhecer o shader

namespace {

enum Registrador : uint32_t { kTemporario = 0, kEntrada = 1, kConstante = 2, kSaida = 6 };
constexpr uint32_t kFimDoShader = 0x0000FFFF, kDeclarar = 31, kDefinir = 81;

struct Vetor {
    double v[4] = {};
};

uint32_t tipo_do_registrador(uint32_t p) { return (p >> 28 & 7) | (p >> 8 & 0x18); }

// Uma máquina pequena, com só as instruções de uma transformação simples. Qualquer outra: não sabe.
class Maquina {
public:
    Maquina(const uint32_t* codigo, size_t palavras) : codigo_(codigo), palavras_(palavras) {}
    Vetor constantes[256], entradas[16];
    int entrada_da_posicao = -1, saida_da_posicao = -1;

    bool rodar(Vetor& posicao) {
        if (palavras_ < 2 || codigo_[0] != 0xFFFE0300) return false;  // vs_3_0
        escritos_ = 0;
        // Os ajustes escritos no próprio código valem mais que os do jogo, e podem vir em qualquer lugar.
        if (!andar([&](uint32_t instrucao, const uint32_t* a, size_t n) { return instrucao != kDefinir || definir(a, n); })) return false;
        if (!andar([&](uint32_t instrucao, const uint32_t* a, size_t n) { return executar(instrucao, a, n); })) return false;
        if (saida_da_posicao < 0 || escritos_ != 0xF) return false;
        posicao = saidas_[saida_da_posicao];
        return true;
    }

private:
    template <class F>
    bool andar(F f) const {
        for (size_t i = 1; i < palavras_;) {
            const uint32_t p = codigo_[i], instrucao = p & 0xFFFF;
            if (p == kFimDoShader) return true;
            const size_t n = instrucao == 0xFFFE ? p >> 16 & 0x7FFF : p >> 24 & 0xF;
            if (i + n >= palavras_) return false;
            if (instrucao != 0xFFFE && ((p >> 28 & 1) || !f(instrucao, codigo_ + i + 1, n))) return false;  // o bit 28 é um "se"
            i += 1 + n;
        }
        return false;
    }
    bool definir(const uint32_t* a, size_t n) {
        const uint32_t qual = a[0] & 0x7FF;
        if (n != 5 || tipo_do_registrador(a[0]) != kConstante || qual >= 256) return false;
        for (int k = 0; k < 4; ++k) {
            float f;
            std::memcpy(&f, &a[1 + k], sizeof f);
            constantes[qual].v[k] = f;
        }
        return true;
    }
    bool declarar(const uint32_t* a, size_t n) {
        if (n != 2) return false;
        const uint32_t tipo = tipo_do_registrador(a[1]), qual = a[1] & 0x7FF;
        if (qual >= 16) return false;
        if ((a[0] & 0x1F) != 0 || (a[0] >> 16 & 0xF) != 0) return true;  // não é a posição
        if (tipo == kEntrada) entrada_da_posicao = static_cast<int>(qual);
        if (tipo == kSaida) saida_da_posicao = static_cast<int>(qual);
        return true;
    }
    bool ler(uint32_t p, Vetor& v) const {
        const uint32_t qual = p & 0x7FF, sinal = p >> 24 & 0xF;
        const Vetor* de = nullptr;
        switch (tipo_do_registrador(p)) {
            case kTemporario: de = qual < 32 ? &temporarios_[qual] : nullptr; break;
            case kEntrada: de = qual < 16 ? &entradas[qual] : nullptr; break;
            case kConstante: de = qual < 256 ? &constantes[qual] : nullptr; break;
            default: break;
        }
        if (!de || (p >> 13 & 1) || sinal > 1) return false;  // endereço relativo, ou valor absoluto e afins
        for (int k = 0; k < 4; ++k) v.v[k] = de->v[p >> (16 + 2 * k) & 3] * (sinal ? -1 : 1);
        return true;
    }
    bool executar(uint32_t instrucao, const uint32_t* a, size_t n) {
        if (instrucao == 0 || instrucao == kDefinir) return true;
        if (instrucao == kDeclarar) return declarar(a, n);
        const size_t lidos = instrucao == 1 ? 1 : instrucao == 4 ? 3 : 2;
        if (n != lidos + 1) return false;
        Vetor x[3], r;
        for (size_t i = 0; i < lidos; ++i) {
            if (!ler(a[1 + i], x[i])) return false;
        }
        const auto soma = [&](int quantos) {
            double s = 0;
            for (int k = 0; k < quantos; ++k) s += x[0].v[k] * x[1].v[k];
            return s;
        };
        for (int k = 0; k < 4; ++k) {
            const double p = x[0].v[k], q = x[1].v[k];
            switch (instrucao) {
                case 1: r.v[k] = p; break;                // mov
                case 2: r.v[k] = p + q; break;            // add
                case 4: r.v[k] = p * q + x[2].v[k]; break;  // mad
                case 5: r.v[k] = p * q; break;            // mul
                case 8: r.v[k] = soma(3); break;          // dp3
                case 9: r.v[k] = soma(4); break;          // dp4
                case 10: r.v[k] = std::min(p, q); break;  // min
                case 11: r.v[k] = std::max(p, q); break;  // max
                default: return false;
            }
        }
        const uint32_t tipo = tipo_do_registrador(a[0]), qual = a[0] & 0x7FF, quais = a[0] >> 16 & 0xF;
        if ((a[0] >> 13 & 1) || (a[0] >> 20 & 1)) return false;  // endereço relativo, ou preso entre 0 e 1
        Vetor* para = tipo == kTemporario && qual < 32 ? &temporarios_[qual] : tipo == kSaida && qual < 16 ? &saidas_[qual] : nullptr;
        if (!para) return false;
        for (int k = 0; k < 4; ++k) {
            if (quais >> k & 1) para->v[k] = r.v[k];
        }
        if (tipo == kSaida && static_cast<int>(qual) == saida_da_posicao) escritos_ |= quais;
        return true;
    }

    const uint32_t* codigo_;
    size_t palavras_;
    Vetor temporarios_[32], saidas_[16];
    uint32_t escritos_ = 0;
};

}  // namespace

bool so_duas_matrizes(const uint32_t* codigo, size_t palavras) {
    uint32_t semente = 12345;
    const auto sorteio = [&] {
        semente = semente * 1664525u + 1013904223u;
        return static_cast<double>(semente >> 8) / (1 << 24) * 4 - 2;
    };
    for (int vez = 0; vez < 8; ++vez) {
        Maquina m(codigo, palavras);
        for (Vetor& v : m.constantes) std::generate(std::begin(v.v), std::end(v.v), sorteio);
        for (Vetor& v : m.entradas) std::generate(std::begin(v.v), std::end(v.v), sorteio);
        for (Vetor& v : m.entradas) v.v[3] = 1;  // uma posição de três números chega com 1 no quarto
        const auto c = [&](UINT i) { return m.constantes[i]; };
        const Vetor mundo[4] = {c(kMundo), c(kMundo + 1), c(kMundo + 2), c(kMundo + 3)};
        const Vetor vista[4] = {c(kVista), c(kVista + 1), c(kVista + 2), c(kVista + 3)};
        Vetor saiu;
        if (!m.rodar(saiu) || m.entrada_da_posicao < 0) return false;
        const Vetor& p = m.entradas[m.entrada_da_posicao];
        double no_mundo[3];
        for (int k = 0; k < 3; ++k) no_mundo[k] = p.v[0] * mundo[0].v[k] + p.v[1] * mundo[1].v[k] + p.v[2] * mundo[2].v[k] + mundo[3].v[k];
        for (int k = 0; k < 2; ++k) {
            const double certo = no_mundo[0] * vista[0].v[k] + no_mundo[1] * vista[1].v[k] + no_mundo[2] * vista[2].v[k] + vista[3].v[k];
            if (!(std::fabs(saiu.v[k] - certo) < 1e-6)) return false;
        }
        if (saiu.v[3] != 1) return false;  // com perspectiva a conta seria outra
    }
    return true;
}

// ---------------------------------------------------------------- ligar, desligar e esquecer

Sombras& sombras() {
    static Sombras s;
    return s;
}

void Sombras::ligar(bool ligado) {
    soltar();
    ligado_ = ligado;
}

void Sombras::pausar(bool pausado) {
    if (pausado != pausado_) soltar();  // pode ter nascido ou mudado algo sem passar por aqui
    pausado_ = pausado;
}

void Sombras::soltar() {
    no_mapa_ = viu_mapa_ = havia_mapa_ = false;
    pulados_ = pulados_antes_ = total_ = leituras_ = 0;
    avisou_que_pulou_ = avisou_da_malha_ = desistiu_ = false;
    shaders_.clear();
    formatos_.clear();
    buffers_.clear();
    dono_ = nullptr;
    vertices_ = nullptr;
}

void Sombras::buffer_criado(const void* b) {
    const std::lock_guard<std::mutex> guarda(trava_);
    // Enquanto o jogo carrega e não desenha sombras, ninguém esvazia a lista. Cheia, ela quer dizer "todos".
    if (novos_.size() < kMaximoDeBuffers) novos_.push_back(b);
    ha_novos_.store(true, std::memory_order_release);
}

void Sombras::esquecer_os_novos() {
    if (esquecer_.exchange(false, std::memory_order_acquire)) {
        shaders_.clear();
        formatos_.clear();
    }
    if (!ha_novos_.exchange(false, std::memory_order_acquire)) return;
    const std::lock_guard<std::mutex> guarda(trava_);
    if (novos_.size() >= kMaximoDeBuffers || buffers_.size() >= kMaximoDeBuffers) buffers_.clear();
    for (const void* b : novos_) buffers_.erase(b);
    novos_.clear();
    dono_ = nullptr;
}

void Sombras::fim_do_quadro() {
    if (!ligado_) return;
    no_mapa_ = false;
    ++quadro_;
    havia_mapa_ = viu_mapa_;
    viu_mapa_ = false;
    pulados_antes_ = pulados_;
    const bool lendo = leituras_ >= kLeiturasPorQuadro;  // ainda faltam malhas: o número vai subir
    pulados_ = leituras_ = 0;
    if (pulados_antes_ && !avisou_que_pulou_ && !lendo) {
        registrar(formatar("sombras: pulando %u desenhos que nao pintam nada", pulados_antes_));
        avisou_que_pulou_ = true;
    }
}

// ---------------------------------------------------------------- o que o jogo ajusta

void Sombras::alvo(IDirect3DDevice9* d, IDirect3DSurface9* s) {
    no_mapa_ = false;
    D3DSURFACE_DESC desc = {};
    if (pausado_ || desistiu_ || !s || FAILED(s->GetDesc(&desc)) || desc.Format != D3DFMT_R32F) return;
    if (desc.Width < kMenorLado || desc.Height < kMenorLado || uint64_t{desc.Width} * desc.Height >= area_) return;
    viu_mapa_ = true;
    // Medindo com o F9: nos blocos com tudo desenhado, nem a conta é feita.
    if (alternando_ && quadro_ / kQuadrosDoBloco % 2) return;
    DWORD preenchimento = 0;
    janela_.por_centro = desc.MultiSampleType == D3DMULTISAMPLE_NONE && SUCCEEDED(d->GetRenderState(D3DRS_FILLMODE, &preenchimento)) &&
                         preenchimento == D3DFILL_SOLID;
    D3DVIEWPORT9 v = {};
    if (FAILED(d->GetViewport(&v))) return;
    janela(v);
    shader_ = formato_ = nullptr;  // fora do mapa ninguém os vigiou
    // Tudo que já estava ajustado. Daqui até o próximo alvo, o que o jogo muda passa por nós.
    if (FAILED(d->GetVertexShaderConstantF(kMundo, mundo_, 4)) || FAILED(d->GetVertexShaderConstantF(kVista, vista_, 4))) return;
    if (FAILED(d->GetStreamSourceFreq(0, &frequencia_))) return;
    IDirect3DVertexBuffer9* b = nullptr;
    UINT inicio = 0, passo = 0;
    if (FAILED(d->GetStreamSource(0, &b, &inicio, &passo))) return;
    vertices(b, inicio, passo);
    if (b) b->Release();
    IDirect3DVertexShader9* vs = nullptr;
    if (FAILED(d->GetVertexShader(&vs))) return;
    shader(vs);
    if (vs) vs->Release();
    IDirect3DVertexDeclaration9* f = nullptr;
    if (FAILED(d->GetVertexDeclaration(&f))) return;
    formato(f);
    if (f) f->Release();
    no_mapa_ = true;
}

void Sombras::shader(IDirect3DVertexShader9* s) {
    esquecer_os_novos();
    if (s == shader_ && s) return;
    shader_ = s;
    shader_serve_ = false;
    if (!s) return;
    const auto [onde, novo] = shaders_.try_emplace(s, false);
    UINT bytes = 0;
    if (novo && SUCCEEDED(s->GetFunction(nullptr, &bytes)) && bytes >= 8) {
        codigo_.assign((bytes + 3) / 4, 0);
        if (SUCCEEDED(s->GetFunction(codigo_.data(), &bytes))) onde->second = so_duas_matrizes(codigo_.data(), codigo_.size());
    }
    shader_serve_ = onde->second;
}

void Sombras::formato(IDirect3DVertexDeclaration9* f) {
    esquecer_os_novos();
    if (f == formato_ && f) return;
    formato_ = f;
    posicao_ = -1;
    if (!f) return;
    const auto [onde, novo] = formatos_.try_emplace(f, -1);
    D3DVERTEXELEMENT9 e[65] = {};
    UINT n = 0;
    if (novo && SUCCEEDED(f->GetDeclaration(nullptr, &n)) && n <= std::size(e) && SUCCEEDED(f->GetDeclaration(e, &n))) {
        for (UINT i = 0; i < n && e[i].Stream != 0xFF; ++i) {
            // Três números soltos (D3DDECLTYPE_FLOAT3), no primeiro buffer: é o que a caixa sabe ler.
            if (e[i].Usage == 0 && e[i].UsageIndex == 0) onde->second = e[i].Stream == 0 && e[i].Type == 2 && e[i].Method == 0 ? e[i].Offset : -1;
        }
    }
    posicao_ = onde->second;
}

void Sombras::vertices(IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) {
    if (b != vertices_) dono_ = nullptr;
    vertices_ = b;
    inicio_ = inicio;
    passo_ = passo;
}

void Sombras::janela(const D3DVIEWPORT9& v) {
    janela_.inicio[0] = static_cast<float>(v.X);
    janela_.inicio[1] = static_cast<float>(v.Y);
    janela_.tamanho[0] = static_cast<float>(std::max<DWORD>(v.Width, 1));
    janela_.tamanho[1] = static_cast<float>(std::max<DWORD>(v.Height, 1));
}

void Sombras::constantes(UINT primeira, const float* v, UINT quantas) {
    const auto copiar = [&](UINT onde, float* para) {
        const UINT de = std::max(primeira, onde), ate = std::min(primeira + quantas, onde + 4);
        if (de < ate) std::memcpy(para + (de - onde) * 4, v + (de - primeira) * 4, (ate - de) * 4 * sizeof(float));
    };
    copiar(kMundo, mundo_);
    copiar(kVista, vista_);
}

// ---------------------------------------------------------------- as malhas

Sombras::Buffer& Sombras::buffer(IDirect3DVertexBuffer9* b) {
    const auto [onde, novo] = buffers_.try_emplace(b);
    D3DVERTEXBUFFER_DESC desc = {};
    if (novo && SUCCEEDED(b->GetDesc(&desc))) {
        onde->second.tamanho = desc.Size;
        onde->second.serve = !(desc.Usage & D3DUSAGE_DYNAMIC);  // estes o jogo reescreve o tempo todo
    }
    return onde->second;
}

// Lê a malha do buffer e faz a caixa. Com `so_a_marca`, só diz se os vértices conferidos são os mesmos.
bool Sombras::ler(Malha& m, bool so_a_marca) {
    const UINT bytes = m.passo * (m.quantos - 1) + 12;
    void* p = nullptr;
    if (FAILED(vertices_->Lock(static_cast<UINT>(m.inicio), bytes, &p, D3DLOCK_READONLY)) || !p) return false;
    const auto vertice = [&](UINT i, float* v) { std::memcpy(v, static_cast<const uint8_t*>(p) + size_t{i} * m.passo, 12); };
    uint32_t marca = 2166136261u;
    for (UINT i = 0; i < 16; ++i) {
        uint32_t v[3];
        std::memcpy(v, static_cast<const uint8_t*>(p) + static_cast<size_t>(uint64_t{m.quantos - 1} * i / 15) * m.passo, 12);
        for (const uint32_t x : v) marca = (marca ^ x) * 16777619u;
    }
    bool certo = !so_a_marca || marca == m.marca;
    if (!so_a_marca) {
        m.marca = marca;
        float menor[3], maior[3], v[3];
        vertice(0, menor);
        std::copy(std::begin(menor), std::end(menor), maior);
        float invalido = 0;  // fica diferente de zero se algum número não for um número
        for (UINT i = 0; i < m.quantos; ++i) {
            vertice(i, v);
            for (int k = 0; k < 3; ++k) {
                menor[k] = std::min(menor[k], v[k]);
                maior[k] = std::max(maior[k], v[k]);
                invalido += v[k] * 0;
            }
        }
        for (int k = 0; k < 3; ++k) {
            m.caixa.meio[k] = (menor[k] + maior[k]) / 2;
            m.caixa.metade[k] = (maior[k] - menor[k]) / 2;
        }
        certo = invalido == 0;
    }
    vertices_->Unlock();
    return certo;
}

const Sombras::Malha* Sombras::malha(uint64_t inicio, UINT quantos) {
    if (!dono_) dono_ = &buffer(vertices_);
    if (!dono_->serve) return nullptr;
    for (Malha& m : dono_->malhas) {
        if (m.inicio != inicio || m.passo != passo_ || m.quantos != quantos) continue;
        if (m.serve && quadro_ - m.conferida_em > kReler && leituras_ < kLeiturasPorQuadro) {
            ++leituras_;
            m.conferida_em = quadro_;
            if (!ler(m, true)) {
                dono_->serve = false;  // o jogo escreve nele: a caixa pode estar velha
                if (!avisou_da_malha_) registrar("sombras: o jogo reescreveu uma malha; os desenhos dela nao serao mais pulados");
                avisou_da_malha_ = true;
                return nullptr;
            }
        }
        return m.serve ? &m : nullptr;
    }
    if (leituras_ >= kLeiturasPorQuadro || dono_->malhas.size() >= kMalhasPorBuffer) return nullptr;
    if (inicio + uint64_t{passo_} * (quantos - 1) + 12 > dono_->tamanho) return nullptr;
    ++leituras_;
    Malha m = {inicio, passo_, quantos, {}, false, 0, quadro_};
    m.serve = ler(m, false);
    dono_->malhas.push_back(m);
    return m.serve ? &dono_->malhas.back() : nullptr;
}

// Um bloco de estado muda os ajustes sem passar pelo device. O GTA IV não faz isso no meio das sombras,
// mas outro mod poderia: de vez em quando, a placa confirma o que achamos que está ajustado.
bool Sombras::bate_com_a_placa(IDirect3DDevice9* d) {
    float mundo[kFloatsPorMatriz], vista[kFloatsPorMatriz];
    IDirect3DVertexBuffer9* b = nullptr;
    IDirect3DVertexShader9* s = nullptr;
    UINT inicio = 0, passo = 0;
    const bool leu = SUCCEEDED(d->GetVertexShaderConstantF(kMundo, mundo, 4)) && SUCCEEDED(d->GetVertexShaderConstantF(kVista, vista, 4)) &&
                     SUCCEEDED(d->GetStreamSource(0, &b, &inicio, &passo)) && SUCCEEDED(d->GetVertexShader(&s));
    const bool bate = leu && b == vertices_ && s == shader_ && inicio == inicio_ && passo == passo_ &&
                      !std::memcmp(mundo, mundo_, sizeof mundo) && !std::memcmp(vista, vista_, sizeof vista);
    if (b) b->Release();
    if (s) s->Release();
    return bate;
}

bool Sombras::desenho(IDirect3DDevice9* d, D3DPRIMITIVETYPE tipo, INT base, UINT menor, UINT quantos) {
    if (!shader_serve_ || posicao_ < 0 || !vertices_ || frequencia_ != 1 || !quantos || !passo_ || tipo < D3DPT_TRIANGLELIST) return false;
    if (ha_novos_.load(std::memory_order_acquire)) esquecer_os_novos();
    const int64_t primeiro = int64_t{base} + menor;
    if (primeiro < 0) return false;
    const Malha* m = malha(inicio_ + static_cast<uint64_t>(primeiro) * passo_ + static_cast<uint64_t>(posicao_), quantos);
    if (!m || !nao_pinta(m->caixa, mundo_, vista_, janela_)) return false;
    if (total_ % kConferirACada == 0 && !bate_com_a_placa(d)) {
        registrar("sombras: os ajustes da placa nao sao os que o jogo pediu; parando de pular");
        desistiu_ = true;
        no_mapa_ = false;
        return false;
    }
    ++total_;
    ++pulados_;
    return true;
}

// ---------------------------------------------------------------- as funções da tabela

namespace {

template <int Posicao, class... Argumentos>
HRESULT seguir(Capa* eu, Argumentos... a) {
    using Funcao = HRESULT(STDMETHODCALLTYPE*)(Capa*, Argumentos...);
    return reinterpret_cast<Funcao>(g_embaixo_das_sombras.load(std::memory_order_acquire)[Posicao])(eu, a...);
}

bool nesta_thread() { return GetCurrentThreadId() == g_thread_do_quadro.load(std::memory_order_relaxed); }

#define POSICAO(nome) posicao_de(#nome)

HRESULT STDMETHODCALLTYPE s_SetRenderTarget(Capa* eu, DWORD i, IDirect3DSurface9* s) {
    const HRESULT hr = seguir<POSICAO(SetRenderTarget), DWORD, IDirect3DSurface9*>(eu, i, s);
    if (i == 0 && SUCCEEDED(hr) && nesta_thread()) sombras().alvo(dentro<IDirect3DDevice9>(eu), s);
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetVertexShader(Capa* eu, IDirect3DVertexShader9* s) {
    const HRESULT hr = seguir<POSICAO(SetVertexShader), IDirect3DVertexShader9*>(eu, s);
    if (nesta_thread() && sombras().no_mapa()) SUCCEEDED(hr) ? sombras().shader(s) : sombras().perder_de_vista();
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetVertexDeclaration(Capa* eu, IDirect3DVertexDeclaration9* f) {
    const HRESULT hr = seguir<POSICAO(SetVertexDeclaration), IDirect3DVertexDeclaration9*>(eu, f);
    if (nesta_thread() && sombras().no_mapa()) SUCCEEDED(hr) ? sombras().formato(f) : sombras().perder_de_vista();
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetFVF(Capa* eu, DWORD fvf) {
    if (nesta_thread()) sombras().perder_de_vista();
    return seguir<POSICAO(SetFVF), DWORD>(eu, fvf);
}
HRESULT STDMETHODCALLTYPE s_SetStreamSource(Capa* eu, UINT i, IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) {
    const HRESULT hr = seguir<POSICAO(SetStreamSource), UINT, IDirect3DVertexBuffer9*, UINT, UINT>(eu, i, b, inicio, passo);
    if (i == 0 && nesta_thread() && sombras().no_mapa()) SUCCEEDED(hr) ? sombras().vertices(b, inicio, passo) : sombras().perder_de_vista();
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetStreamSourceFreq(Capa* eu, UINT i, UINT f) {
    const HRESULT hr = seguir<POSICAO(SetStreamSourceFreq), UINT, UINT>(eu, i, f);
    if (i == 0 && SUCCEEDED(hr) && nesta_thread()) sombras().frequencia(f);
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetVertexShaderConstantF(Capa* eu, UINT de, const float* v, UINT n) {
    const HRESULT hr = seguir<POSICAO(SetVertexShaderConstantF), UINT, const float*, UINT>(eu, de, v, n);
    if (nesta_thread() && sombras().no_mapa() && SUCCEEDED(hr)) sombras().constantes(de, v, n);
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetViewport(Capa* eu, const D3DVIEWPORT9* v) {
    const HRESULT hr = seguir<POSICAO(SetViewport), const D3DVIEWPORT9*>(eu, v);
    if (nesta_thread() && sombras().no_mapa()) SUCCEEDED(hr) && v ? sombras().janela(*v) : sombras().perder_de_vista();
    return hr;
}
HRESULT STDMETHODCALLTYPE s_SetRenderState(Capa* eu, D3DRENDERSTATETYPE qual, DWORD valor) {
    if (qual == D3DRS_FILLMODE && nesta_thread()) sombras().perder_de_vista();
    return seguir<POSICAO(SetRenderState), D3DRENDERSTATETYPE, DWORD>(eu, qual, valor);
}
HRESULT STDMETHODCALLTYPE s_BeginStateBlock(Capa* eu) {  // o que vier depois é anotado num bloco, e não ajustado
    if (nesta_thread()) sombras().perder_de_vista();
    return seguir<POSICAO(BeginStateBlock)>(eu);
}
HRESULT STDMETHODCALLTYPE s_DrawIndexedPrimitive(Capa* eu, D3DPRIMITIVETYPE tipo, INT base, UINT menor, UINT vertices, UINT de, UINT n) {
    if (nesta_thread() && sombras().no_mapa() && sombras().desenho(dentro<IDirect3DDevice9>(eu), tipo, base, menor, vertices)) return D3D_OK;
    return seguir<POSICAO(DrawIndexedPrimitive), D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT>(eu, tipo, base, menor, vertices, de, n);
}
// Estes dois soltam o buffer de vértices que estava ligado.
HRESULT STDMETHODCALLTYPE s_DrawPrimitiveUP(Capa* eu, D3DPRIMITIVETYPE tipo, UINT n, const void* dados, UINT passo) {
    if (nesta_thread()) sombras().vertices(nullptr, 0, 0);
    return seguir<POSICAO(DrawPrimitiveUP), D3DPRIMITIVETYPE, UINT, const void*, UINT>(eu, tipo, n, dados, passo);
}
HRESULT STDMETHODCALLTYPE s_DrawIndexedPrimitiveUP(Capa* eu, D3DPRIMITIVETYPE tipo, UINT menor, UINT vertices, UINT n, const void* indices,
                                                   D3DFORMAT formato, const void* dados, UINT passo) {
    if (nesta_thread()) sombras().vertices(nullptr, 0, 0);
    return seguir<POSICAO(DrawIndexedPrimitiveUP), D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT>(
        eu, tipo, menor, vertices, n, indices, formato, dados, passo);
}
HRESULT STDMETHODCALLTYPE s_CreateVertexBuffer(Capa* eu, UINT tamanho, DWORD uso, DWORD fvf, D3DPOOL onde, IDirect3DVertexBuffer9** b, HANDLE* h) {
    const HRESULT hr = seguir<POSICAO(CreateVertexBuffer), UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*>(
        eu, tamanho, uso, fvf, onde, b, h);
    if (SUCCEEDED(hr) && b) sombras().buffer_criado(*b);
    return hr;
}
HRESULT STDMETHODCALLTYPE s_CreateVertexShader(Capa* eu, const DWORD* codigo, IDirect3DVertexShader9** s) {
    const HRESULT hr = seguir<POSICAO(CreateVertexShader), const DWORD*, IDirect3DVertexShader9**>(eu, codigo, s);
    sombras().shader_ou_formato_criado();
    return hr;
}
HRESULT STDMETHODCALLTYPE s_CreateVertexDeclaration(Capa* eu, const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** f) {
    const HRESULT hr = seguir<POSICAO(CreateVertexDeclaration), const D3DVERTEXELEMENT9*, IDirect3DVertexDeclaration9**>(eu, e, f);
    sombras().shader_ou_formato_criado();
    return hr;
}

}  // namespace

const std::vector<Nossa>& funcoes_das_sombras() {
#define NOSSA(nome) {POSICAO(nome), reinterpret_cast<void*>(&s_##nome)}
    static const std::vector<Nossa> lista = {
        NOSSA(SetRenderTarget), NOSSA(SetVertexShader), NOSSA(SetVertexDeclaration), NOSSA(SetFVF), NOSSA(SetStreamSource),
        NOSSA(SetStreamSourceFreq), NOSSA(SetVertexShaderConstantF), NOSSA(SetViewport), NOSSA(SetRenderState),
        NOSSA(BeginStateBlock), NOSSA(DrawIndexedPrimitive),
        NOSSA(DrawPrimitiveUP), NOSSA(DrawIndexedPrimitiveUP), NOSSA(CreateVertexBuffer), NOSSA(CreateVertexShader),
        NOSSA(CreateVertexDeclaration),
    };
#undef NOSSA
    return lista;
}

}  // namespace arc
