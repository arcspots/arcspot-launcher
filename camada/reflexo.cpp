#include "reflexo.h"

#include <iterator>

#include "arquivos.h"
#include "comparacao.h"
#include "funcoes_d3d9.h"
#include "raio_x.h"

namespace arc {

std::atomic<bool> g_reflexo_com_raio_x{false};

namespace {

// O mesmo número do d3d9.h, escrito aqui para não depender da biblioteca dxguid.
constexpr GUID kTexturaBase = {0x580ca87e, 0x1d3c, 0x4d54, {0x99, 0x1d, 0xb7, 0xd3, 0xe3, 0xc2, 0x98, 0xce}};
constexpr DWORD kPrimeiroDosVertices = 257;  // D3DVERTEXTEXTURESAMPLER0
constexpr uint32_t kLugaresDosPontos = 0xFFFF;
constexpr uint32_t kQuadrosSemMapa = 120;    // depois disso o jogo não o usa mais
constexpr uint32_t kRespostaPerdida = 10;    // quadros

const void* textura_de(IDirect3DSurface9* s) {
    IUnknown* dona = nullptr;
    if (!s || FAILED(s->GetContainer(kTexturaBase, reinterpret_cast<void**>(&dona))) || !dona) return nullptr;
    dona->Release();
    return dona;
}

uint32_t bit_do_lugar(DWORD lugar) {
    if (lugar < 16) return 1u << lugar;
    return lugar >= kPrimeiroDosVertices && lugar < kPrimeiroDosVertices + 4 ? 1u << (16 + lugar - kPrimeiroDosVertices) : 0;
}

}  // namespace

uint32_t lugares_lidos(const uint32_t* codigo, size_t palavras) {
    // Antes do modelo 2 o shader não declara o que lê.
    if (palavras < 2 || codigo[0] >> 16 != 0xFFFF || (codigo[0] >> 8 & 0xFF) < 2) return kLugaresDosPontos;
    uint32_t lugares = 0;
    for (size_t i = 1; i < palavras;) {
        const uint32_t p = codigo[i], instrucao = p & 0xFFFF;
        if (instrucao == 0xFFFF) return lugares;                              // o fim
        const size_t tamanho = instrucao == 0xFFFE ? p >> 16 & 0x7FFF : p >> 24 & 0xF;  // comentário, ou instrução
        if (instrucao == 31 && tamanho >= 2 && i + 2 < palavras) {            // dcl: o tipo e o registrador
            const uint32_t r = codigo[i + 2], tipo = (r >> 28 & 7) | (r >> 8 & 0x18);
            if (tipo == 10) lugares |= bit_do_lugar(r & 0x7FF);               // um amostrador
        }
        i += 1 + tamanho;
    }
    return kLugaresDosPontos;  // acabou sem o fim: não dá para confiar
}

Reflexo& reflexo() {
    static Reflexo r;
    return r;
}

void Reflexo::ligar(bool ligado) {
    soltar();
    ligado_ = ligado;
}

Reflexo::Estado Reflexo::estado() const {
    if (!ligado_) return Estado::desligado;
    if (!mapa_) return Estado::procurando;
    return pulados_antes_ ? Estado::pulando : Estado::desenhando;
}

void Reflexo::soltar() {
    for (Consulta& c : consultas_) {
        if (c.q) c.q->Release();
        c = Consulta();
    }
    aberta_ = nullptr;
    mapa_ = profundidade_ = etapa_ = candidato_ = nullptr;
    lidos_.clear();
    shader_ = nullptr;
    lugares_ = outros_alvos_ = desenhos_da_etapa_ = pulados_ = pulados_antes_ = 0;
    pular_ = lendo_ = podia_ = podia_antes_ = avisou_que_pulou_ = false;
    conferir_ = true;
    apareceu();
}

// ---------------------------------------------------------------- achar o mapa

void Reflexo::alvo(DWORD i, IDirect3DSurface9* s) {
    if (i) {
        const uint32_t bit = 1u << (i & 31);
        outros_alvos_ = s ? outros_alvos_ | bit : outros_alvos_ & ~bit;
        return;
    }
    fechar_consulta();
    fechar_etapa();
    D3DSURFACE_DESC desc = {};
    if (!s || FAILED(s->GetDesc(&desc)) || desc.Format != D3DFMT_A16B16G16R16F) return;
    if (desc.Width < kMenorLado || desc.Height < kMenorLado || uint64_t{desc.Width} * desc.Height * 2 > area_) return;
    etapa_ = textura_de(s);
    etapa_desc_ = desc;
    if (!etapa_ || etapa_ != mapa_) return;
    mapa_em_ = quadro_;
    podia_ = quadro_ - visto_em_ > kSemVer;
    pular_ = podia_ && !(alternando_ && quadro_ / kQuadrosDoBloco % 2);
}

// O jogo desenha o mapa em todo quadro. Uma imagem feita uma vez e guardada nunca pode ser pulada.
bool Reflexo::provado() {
    if (etapa_ != candidato_ || quadro_ - candidato_em_ > 1) provas_ = 0;
    if (!provas_ || candidato_em_ != quadro_) ++provas_;
    candidato_ = etapa_;
    candidato_em_ = quadro_;
    return provas_ >= kQuadrosDeProva;
}

void Reflexo::fechar_etapa() {
    // Um mapa novo só toma o lugar de um que o jogo largou.
    if (etapa_ && etapa_ != mapa_ && desenhos_da_etapa_ >= kDesenhosDoMapa && (!mapa_ || quadro_ - mapa_em_ > 2) &&
        provado()) {
        mapa_ = etapa_;
        profundidade_ = nullptr;
        mapa_em_ = quadro_;
        apareceu();
        registrar(formatar("reflexo: o mapa e o de %ux%u, com %u desenhos", etapa_desc_.Width, etapa_desc_.Height, desenhos_da_etapa_));
    }
    etapa_ = nullptr;
    desenhos_da_etapa_ = 0;
    pular_ = false;
}

// ---------------------------------------------------------------- quem lê o mapa

void Reflexo::textura(DWORD lugar, IDirect3DBaseTexture9* t) {
    const uint32_t bit = bit_do_lugar(lugar);
    const uint32_t novos = e_do_mapa(t) ? lugares_ | bit : lugares_ & ~bit;
    if (novos != lugares_) conferir_ = true;
    lugares_ = novos;
}

void Reflexo::shader(IDirect3DPixelShader9* s) {
    if (s != shader_) conferir_ = true;
    shader_ = s;
}

void Reflexo::lido_por_copia(IDirect3DSurface9* s) {
    if (mapa_ && e_do_mapa(textura_de(s))) apareceu();
}

uint32_t Reflexo::lugares_do_shader(IDirect3DDevice9* d) {
    // Pergunta ao device: o que vimos passar pode ter sido trocado por um bloco de estado, e já não existir.
    IDirect3DPixelShader9* s = nullptr;
    if (FAILED(d->GetPixelShader(&s)) || !s) return kLugaresDosPontos;
    // O endereço de um shader solto pode voltar em outro: a cada shader criado, a lista recomeça.
    if (esquecer_.exchange(false, std::memory_order_relaxed)) lidos_.clear();
    const auto [onde, novo] = lidos_.try_emplace(s, kLugaresDosPontos);
    UINT bytes = 0;
    if (novo && SUCCEEDED(s->GetFunction(nullptr, &bytes)) && bytes >= 8) {
        codigo_.assign((bytes + 3) / 4, 0);
        if (SUCCEEDED(s->GetFunction(codigo_.data(), &bytes))) onde->second = lugares_lidos(codigo_.data(), codigo_.size());
    }
    s->Release();
    return onde->second;
}

bool Reflexo::desenho(IDirect3DDevice9* d, bool da_para_pular) {
    if (etapa_) {
        if (++desenhos_da_etapa_ == 1 && etapa_ == mapa_) {
            // A profundidade do mapa também pode ser uma textura que alguém lê depois.
            IDirect3DSurface9* z = nullptr;
            profundidade_ = SUCCEEDED(d->GetDepthStencilSurface(&z)) ? textura_de(z) : nullptr;
            if (z) z->Release();
        }
        // Com outro alvo ligado, o desenho escreve em mais de um lugar. No GTA IV são dois, no começo do mapa.
        if (!pular_ || !da_para_pular || outros_alvos_) return false;
        ++pulados_;
        return true;
    }
    if (conferir_) {
        conferir_ = false;
        // Uma textura lida pelos vértices não tem como ser conferida pelo shader de pontos.
        lendo_ = lugares_ && ((lugares_ & ~kLugaresDosPontos) || (lugares_ & lugares_do_shader(d)));
    }
    if (lendo_ && !aberta_) abrir_consulta(d);
    if (!lendo_ && aberta_) fechar_consulta();
    return false;
}

// ---------------------------------------------------------------- a resposta da placa

void Reflexo::abrir_consulta(IDirect3DDevice9* d) {
    for (Consulta& c : consultas_) {
        if (c.esperando) continue;
        if ((!c.q && FAILED(d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &c.q))) || !c.q || FAILED(c.q->Issue(D3DISSUE_BEGIN))) break;
        c.quadro = quadro_;
        aberta_ = &c;
        return;
    }
    apareceu();  // sem como perguntar, vale como visto
}

void Reflexo::fechar_consulta() {
    if (!aberta_) return;
    if (FAILED(aberta_->q->Issue(D3DISSUE_END))) {
        apareceu();
        aberta_->q->Release();
        *aberta_ = Consulta();
    } else {
        aberta_->esperando = true;
    }
    aberta_ = nullptr;
}

void Reflexo::ver_respostas() {
    for (Consulta& c : consultas_) {
        if (!c.esperando) continue;
        DWORD pontos = 0;
        const HRESULT hr = c.q->GetData(&pontos, sizeof pontos, 0);
        if (hr == S_FALSE) {
            if (quadro_ - c.quadro > kRespostaPerdida) apareceu();
            continue;
        }
        c.esperando = false;
        if (SUCCEEDED(hr) && pontos == 0) continue;
        apareceu();
        if (FAILED(hr)) {
            c.q->Release();
            c = Consulta();
        }
    }
}

void Reflexo::fim_do_quadro() {
    if (!ligado_) return;
    fechar_consulta();
    fechar_etapa();
    ++quadro_;
    if (pausado_) apareceu();  // este quadro ninguém viu
    ver_respostas();
    if (mapa_ && quadro_ - mapa_em_ > kQuadrosSemMapa) {
        mapa_ = profundidade_ = nullptr;
    }
    pulados_antes_ = pulados_;
    pulados_ = 0;
    podia_antes_ = podia_;
    podia_ = false;
    if (pulados_antes_ && !avisou_que_pulou_) {
        registrar(formatar("reflexo: sem agua na tela, pulando %u desenhos por quadro", pulados_antes_));
        avisou_que_pulou_ = true;
    }
}

// Lê tudo de novo: um bloco de estado, ou os nossos desenhos, podem ter mudado algo sem passar por aqui.
void Reflexo::comeco_do_quadro(IDirect3DDevice9* d, UINT largura, UINT altura) {
    if (!ligado_) return;
    area_ = uint64_t{largura} * altura;
    lugares_ = 0;
    for (DWORD i = 0; i < 20 && mapa_; ++i) {
        const DWORD lugar = i < 16 ? i : kPrimeiroDosVertices + i - 16;
        IDirect3DBaseTexture9* t = nullptr;
        if (SUCCEEDED(d->GetTexture(lugar, &t)) && e_do_mapa(t)) lugares_ |= bit_do_lugar(lugar);
        if (t) t->Release();
    }
    outros_alvos_ = 0;
    for (DWORD i = 1; i < 4; ++i) {
        IDirect3DSurface9* s = nullptr;
        if (SUCCEEDED(d->GetRenderTarget(i, &s)) && s) outros_alvos_ |= 1u << i;
        if (s) s->Release();
    }
    shader_ = nullptr;
    conferir_ = true;
}

// ---------------------------------------------------------------- as funções da tabela

namespace {

// Segue para a do raio-x, se ele estiver ligado, ou para a verdadeira. Os tipos vêm do d3d9.h.
template <int Posicao, class... Argumentos>
HRESULT seguir(Capa* eu, Argumentos... a) {
    static void* const cronometrada = [] {
        for (const Nossa& n : funcoes_cronometradas()) {
            if (n.posicao == Posicao) return n.funcao;
        }
        return static_cast<void*>(nullptr);
    }();
    using Funcao = HRESULT(STDMETHODCALLTYPE*)(void*, Argumentos...);
    if (g_reflexo_com_raio_x.load(std::memory_order_relaxed) && cronometrada) return reinterpret_cast<Funcao>(cronometrada)(eu, a...);
    void* const d = eu->verdadeiro;
    return reinterpret_cast<Funcao>((*static_cast<void***>(d))[Posicao])(d, a...);
}

bool nesta_thread() { return GetCurrentThreadId() == g_thread_do_quadro.load(std::memory_order_relaxed); }

#define POSICAO(nome) posicao_de(#nome)

HRESULT STDMETHODCALLTYPE r_SetRenderTarget(Capa* eu, DWORD i, IDirect3DSurface9* s) {
    const HRESULT hr = seguir<POSICAO(SetRenderTarget), DWORD, IDirect3DSurface9*>(eu, i, s);
    if (SUCCEEDED(hr) && nesta_thread()) reflexo().alvo(i, s);
    return hr;
}
HRESULT STDMETHODCALLTYPE r_SetTexture(Capa* eu, DWORD i, IDirect3DBaseTexture9* t) {
    if (nesta_thread()) reflexo().textura(i, t);
    return seguir<POSICAO(SetTexture), DWORD, IDirect3DBaseTexture9*>(eu, i, t);
}
HRESULT STDMETHODCALLTYPE r_SetPixelShader(Capa* eu, IDirect3DPixelShader9* s) {
    if (nesta_thread()) reflexo().shader(s);
    return seguir<POSICAO(SetPixelShader), IDirect3DPixelShader9*>(eu, s);
}
HRESULT STDMETHODCALLTYPE r_CreatePixelShader(Capa* eu, const DWORD* codigo, IDirect3DPixelShader9** s) {
    const HRESULT hr = seguir<POSICAO(CreatePixelShader), const DWORD*, IDirect3DPixelShader9**>(eu, codigo, s);
    reflexo().shader_criado();
    return hr;
}
HRESULT STDMETHODCALLTYPE r_StretchRect(Capa* eu, IDirect3DSurface9* de, const RECT* a, IDirect3DSurface9* para, const RECT* b,
                                        D3DTEXTUREFILTERTYPE filtro) {
    if (nesta_thread()) reflexo().lido_por_copia(de);
    return seguir<POSICAO(StretchRect), IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE>(
        eu, de, a, para, b, filtro);
}
HRESULT STDMETHODCALLTYPE r_GetRenderTargetData(Capa* eu, IDirect3DSurface9* de, IDirect3DSurface9* para) {
    if (nesta_thread()) reflexo().lido_por_copia(de);
    return seguir<POSICAO(GetRenderTargetData), IDirect3DSurface9*, IDirect3DSurface9*>(eu, de, para);
}
HRESULT STDMETHODCALLTYPE r_DrawPrimitive(Capa* eu, D3DPRIMITIVETYPE tipo, UINT de, UINT n) {
    if (nesta_thread() && reflexo().desenho(dentro<IDirect3DDevice9>(eu), true)) return D3D_OK;
    return seguir<POSICAO(DrawPrimitive), D3DPRIMITIVETYPE, UINT, UINT>(eu, tipo, de, n);
}
HRESULT STDMETHODCALLTYPE r_DrawIndexedPrimitive(Capa* eu, D3DPRIMITIVETYPE tipo, INT base, UINT menor, UINT vertices, UINT de, UINT n) {
    if (nesta_thread() && reflexo().desenho(dentro<IDirect3DDevice9>(eu), true)) return D3D_OK;
    return seguir<POSICAO(DrawIndexedPrimitive), D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT>(eu, tipo, base, menor, vertices, de, n);
}
// Estes dois também soltam o buffer de vértices que estava ligado, então nunca são pulados.
HRESULT STDMETHODCALLTYPE r_DrawPrimitiveUP(Capa* eu, D3DPRIMITIVETYPE tipo, UINT n, const void* dados, UINT passo) {
    if (nesta_thread()) reflexo().desenho(dentro<IDirect3DDevice9>(eu), false);
    return seguir<POSICAO(DrawPrimitiveUP), D3DPRIMITIVETYPE, UINT, const void*, UINT>(eu, tipo, n, dados, passo);
}
HRESULT STDMETHODCALLTYPE r_DrawIndexedPrimitiveUP(Capa* eu, D3DPRIMITIVETYPE tipo, UINT menor, UINT vertices, UINT n, const void* indices,
                                                   D3DFORMAT formato, const void* dados, UINT passo) {
    if (nesta_thread()) reflexo().desenho(dentro<IDirect3DDevice9>(eu), false);
    return seguir<POSICAO(DrawIndexedPrimitiveUP), D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT>(
        eu, tipo, menor, vertices, n, indices, formato, dados, passo);
}

}  // namespace

const std::vector<Nossa>& funcoes_do_reflexo() {
#define NOSSA(nome) {POSICAO(nome), reinterpret_cast<void*>(&r_##nome)}
    static const std::vector<Nossa> lista = {
        NOSSA(SetRenderTarget), NOSSA(SetTexture), NOSSA(SetPixelShader), NOSSA(CreatePixelShader), NOSSA(StretchRect),
        NOSSA(GetRenderTargetData), NOSSA(DrawPrimitive), NOSSA(DrawIndexedPrimitive), NOSSA(DrawPrimitiveUP),
        NOSSA(DrawIndexedPrimitiveUP),
    };
#undef NOSSA
    return lista;
}

}  // namespace arc
