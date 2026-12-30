#include "dispositivo.h"

namespace arc {

namespace {

template <class T>
void trocar(T*& onde, T* novo) {
    if (novo) novo->ligar();
    if (onde) onde->desligar();
    onde = novo;
}
void trocar_textura(IDirect3DBaseTexture9*& onde, IDirect3DBaseTexture9* nova) {
    ligar_textura(nova, true);
    ligar_textura(onde, false);
    onde = nova;
}
template <class I, class T>
HRESULT devolver(T* t, I** saida, HRESULT sem = D3D_OK) {
    if (!saida) return D3DERR_INVALIDCALL;
    *saida = t;
    if (!t) return sem;
    t->AddRef();
    return D3D_OK;
}
Superf* minha(IDirect3DSurface9* s) { return static_cast<Superf*>(s); }
Matriz matriz(const D3DMATRIX& m) {
    Matriz r;
    std::memcpy(r.data(), &m, 64);
    return r;
}
D3DMATRIX matriz(const Matriz& m) {
    D3DMATRIX r;
    std::memcpy(&r, m.data(), 64);
    return r;
}

}  // namespace

// ---------------------------------------------------------------- a troca de telas

class Troca final : public IDirect3DSwapChain9 {
public:
    explicit Troca(Dispositivo* d) : d_(d) {}
    ARC_IUNKNOWN(&IID_IDirect3DSwapChain9)
    ULONG STDMETHODCALLTYPE AddRef() override { return d_->AddRef(); }  // vive enquanto o device viver
    ULONG STDMETHODCALLTYPE Release() override { return d_->Release(); }
    HRESULT STDMETHODCALLTYPE Present(const RECT* de, const RECT* para, HWND janela, const RGNDATA* area, DWORD) override { return d_->Present(de, para, janela, area); }
    HRESULT STDMETHODCALLTYPE GetFrontBufferData(IDirect3DSurface9* s) override { return d_->GetFrontBufferData(0, s); }
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT qual, D3DBACKBUFFER_TYPE tipo, IDirect3DSurface9** saida) override { return d_->GetBackBuffer(0, qual, tipo, saida); }
    HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS* s) override { return d_->GetRasterStatus(0, s); }
    HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE* m) override { return d_->GetDisplayMode(0, m); }
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(d_, saida); }
    HRESULT STDMETHODCALLTYPE GetPresentParameters(D3DPRESENT_PARAMETERS* pp) override { return pp ? *pp = d_->pp_, D3D_OK : D3DERR_INVALIDCALL; }

private:
    Dispositivo* const d_;
};

// ---------------------------------------------------------------- começo e fim

Dispositivo::Dispositivo(IDirect3D9* pai, std::unique_ptr<Vivo> vivo, HWND foco, DWORD jeito, const D3DPRESENT_PARAMETERS& pp)
    : pai_(pai), vivo_(std::move(vivo)), foco_(foco), jeito_(jeito) {
    for (int i = 0; i < 256; ++i) gama_.red[i] = gama_.green[i] = gama_.blue[i] = static_cast<WORD>(i * 257);
    D3DPRESENT_PARAMETERS p = pp;
    abrir_tela(p);
    troca_ = new Troca(this);
    pai_->AddRef();
    char em[16] = "";  // para testar o caminho de reserva
    if (GetEnvironmentVariableA("ARCSPOT_PARAR_EM", em, sizeof em)) parar_em_ = static_cast<uint32_t>(std::strtoul(em, nullptr, 10));
}
Dispositivo::~Dispositivo() {
    ++n_;  // quem sair daqui em diante não pode apagar o device de novo
    soltar_objetos();
    if (gravando_) delete gravando_;
    vivo_->esperar_tudo();
    contar_o_ritmo(true);
    contar_problemas();
    delete static_cast<Troca*>(troca_);
    // O corpo da tela e o do fundo saem com o motor ainda aberto.
    delete tela_;
    delete fundo_da_tela_;
    vivo_.reset();
    pai_->Release();
}
ULONG Dispositivo::Release() {
    const ULONG n = --n_;
    if (n == 0) delete this;
    return n;
}

// A tela e o fundo dela, no tamanho pedido, e todos os ajustes como o Direct3D 9 começa.
void Dispositivo::abrir_tela(D3DPRESENT_PARAMETERS& pp) {
    if (!pp.hDeviceWindow) pp.hDeviceWindow = foco_;
    RECT dentro = {};
    GetClientRect(pp.hDeviceWindow, &dentro);
    if (!pp.BackBufferWidth) pp.BackBufferWidth = static_cast<UINT>(std::max<LONG>(dentro.right, 1));
    if (!pp.BackBufferHeight) pp.BackBufferHeight = static_cast<UINT>(std::max<LONG>(dentro.bottom, 1));
    if (pp.BackBufferFormat == D3DFMT_UNKNOWN) pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferCount = std::max(1u, pp.BackBufferCount);
    if (pp.MultiSampleType > D3DMULTISAMPLE_NONMASKABLE) falta("antisserrilhado (MSAA) na tela");
    pp.MultiSampleType = D3DMULTISAMPLE_NONE;
    pp.MultiSampleQuality = 0;
    pp_ = pp;
    aplicar_janela();
    const auto superficie = [&](uint32_t classe, D3DFORMAT f, DWORD uso) {
        const Recurso r = {0, classe, pp.BackBufferWidth, pp.BackBufferHeight, 1, 1, uso, static_cast<uint32_t>(f), D3DPOOL_DEFAULT, 0, 0};
        const auto s = new Superf(this, r, false);
        s->corpo.pode_travar = classe == kTela && (pp.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER);
        s->ligar();    // fica preso aqui
        s->Release();  // e o jogo ainda não tem nenhuma referência
        return s;
    };
    tela_ = superficie(kTela, pp.BackBufferFormat, D3DUSAGE_RENDERTARGET);
    if (pp.EnableAutoDepthStencil) fundo_da_tela_ = superficie(kProfundidade, pp.AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL);
    ajustes_de_fabrica();
    por_alvo(0, tela_);
    por_fundo(fundo_da_tela_);
}

void Dispositivo::aplicar_janela() {
    if (pp_.Windowed) return;
    // Tela cheia sem tomar o monitor para nós: uma janela sem borda, do tamanho dele.
    MONITORINFO m = {};
    m.cbSize = sizeof m;
    if (!GetMonitorInfoW(MonitorFromWindow(pp_.hDeviceWindow, MONITOR_DEFAULTTOPRIMARY), &m)) return;
    SetWindowLongW(pp_.hDeviceWindow, GWL_STYLE, static_cast<LONG>((static_cast<DWORD>(GetWindowLongW(pp_.hDeviceWindow, GWL_STYLE)) & ~static_cast<DWORD>(WS_OVERLAPPEDWINDOW)) | WS_POPUP | WS_VISIBLE));
    SetWindowPos(pp_.hDeviceWindow, HWND_TOP, m.rcMonitor.left, m.rcMonitor.top, m.rcMonitor.right - m.rcMonitor.left, m.rcMonitor.bottom - m.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOACTIVATE);
}

void Dispositivo::ajustes_de_fabrica() {
    Vivo::Estado& e = vivo_->estado;
    Gravador::de_fabrica(e);
    // Os que o motor não usa, mas o jogo pode ler de volta.
    const float um = 1, sessenta_e_quatro = 64;
    DWORD real1 = 0, real64 = 0;
    std::memcpy(&real1, &um, 4);
    std::memcpy(&real64, &sessenta_e_quatro, 4);
    const std::pair<D3DRENDERSTATETYPE, DWORD> outros[] = {
        {D3DRS_ZENABLE, pp_.EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE}, {D3DRS_SHADEMODE, D3DSHADE_GOURAUD}, {D3DRS_LASTPIXEL, TRUE}, {D3DRS_FOGEND, real1},
        {D3DRS_FOGDENSITY, real1}, {D3DRS_TEXTUREFACTOR, ~0u}, {D3DRS_CLIPPING, TRUE}, {D3DRS_COLORVERTEX, TRUE}, {D3DRS_LOCALVIEWER, TRUE},
        {D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1}, {D3DRS_SPECULARMATERIALSOURCE, D3DMCS_COLOR2}, {D3DRS_POINTSIZE, real1}, {D3DRS_POINTSIZE_MIN, real1},
        {D3DRS_POINTSCALE_A, real1}, {D3DRS_MULTISAMPLEANTIALIAS, TRUE}, {D3DRS_MULTISAMPLEMASK, ~0u}, {D3DRS_PATCHEDGESTYLE, D3DPATCHEDGE_DISCRETE},
        {D3DRS_DEBUGMONITORTOKEN, D3DDMT_ENABLE}, {D3DRS_POINTSIZE_MAX, real64}, {D3DRS_POSITIONDEGREE, D3DDEGREE_CUBIC}, {D3DRS_NORMALDEGREE, D3DDEGREE_LINEAR},
        {D3DRS_MINTESSELLATIONLEVEL, real1}, {D3DRS_MAXTESSELLATIONLEVEL, real1}, {D3DRS_ADAPTIVETESS_Z, real1}};
    for (const auto& p : outros) e.rs[p.first] = p.second;
    for (uint32_t i = 0; i < kEstagios; ++i) {
        e.ts[i][D3DTSS_TEXCOORDINDEX] = i;
        e.ts[i][D3DTSS_COLORARG0] = e.ts[i][D3DTSS_ALPHAARG0] = e.ts[i][D3DTSS_RESULTARG] = D3DTA_CURRENT;
    }
    lig_.matrizes.clear();
    lig_.luzes.clear();
    lig_.luzes_acesas.clear();
    std::memset(lig_.inteiros_v, 0, sizeof lig_.inteiros_v);
    std::memset(lig_.inteiros_p, 0, sizeof lig_.inteiros_p);
    std::memset(lig_.sim_v, 0, sizeof lig_.sim_v);
    std::memset(lig_.sim_p, 0, sizeof lig_.sim_p);
    vivo_->estado_novo();
}

void Dispositivo::soltar_objetos() {
    for (auto& t : lig_.texturas) trocar_textura(t, nullptr);
    for (auto& f : lig_.fluxos) trocar<Vertices>(f.b, nullptr), f.inicio = f.passo = 0;
    trocar<Indices>(lig_.indices, nullptr);
    trocar<ShaderV>(lig_.vs, nullptr);
    trocar<ShaderP>(lig_.ps, nullptr);
    trocar<FormatoV>(lig_.formato, nullptr);
    for (Superf*& s : alvos_) trocar<Superf>(s, nullptr);
    trocar<Superf>(fundo_, nullptr);
}

HRESULT Dispositivo::Reset(D3DPRESENT_PARAMETERS* pp) {
    if (!pp) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    return tentar("Reset", [&] {
        if (vivo_->parou) return D3DERR_DRIVERINTERNALERROR;
        soltar_objetos();
        vivo_->contando.clear();
        if (!vivo_->esperar_tudo()) return D3DERR_DRIVERINTERNALERROR;
        if (tela_) std::exchange(tela_, nullptr)->desligar();
        if (fundo_da_tela_) std::exchange(fundo_da_tela_, nullptr)->desligar();
        abrir_tela(*pp);
        anotar("Reset: " + std::to_string(pp->BackBufferWidth) + "x" + std::to_string(pp->BackBufferHeight));
        return D3D_OK;
    });
}

// O que o motor não soube fazer vai para o registro uma vez só, assim que aparece.
void Dispositivo::contar_problemas() {
    std::vector<std::string> novos, recados;
    {
        const std::lock_guard<std::recursive_mutex> um_por_vez(vivo_->tranca);
        novos.assign(vivo_->problemas.begin() + static_cast<std::ptrdiff_t>(problemas_vistos_), vivo_->problemas.end());
        problemas_vistos_ = vivo_->problemas.size();
        recados.swap(vivo_->recados);
    }
    for (const std::string& r : recados) anotar(r);
    for (const std::string& p : novos) anotar("FALTA NO MOTOR: " + p);
}

// De tempos em tempos, e não a cada quadro lento: escrever no arquivo também leva tempo.
void Dispositivo::contar_o_ritmo(bool acabou) {
    std::vector<std::string> linhas = ritmo_.tirar();
    if (linhas.empty() && !acabou) return;
    linhas.push_back(ritmo_.resumo());
    anotar(linhas);
}

HRESULT Dispositivo::Present(const RECT* de, const RECT*, HWND janela, const RGNDATA*) {
    uint64_t ate = 0;
    HRESULT hr;
    {
        const Dentro t(trinco);
        if (de && (de->left || de->top || de->right != static_cast<LONG>(pp_.BackBufferWidth) || de->bottom != static_cast<LONG>(pp_.BackBufferHeight))) falta("Present de um pedaco da tela");
        hr = tentar("Present", [&] {
            ate = vivo_->apresentar(tela_->corpo.id, janela ? janela : pp_.hDeviceWindow, pp_.PresentationInterval != D3DPRESENT_INTERVAL_IMMEDIATE);
            return D3D_OK;
        });
        if (parar_em_ && quadros_ == parar_em_) vivo_->parar("um teste pediu");
        if (++quadros_ % 60 == 1 || vivo_->parou) contar_problemas();
    }
    const double antes = agora_ms();
    if (ate) vivo_->dormir_ate(ate);  // fora da tranca: outra thread pode carregar coisas enquanto isso
    const double agora = agora_ms();
    if (fim_do_quadro_ > 0) ritmo_.quadro(agora - fim_do_quadro_, agora - antes, vivo_->contas());
    fim_do_quadro_ = agora;
    if (quadros_ % 600 == 0) contar_o_ritmo(false);
    if (!vivo_->parou) return hr;
    static bool avisou = false;
    if (!avisou) anotar("O MOTOR PAROU: " + vivo_->motivo);
    avisou = true;
    return D3DERR_DRIVERINTERNALERROR;
}

// ---------------------------------------------------------------- perguntas simples

UINT Dispositivo::GetAvailableTextureMem() {
    const Dentro t(trinco);
    VkPhysicalDeviceMemoryProperties m = {};
    vivo_->v.GetPhysicalDeviceMemoryProperties(vivo_->v.fisica, &m);
    VkDeviceSize maior = 0;
    for (uint32_t i = 0; i < m.memoryHeapCount; ++i) {
        if (m.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) maior = std::max(maior, m.memoryHeaps[i].size);
    }
    const VkDeviceSize usada = vivo_->v.usada;
    return static_cast<UINT>(std::min<VkDeviceSize>(maior > usada ? maior - usada : 0, 0xFFF00000u));
}
HRESULT Dispositivo::GetDirect3D(IDirect3D9** saida) { return devolver(pai_, saida); }
HRESULT Dispositivo::GetDeviceCaps(D3DCAPS9* c) { return capacidades(c); }
HRESULT Dispositivo::GetDisplayMode(UINT troca, D3DDISPLAYMODE* m) { return troca ? D3DERR_INVALIDCALL : pai_->GetAdapterDisplayMode(0, m); }
HRESULT Dispositivo::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* p) {
    if (!p) return D3DERR_INVALIDCALL;
    *p = {0, D3DDEVTYPE_HAL, foco_, jeito_};
    return D3D_OK;
}
HRESULT Dispositivo::GetSwapChain(UINT qual, IDirect3DSwapChain9** saida) { return qual ? D3DERR_INVALIDCALL : devolver(troca_, saida); }
HRESULT Dispositivo::GetBackBuffer(UINT troca, UINT qual, D3DBACKBUFFER_TYPE, IDirect3DSurface9** saida) {
    if (troca || qual >= pp_.BackBufferCount) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    return devolver(tela_, saida);
}
void Dispositivo::SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP* r) {
    if (!r) return;
    const Dentro t(trinco);
    gama_ = *r;
    bool igual = true;
    for (int i = 0; i < 256; ++i) igual = igual && std::abs(r->red[i] - i * 257) < 600 && std::abs(r->green[i] - i * 257) < 600 && std::abs(r->blue[i] - i * 257) < 600;
    if (!igual) falta("SetGammaRamp: o brilho pedido por ali");
}

// ---------------------------------------------------------------- criar

template <class T, class I, class... A>
HRESULT Dispositivo::criar(const char* o_que, I** saida, A&&... a) {
    if (!saida) return D3DERR_INVALIDCALL;
    *saida = nullptr;
    const Dentro t(trinco);
    return tentar(o_que, [&] {
        const ULONG antes = n_;
        try {
            *saida = new T(this, std::forward<A>(a)...);
        } catch (...) {
            if (n_ > antes) --n_;  // a referência que o objeto já tinha pedido
            throw;
        }
        return D3D_OK;
    });
}

HRESULT Dispositivo::CreateTexture(UINT l, UINT a, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DTexture9** saida, HANDLE*) {
    if (!l || !a) return D3DERR_INVALIDCALL;
    const bool so_na_memoria = lugar == D3DPOOL_SYSTEMMEM || lugar == D3DPOOL_SCRATCH;
    if (so_na_memoria ? !medida(f).bytes : !da_para_criar(f, uso, kTextura)) return falta(("CreateTexture em " + nome_do_formato(f)).c_str());
    const Recurso r = {0, kTextura, l, a, 1, niveis_de(niveis, std::max(l, a), uso), uso, static_cast<uint32_t>(f), static_cast<uint32_t>(lugar), 0, 0};
    return criar<Plana>("CreateTexture", saida, r, so_na_memoria);
}
HRESULT Dispositivo::CreateVolumeTexture(UINT l, UINT a, UINT p, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DVolumeTexture9** saida, HANDLE*) {
    if (!l || !a || !p) return D3DERR_INVALIDCALL;
    const bool so_na_memoria = lugar == D3DPOOL_SYSTEMMEM || lugar == D3DPOOL_SCRATCH;
    if (so_na_memoria ? !medida(f).bytes : !da_para_criar(f, uso, kVolume)) return falta(("CreateVolumeTexture em " + nome_do_formato(f)).c_str());
    const Recurso r = {0, kVolume, l, a, p, niveis_de(niveis, std::max(std::max(l, a), p), uso), uso, static_cast<uint32_t>(f), static_cast<uint32_t>(lugar), 0, 0};
    return criar<Volume>("CreateVolumeTexture", saida, r, so_na_memoria);
}
HRESULT Dispositivo::CreateCubeTexture(UINT l, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DCubeTexture9** saida, HANDLE*) {
    if (!l) return D3DERR_INVALIDCALL;
    const bool so_na_memoria = lugar == D3DPOOL_SYSTEMMEM || lugar == D3DPOOL_SCRATCH;
    if (so_na_memoria ? !medida(f).bytes : !da_para_criar(f, uso, kCubo)) return falta(("CreateCubeTexture em " + nome_do_formato(f)).c_str());
    const Recurso r = {0, kCubo, l, l, 1, niveis_de(niveis, l, uso), uso, static_cast<uint32_t>(f), static_cast<uint32_t>(lugar), 0, 0};
    return criar<Cubo>("CreateCubeTexture", saida, r, so_na_memoria);
}
HRESULT Dispositivo::CreateVertexBuffer(UINT n, DWORD uso, DWORD fvf, D3DPOOL lugar, IDirect3DVertexBuffer9** saida, HANDLE*) {
    if (!n) return D3DERR_INVALIDCALL;
    const D3DVERTEXBUFFER_DESC d = {D3DFMT_VERTEXDATA, D3DRTYPE_VERTEXBUFFER, uso, lugar, n, fvf};
    return criar<Vertices>("CreateVertexBuffer", saida, d, false);
}
HRESULT Dispositivo::CreateIndexBuffer(UINT n, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DIndexBuffer9** saida, HANDLE*) {
    if (!n || (f != D3DFMT_INDEX16 && f != D3DFMT_INDEX32)) return D3DERR_INVALIDCALL;
    const D3DINDEXBUFFER_DESC d = {f, D3DRTYPE_INDEXBUFFER, uso, lugar, n};
    return criar<Indices>("CreateIndexBuffer", saida, d, f == D3DFMT_INDEX32);
}
HRESULT Dispositivo::superficie_nova(const char* o_que, uint32_t classe, UINT l, UINT a, D3DFORMAT f, DWORD uso, D3DPOOL lugar, UINT amostras, UINT qualidade, bool trava, IDirect3DSurface9** saida) {
    if (!l || !a) return D3DERR_INVALIDCALL;
    const bool so_na_memoria = lugar == D3DPOOL_SYSTEMMEM || lugar == D3DPOOL_SCRATCH;
    if (so_na_memoria ? !medida(f).bytes : !da_para_criar(f, uso, classe)) return falta((std::string(o_que) + " em " + nome_do_formato(f)).c_str());
    const Recurso r = {0, classe, l, a, 1, 1, uso, static_cast<uint32_t>(f), static_cast<uint32_t>(lugar), amostras, qualidade};
    const HRESULT hr = criar<Superf>(o_que, saida, r, so_na_memoria);
    if (SUCCEEDED(hr)) minha(*saida)->corpo.pode_travar = trava;
    return hr;
}
HRESULT Dispositivo::CreateRenderTarget(UINT l, UINT a, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL trava, IDirect3DSurface9** saida, HANDLE*) {
    return superficie_nova("CreateRenderTarget", kAlvo, l, a, f, D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, m, q, trava, saida);
}
HRESULT Dispositivo::CreateDepthStencilSurface(UINT l, UINT a, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL, IDirect3DSurface9** saida, HANDLE*) {
    return superficie_nova("CreateDepthStencilSurface", kProfundidade, l, a, f, D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, m, q, false, saida);
}
HRESULT Dispositivo::CreateOffscreenPlainSurface(UINT l, UINT a, D3DFORMAT f, D3DPOOL lugar, IDirect3DSurface9** saida, HANDLE*) {
    return superficie_nova("CreateOffscreenPlainSurface", kFolha, l, a, f, 0, lugar, 0, 0, true, saida);
}

// ---------------------------------------------------------------- copiar

HRESULT Dispositivo::UpdateSurface(IDirect3DSurface9* de, const RECT* onde, IDirect3DSurface9* para, const POINT* canto) {
    if (!de || !para) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const Superf &a = *minha(de), &b = *minha(para);
    if (!a.corpo.na_memoria() || b.corpo.na_memoria() || a.corpo.r.formato != b.corpo.r.formato) return D3DERR_INVALIDCALL;
    return tentar("UpdateSurface", [&]() -> HRESULT {
        Caixinha c = a.corpo.inteira(a.nivel());
        if (onde) {
            if (onde->left < 0 || onde->top < 0) return D3DERR_INVALIDCALL;
            c = {static_cast<uint32_t>(onde->left), static_cast<uint32_t>(onde->top), 0, static_cast<uint32_t>(onde->right), static_cast<uint32_t>(onde->bottom), 1};
        }
        if ((canto && (canto->x < 0 || canto->y < 0)) || !a.corpo.cabe(a.nivel(), c)) return D3DERR_INVALIDCALL;
        const uint32_t x = canto ? static_cast<uint32_t>(canto->x) : 0, y = canto ? static_cast<uint32_t>(canto->y) : 0;
        Caixinha la = {x, y, 0, x + c.x1 - c.x0, y + c.y1 - c.y0, 1};
        if (!b.corpo.cabe(b.nivel(), la)) return D3DERR_INVALIDCALL;
        b.corpo.receber(b.parte, a.corpo, a.parte, c, x, y);
        return D3D_OK;
    });
}
HRESULT Dispositivo::UpdateTexture(IDirect3DBaseTexture9* de, IDirect3DBaseTexture9* para) {
    if (!de || !para) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Corpo &a = *corpo_de(de), &b = *corpo_de(para);
    if (!a.na_memoria() || b.na_memoria() || a.r.classe != b.r.classe || a.r.formato != b.r.formato) return D3DERR_INVALIDCALL;
    return tentar("UpdateTexture", [&]() -> HRESULT {
        uint32_t pula = 0;  // a de cá pode ter níveis maiores que a de lá não tem
        while (pula < a.r.niveis && a.largura(pula) > b.r.largura) ++pula;
        if (pula == a.r.niveis || a.largura(pula) != b.largura(0) || a.altura(pula) != b.altura(0)) return D3DERR_INVALIDCALL;
        const uint32_t niveis = b.r.uso & D3DUSAGE_AUTOGENMIPMAP ? 1 : std::min(a.r.niveis - pula, b.r.niveis);
        for (uint32_t f = 0; f < (a.r.classe == kCubo ? 6u : 1u); ++f) {
            for (uint32_t n = 0; n < niveis; ++n) {
                Corpo::Parte& p = a.partes[f * a.r.niveis + n + pula];
                Corpo::Parte& q = b.partes[f * b.r.niveis + n];
                if (!p.mudou && q.cheia) continue;
                b.receber(f * b.r.niveis + n, a, f * a.r.niveis + n + pula, a.inteira(n + pula), 0, 0);
            }
        }
        for (Corpo::Parte& p : a.partes) p.mudou = false;
        return D3D_OK;
    });
}
HRESULT Dispositivo::GetRenderTargetData(IDirect3DSurface9* de, IDirect3DSurface9* para) {
    if (!de || !para) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Superf &a = *minha(de), &b = *minha(para);
    if (a.corpo.na_memoria() || !b.corpo.na_memoria() || a.corpo.r.formato != b.corpo.r.formato || a.corpo.largura(a.nivel()) != b.corpo.largura(b.nivel()) ||
        a.corpo.altura(a.nivel()) != b.corpo.altura(b.nivel())) return D3DERR_INVALIDCALL;
    return tentar("GetRenderTargetData", [&] { return a.corpo.baixar(a.parte, b.corpo.partes[b.parte].copia) ? D3D_OK : D3DERR_INVALIDCALL; });
}
HRESULT Dispositivo::GetFrontBufferData(UINT troca, IDirect3DSurface9* para) {
    if (troca || !para) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Superf& b = *minha(para);
    if (!b.corpo.na_memoria() || medida(b.corpo.r.formato).bytes != 4 || b.corpo.r.largura != tela_->corpo.r.largura || b.corpo.r.altura != tela_->corpo.r.altura) return falta("GetFrontBufferData em outro tamanho");
    return tentar("GetFrontBufferData", [&] { return tela_->corpo.baixar(0, b.corpo.partes[b.parte].copia) ? D3D_OK : D3DERR_INVALIDCALL; });
}
HRESULT Dispositivo::StretchRect(IDirect3DSurface9* de, const RECT* a, IDirect3DSurface9* para, const RECT* b, D3DTEXTUREFILTERTYPE f) {
    if (!de || !para) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Superf &x = *minha(de), &y = *minha(para);
    if (x.corpo.na_memoria() || y.corpo.na_memoria()) return D3DERR_INVALIDCALL;
    uint8_t* p = vivo_->anotar(POSICAO(StretchRect), 68);
    const auto por = [](uint8_t* onde, const Superf& s, const RECT* r) {
        const Superficie q = s.corpo.superficie(s.parte);
        const uint32_t tem = r != nullptr;
        std::memset(onde, 0, 32);
        std::memcpy(onde, &q, 12);
        std::memcpy(onde + 12, &tem, 4);
        if (r) std::memcpy(onde + 16, r, 16);
    };
    por(p, x, a);
    por(p + 32, y, b);
    std::memcpy(p + 64, &f, 4);
    x.corpo.usar();
    y.corpo.usar();
    y.corpo.partes[y.parte].cheia = true;
    y.corpo.partes[y.parte].copia = {};
    return D3D_OK;
}
HRESULT Dispositivo::ColorFill(IDirect3DSurface9* s, const RECT* onde, D3DCOLOR cor) {
    if (!s) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Superf& x = *minha(s);
    if (x.corpo.na_memoria()) return D3DERR_INVALIDCALL;
    const Superficie q = x.corpo.superficie(x.parte);
    const RECT r = onde ? *onde : RECT{};
    vivo_->pedir(POSICAO(ColorFill), q.id, q.face, q.nivel, onde ? 1u : 0u, r.left, r.top, r.right, r.bottom, cor);
    x.corpo.usar();
    x.corpo.partes[x.parte].cheia = true;
    return D3D_OK;
}

// ---------------------------------------------------------------- alvos

void Dispositivo::por_alvo(DWORD i, Superf* s) {
    Vivo::Estado& e = vivo_->estado;
    const Superficie novo = s ? s->corpo.superficie(s->parte) : Superficie{};
    if (std::memcmp(&novo, &e.alvo[i], sizeof novo) != 0) vivo_->vai_trocar_de_alvo();
    trocar(alvos_[i], s);
    vivo_->pedir(POSICAO(SetRenderTarget), static_cast<uint32_t>(i), novo.id, novo.face, novo.nivel);
    e.alvo[i] = novo;
    if (i || !s) return;
    const uint32_t l = s->corpo.largura(s->nivel()), a = s->corpo.altura(s->nivel());
    const uint32_t janela[] = {0, 0, l, a, 0, 0x3F800000u};  // como o motor faz do lado dele
    std::memcpy(e.janela, janela, sizeof janela);
    e.recorte[0] = e.recorte[1] = 0;
    e.recorte[2] = static_cast<int32_t>(l);
    e.recorte[3] = static_cast<int32_t>(a);
}
void Dispositivo::por_fundo(Superf* s) {
    const Superficie novo = s ? s->corpo.superficie(s->parte) : Superficie{};
    trocar(fundo_, s);
    vivo_->pedir(POSICAO(SetDepthStencilSurface), novo.id, novo.face, novo.nivel);
    vivo_->estado.fundo = novo;
}
HRESULT Dispositivo::SetRenderTarget(DWORD i, IDirect3DSurface9* s) {
    if (i > 3 || (!i && !s)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (s && !(minha(s)->corpo.r.uso & D3DUSAGE_RENDERTARGET)) return D3DERR_INVALIDCALL;
    por_alvo(i, s ? minha(s) : nullptr);
    return D3D_OK;
}
HRESULT Dispositivo::GetRenderTarget(DWORD i, IDirect3DSurface9** saida) {
    if (i > 3) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    return devolver(alvos_[i], saida, D3DERR_NOTFOUND);
}
HRESULT Dispositivo::SetDepthStencilSurface(IDirect3DSurface9* s) {
    const Dentro t(trinco);
    if (s && !(minha(s)->corpo.r.uso & D3DUSAGE_DEPTHSTENCIL)) return D3DERR_INVALIDCALL;
    por_fundo(s ? minha(s) : nullptr);
    return D3D_OK;
}
HRESULT Dispositivo::GetDepthStencilSurface(IDirect3DSurface9** saida) {
    const Dentro t(trinco);
    return devolver(fundo_, saida, D3DERR_NOTFOUND);
}
HRESULT Dispositivo::Clear(DWORD n, const D3DRECT* onde, DWORD o_que, D3DCOLOR cor, float z, DWORD estencil) {
    const Dentro t(trinco);
    if (!onde) n = 0;
    uint8_t* p = vivo_->anotar(POSICAO(Clear), 20 + n * 16);
    const DWORD u[] = {n, o_que, cor, Vivo::quatro_bytes(z), estencil};
    std::memcpy(p, u, 20);
    if (n) std::memcpy(p + 20, onde, n * 16);
    return D3D_OK;
}

// ---------------------------------------------------------------- ajustes

HRESULT Dispositivo::SetTransform(D3DTRANSFORMSTATETYPE qual, const D3DMATRIX* m) {
    if (!m || qual >= 512) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->matrizes.set(qual), gravando_->o.matrizes[qual] = *m, D3D_OK;
    lig_.matrizes[qual] = *m;
    Vivo::Estado& e = vivo_->estado;
    Matriz* q = qual == D3DTS_VIEW ? &e.vista : qual == D3DTS_PROJECTION ? &e.projecao : qual == D3DTS_WORLD ? &e.mundo : nullptr;
    if (!q) return D3D_OK;
    *q = matriz(*m);
    uint8_t* p = vivo_->anotar(POSICAO(SetTransform), 68);
    std::memcpy(p, &qual, 4);
    std::memcpy(p + 4, m, 64);
    return D3D_OK;
}
HRESULT Dispositivo::GetTransform(D3DTRANSFORMSTATETYPE qual, D3DMATRIX* m) {
    if (!m || qual >= 512) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const auto achou = lig_.matrizes.find(qual);
    *m = achou != lig_.matrizes.end() ? achou->second : matriz(kIdentidade);
    return D3D_OK;
}
HRESULT Dispositivo::MultiplyTransform(D3DTRANSFORMSTATETYPE qual, const D3DMATRIX* m) {
    D3DMATRIX antes;
    if (!m || FAILED(GetTransform(qual, &antes))) return D3DERR_INVALIDCALL;
    const D3DMATRIX novo = matriz(vezes(matriz(*m), matriz(antes)));
    return SetTransform(qual, &novo);
}
HRESULT Dispositivo::SetViewport(const D3DVIEWPORT9* j) {
    if (!j) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->janela = true, std::memcpy(gravando_->v.janela, j, 24), D3D_OK;
    if (std::memcmp(vivo_->estado.janela, j, 24) == 0) return D3D_OK;
    std::memcpy(vivo_->estado.janela, j, 24);
    std::memcpy(vivo_->anotar(POSICAO(SetViewport), 24), j, 24);
    return D3D_OK;
}
HRESULT Dispositivo::GetViewport(D3DVIEWPORT9* j) {
    if (!j) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(j, vivo_->estado.janela, 24);
    return D3D_OK;
}
HRESULT Dispositivo::SetScissorRect(const RECT* r) {
    if (!r) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->recorte = true, std::memcpy(gravando_->v.recorte, r, 16), D3D_OK;
    if (std::memcmp(vivo_->estado.recorte, r, 16) == 0) return D3D_OK;
    std::memcpy(vivo_->estado.recorte, r, 16);
    std::memcpy(vivo_->anotar(POSICAO(SetScissorRect), 16), r, 16);
    return D3D_OK;
}
HRESULT Dispositivo::GetScissorRect(RECT* r) {
    if (!r) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(r, vivo_->estado.recorte, 16);
    return D3D_OK;
}
HRESULT Dispositivo::SetMaterial(const D3DMATERIAL9* m) {
    if (!m) return D3DERR_INVALIDCALL;
    static_assert(sizeof(D3DMATERIAL9) == sizeof Vivo::Estado::material, "os mesmos 17 numeros");
    const Dentro t(trinco);
    if (gravando_) return gravando_->material = true, std::memcpy(gravando_->v.material, m, sizeof *m), D3D_OK;
    std::memcpy(vivo_->estado.material, m, sizeof *m);
    std::memcpy(vivo_->anotar(POSICAO(SetMaterial), sizeof *m), m, sizeof *m);
    return D3D_OK;
}
HRESULT Dispositivo::GetMaterial(D3DMATERIAL9* m) {
    if (!m) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(m, vivo_->estado.material, sizeof *m);
    return D3D_OK;
}
HRESULT Dispositivo::SetLight(DWORD i, const D3DLIGHT9* l) {
    if (!l) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    Ligado& onde = gravando_ ? gravando_->o : lig_;
    if (gravando_) gravando_->luzes = true;
    onde.luzes[i] = *l;
    return D3D_OK;
}
HRESULT Dispositivo::GetLight(DWORD i, D3DLIGHT9* l) {
    const Dentro t(trinco);
    const auto achou = lig_.luzes.find(i);
    if (!l || achou == lig_.luzes.end()) return D3DERR_INVALIDCALL;
    *l = achou->second;
    return D3D_OK;
}
HRESULT Dispositivo::LightEnable(DWORD i, BOOL sim) {
    const Dentro t(trinco);
    Ligado& onde = gravando_ ? gravando_->o : lig_;
    if (gravando_) gravando_->luzes = true;
    onde.luzes_acesas[i] = sim;
    return D3D_OK;
}
HRESULT Dispositivo::GetLightEnable(DWORD i, BOOL* sim) {
    if (!sim) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const auto achou = lig_.luzes_acesas.find(i);
    *sim = achou != lig_.luzes_acesas.end() && achou->second;
    return D3D_OK;
}
HRESULT Dispositivo::SetClipPlane(DWORD i, const float* p) {
    if (i >= kPlanos || !p) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->planos.set(i), std::memcpy(gravando_->v.cv[i], p, 16), D3D_OK;
    std::memcpy(vivo_->estado.cv[i], p, 16);
    vivo_->pedir(POSICAO(SetClipPlane), i, p[0], p[1], p[2], p[3]);
    return D3D_OK;
}
HRESULT Dispositivo::GetClipPlane(DWORD i, float* p) {
    if (i >= kPlanos || !p) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(p, vivo_->estado.cv[i], 16);
    return D3D_OK;
}
HRESULT Dispositivo::SetRenderState(D3DRENDERSTATETYPE qual, DWORD valor) {
    if (static_cast<uint32_t>(qual) > 255) return D3D_OK;
    const Dentro t(trinco);
    if (gravando_) return gravando_->rs.set(qual), gravando_->v.rs[qual] = valor, D3D_OK;
    uint32_t& meu = vivo_->estado.rs[qual];
    if (meu == valor) return D3D_OK;
    meu = valor;
    vivo_->pedir(POSICAO(SetRenderState), qual, valor);
    return D3D_OK;
}
HRESULT Dispositivo::GetRenderState(D3DRENDERSTATETYPE qual, DWORD* valor) {
    if (!valor || static_cast<uint32_t>(qual) > 255) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    *valor = vivo_->estado.rs[qual];
    return D3D_OK;
}
HRESULT Dispositivo::SetTextureStageState(DWORD i, D3DTEXTURESTAGESTATETYPE qual, DWORD valor) {
    if (i >= kEstagios || static_cast<uint32_t>(qual) >= 33) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->ts.set(i * 33 + qual), gravando_->v.ts[i][qual] = valor, D3D_OK;
    uint32_t& meu = vivo_->estado.ts[i][qual];
    if (meu == valor) return D3D_OK;
    meu = valor;
    vivo_->pedir(POSICAO(SetTextureStageState), i, qual, valor);
    return D3D_OK;
}
HRESULT Dispositivo::GetTextureStageState(DWORD i, D3DTEXTURESTAGESTATETYPE qual, DWORD* valor) {
    if (!valor || i >= kEstagios || static_cast<uint32_t>(qual) >= 33) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    *valor = vivo_->estado.ts[i][qual];
    return D3D_OK;
}
HRESULT Dispositivo::SetSamplerState(DWORD i, D3DSAMPLERSTATETYPE qual, DWORD valor) {
    const uint32_t l = lugar_da_textura(i);
    if (l >= kLugares || static_cast<uint32_t>(qual) >= 14) return D3D_OK;
    const Dentro t(trinco);
    if (gravando_) return gravando_->ler.set(l * 14 + qual), gravando_->v.ler[l][qual] = valor, D3D_OK;
    uint32_t& meu = vivo_->estado.ler[l][qual];
    if (meu == valor) return D3D_OK;
    meu = valor;
    vivo_->pedir(POSICAO(SetSamplerState), i, qual, valor);
    return D3D_OK;
}
HRESULT Dispositivo::GetSamplerState(DWORD i, D3DSAMPLERSTATETYPE qual, DWORD* valor) {
    const uint32_t l = lugar_da_textura(i);
    if (!valor || l >= kLugares || static_cast<uint32_t>(qual) >= 14) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    *valor = vivo_->estado.ler[l][qual];
    return D3D_OK;
}
HRESULT Dispositivo::SetTexture(DWORD i, IDirect3DBaseTexture9* x) {
    const uint32_t l = lugar_da_textura(i);
    if (l >= kLugares) return D3D_OK;
    const Dentro t(trinco);
    if (gravando_) return gravando_->texturas.set(l), trocar_textura(gravando_->o.texturas[l], x), D3D_OK;
    if (lig_.texturas[l] == x) return D3D_OK;
    trocar_textura(lig_.texturas[l], x);
    const Corpo* const c = corpo_de(x);
    if (c && !c->id) falta("SetTexture com uma textura que so mora na memoria");
    vivo_->estado.textura[l] = c ? c->id : 0;
    vivo_->pedir(POSICAO(SetTexture), i, vivo_->estado.textura[l]);
    return D3D_OK;
}
HRESULT Dispositivo::GetTexture(DWORD i, IDirect3DBaseTexture9** saida) {
    const uint32_t l = lugar_da_textura(i);
    if (l >= kLugares) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    return devolver(lig_.texturas[l], saida);
}

// ---------------------------------------------------------------- shaders e os números deles

size_t Dispositivo::palavras_do_shader(const DWORD* c) {
    if (!c || ((c[0] >> 16) != 0xFFFE && (c[0] >> 16) != 0xFFFF)) return 0;
    const bool com_tamanho = (c[0] >> 8 & 0xFF) >= 2;
    size_t n = 1;
    while (c[n] != 0xFFFF) {
        if ((c[n] & 0xFFFF) == 0xFFFE) n += (c[n] >> 16 & 0x7FFF) + 1;  // um comentário
        else if (com_tamanho && !(c[n] >> 31)) n += (c[n] >> 24 & 15) + 1;
        else ++n;
        if (n > 1u << 20) return 0;
    }
    return n + 1;
}
HRESULT Dispositivo::CreateVertexShader(const DWORD* c, IDirect3DVertexShader9** saida) {
    const size_t n = palavras_do_shader(c);
    if (!n || (c[0] >> 16) != 0xFFFE) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const std::vector<uint32_t> codigo(c, c + n);
    return criar<ShaderV>("CreateVertexShader", saida, vivo_->novo_shader(codigo.data(), n, false), std::vector<DWORD>(c, c + n));
}
HRESULT Dispositivo::CreatePixelShader(const DWORD* c, IDirect3DPixelShader9** saida) {
    const size_t n = palavras_do_shader(c);
    if (!n || (c[0] >> 16) != 0xFFFF) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const std::vector<uint32_t> codigo(c, c + n);
    return criar<ShaderP>("CreatePixelShader", saida, vivo_->novo_shader(codigo.data(), n, true), std::vector<DWORD>(c, c + n));
}
HRESULT Dispositivo::SetVertexShader(IDirect3DVertexShader9* s) {
    const Dentro t(trinco);
    auto* const x = static_cast<ShaderV*>(s);
    if (gravando_) return gravando_->vs = true, trocar(gravando_->o.vs, x), D3D_OK;
    if (lig_.vs == x) return D3D_OK;
    trocar(lig_.vs, x);
    vivo_->pedir(POSICAO(SetVertexShader), vivo_->estado.vertices = x ? x->id : 0);
    return D3D_OK;
}
HRESULT Dispositivo::GetVertexShader(IDirect3DVertexShader9** saida) {
    const Dentro t(trinco);
    return devolver(lig_.vs, saida);
}
HRESULT Dispositivo::SetPixelShader(IDirect3DPixelShader9* s) {
    const Dentro t(trinco);
    auto* const x = static_cast<ShaderP*>(s);
    if (gravando_) return gravando_->ps = true, trocar(gravando_->o.ps, x), D3D_OK;
    if (lig_.ps == x) return D3D_OK;
    trocar(lig_.ps, x);
    vivo_->pedir(POSICAO(SetPixelShader), vivo_->estado.pontos = x ? x->id : 0);
    return D3D_OK;
}
HRESULT Dispositivo::GetPixelShader(IDirect3DPixelShader9** saida) {
    const Dentro t(trinco);
    return devolver(lig_.ps, saida);
}

namespace {
bool cabem(UINT i, UINT n, UINT todos) { return i < todos && n <= todos - i; }
}  // namespace

HRESULT Dispositivo::SetVertexShaderConstantF(UINT i, const float* v, UINT n) {
    if (!v || !cabem(i, n, kAjustesDosVertices)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) {
        for (UINT k = i; k < i + n; ++k) gravando_->cv.set(k);
        std::memcpy(gravando_->v.cv[kNossosDosVertices + i], v, n * 16);
        return D3D_OK;
    }
    std::memcpy(vivo_->estado.cv[kNossosDosVertices + i], v, n * 16);
    uint8_t* p = vivo_->anotar(POSICAO(SetVertexShaderConstantF), 8 + n * 16);
    std::memcpy(p, &i, 4);
    std::memcpy(p + 4, &n, 4);
    std::memcpy(p + 8, v, n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::GetVertexShaderConstantF(UINT i, float* v, UINT n) {
    if (!v || !cabem(i, n, kAjustesDosVertices)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, vivo_->estado.cv[kNossosDosVertices + i], n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::SetPixelShaderConstantF(UINT i, const float* v, UINT n) {
    if (!v || !cabem(i, n, kAjustesDosPontos)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) {
        for (UINT k = i; k < i + n; ++k) gravando_->cp.set(k);
        std::memcpy(gravando_->v.cp[kNossosDosPontos + i], v, n * 16);
        return D3D_OK;
    }
    std::memcpy(vivo_->estado.cp[kNossosDosPontos + i], v, n * 16);
    uint8_t* p = vivo_->anotar(POSICAO(SetPixelShaderConstantF), 8 + n * 16);
    std::memcpy(p, &i, 4);
    std::memcpy(p + 4, &n, 4);
    std::memcpy(p + 8, v, n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::GetPixelShaderConstantF(UINT i, float* v, UINT n) {
    if (!v || !cabem(i, n, kAjustesDosPontos)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, vivo_->estado.cp[kNossosDosPontos + i], n * 16);
    return D3D_OK;
}
// Os inteiros só valem nos shaders que não os trazem escritos; o tradutor avisa quando encontra um desses.
HRESULT Dispositivo::SetVertexShaderConstantI(UINT i, const int* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    for (UINT k = i; gravando_ && k < i + n; ++k) gravando_->inteiros_v.set(k);
    std::memcpy((gravando_ ? gravando_->o : lig_).inteiros_v[i], v, n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::GetVertexShaderConstantI(UINT i, int* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, lig_.inteiros_v[i], n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::SetPixelShaderConstantI(UINT i, const int* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    for (UINT k = i; gravando_ && k < i + n; ++k) gravando_->inteiros_p.set(k);
    std::memcpy((gravando_ ? gravando_->o : lig_).inteiros_p[i], v, n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::GetPixelShaderConstantI(UINT i, int* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, lig_.inteiros_p[i], n * 16);
    return D3D_OK;
}
HRESULT Dispositivo::SetVertexShaderConstantB(UINT i, const BOOL* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    for (UINT k = i; gravando_ && k < i + n; ++k) gravando_->sim_v.set(k);
    std::memcpy((gravando_ ? gravando_->o : lig_).sim_v + i, v, n * 4);
    if (gravando_) return D3D_OK;
    for (UINT k = 0; k < n; ++k) vivo_->estado.cv[kPlanos + (i + k) / 4][(i + k) % 4] = v[k] ? 1.f : 0.f;
    uint8_t* p = vivo_->anotar(POSICAO(SetVertexShaderConstantB), 8 + n * 4);
    std::memcpy(p, &i, 4);
    std::memcpy(p + 4, &n, 4);
    std::memcpy(p + 8, v, n * 4);
    return D3D_OK;
}
HRESULT Dispositivo::GetVertexShaderConstantB(UINT i, BOOL* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, lig_.sim_v + i, n * 4);
    return D3D_OK;
}
HRESULT Dispositivo::SetPixelShaderConstantB(UINT i, const BOOL* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    for (UINT k = i; gravando_ && k < i + n; ++k) gravando_->sim_p.set(k);
    std::memcpy((gravando_ ? gravando_->o : lig_).sim_p + i, v, n * 4);
    return D3D_OK;
}
HRESULT Dispositivo::GetPixelShaderConstantB(UINT i, BOOL* v, UINT n) {
    if (!v || !cabem(i, n, 16)) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    std::memcpy(v, lig_.sim_p + i, n * 4);
    return D3D_OK;
}

// ---------------------------------------------------------------- vértices

HRESULT Dispositivo::CreateVertexDeclaration(const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** saida) {
    if (!e) return D3DERR_INVALIDCALL;
    size_t n = 0;
    while (e[n].Stream != 0xFF) {
        if (++n > MAXD3DDECLLENGTH) return D3DERR_INVALIDCALL;
    }
    const Dentro t(trinco);
    return criar<FormatoV>("CreateVertexDeclaration", saida, vivo_->novo_formato(e, (n + 1) * sizeof *e), std::vector<D3DVERTEXELEMENT9>(e, e + n + 1));
}
void Dispositivo::por_formato(FormatoV* f, DWORD fvf) {
    Vivo::Estado& e = vivo_->estado;
    if (f == lig_.formato && fvf == e.fvf) return;
    trocar(lig_.formato, f);
    e.formato = f ? f->id : 0;
    e.fvf = fvf;
    if (fvf) vivo_->pedir(POSICAO(SetFVF), fvf);
    else vivo_->pedir(POSICAO(SetVertexDeclaration), e.formato);
}
HRESULT Dispositivo::SetVertexDeclaration(IDirect3DVertexDeclaration9* f) {
    const Dentro t(trinco);
    auto* const x = static_cast<FormatoV*>(f);
    if (gravando_) return gravando_->formato = true, gravando_->v.fvf = 0, trocar(gravando_->o.formato, x), D3D_OK;
    por_formato(x, 0);
    return D3D_OK;
}
HRESULT Dispositivo::GetVertexDeclaration(IDirect3DVertexDeclaration9** saida) {
    const Dentro t(trinco);
    return devolver(lig_.formato, saida);
}
HRESULT Dispositivo::SetFVF(DWORD fvf) {
    if (!fvf) return D3D_OK;
    const Dentro t(trinco);
    if (gravando_) return gravando_->formato = true, gravando_->v.fvf = fvf, trocar<FormatoV>(gravando_->o.formato, nullptr), D3D_OK;
    por_formato(nullptr, fvf);
    return D3D_OK;
}
HRESULT Dispositivo::GetFVF(DWORD* fvf) {
    if (!fvf) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    *fvf = vivo_->estado.fvf;
    return D3D_OK;
}
void Dispositivo::pedir_fluxo(uint32_t i) {
    const auto& f = lig_.fluxos[i];
    Fluxo& e = vivo_->estado.fluxo[i];
    e.id = f.b ? f.b->bytes.lugar() : 0;
    e.inicio = f.inicio;
    e.passo = f.passo;
    vivo_->pedir(POSICAO(SetStreamSource), i, e.id, e.inicio, e.passo);
}
HRESULT Dispositivo::SetStreamSource(UINT i, IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) {
    if (i >= kFluxos) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    auto* const x = static_cast<Vertices*>(b);
    if (gravando_) {
        gravando_->fluxos.set(i);
        auto& f = gravando_->o.fluxos[i];
        trocar(f.b, x);
        f.inicio = inicio;
        f.passo = passo;
        return D3D_OK;
    }
    auto& f = lig_.fluxos[i];
    if (f.b == x && f.inicio == inicio && f.passo == passo) return D3D_OK;
    if (f.b != x) trocar(f.b, x);
    if (x || f.inicio != inicio) f.inicio = inicio;
    if (x) f.passo = passo;
    pedir_fluxo(i);
    return D3D_OK;
}
HRESULT Dispositivo::GetStreamSource(UINT i, IDirect3DVertexBuffer9** b, UINT* inicio, UINT* passo) {
    if (i >= kFluxos || !b) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (inicio) *inicio = lig_.fluxos[i].inicio;
    if (passo) *passo = lig_.fluxos[i].passo;
    return devolver(lig_.fluxos[i].b, b);
}
HRESULT Dispositivo::SetStreamSourceFreq(UINT i, UINT f) {
    if (i >= kFluxos || !f) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (gravando_) return gravando_->frequencias.set(i), gravando_->v.fluxo[i].frequencia = f, D3D_OK;
    uint32_t& meu = vivo_->estado.fluxo[i].frequencia;
    if (meu == f) return D3D_OK;
    meu = f;
    vivo_->pedir(POSICAO(SetStreamSourceFreq), i, f);
    return D3D_OK;
}
HRESULT Dispositivo::GetStreamSourceFreq(UINT i, UINT* f) {
    if (i >= kFluxos || !f) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    *f = vivo_->estado.fluxo[i].frequencia;
    return D3D_OK;
}
HRESULT Dispositivo::SetIndices(IDirect3DIndexBuffer9* b) {
    const Dentro t(trinco);
    auto* const x = static_cast<Indices*>(b);
    if (gravando_) return gravando_->indices = true, trocar(gravando_->o.indices, x), D3D_OK;
    if (lig_.indices == x) return D3D_OK;
    trocar(lig_.indices, x);
    vivo_->pedir(POSICAO(SetIndices), vivo_->estado.indices = x ? x->bytes.lugar() : 0);
    return D3D_OK;
}
HRESULT Dispositivo::GetIndices(IDirect3DIndexBuffer9** saida) {
    const Dentro t(trinco);
    return devolver(lig_.indices, saida);
}
void Dispositivo::mudou_de_lugar(const Bytes& b, bool indices) {
    if (indices) {
        if (lig_.indices && &lig_.indices->bytes == &b) vivo_->pedir(POSICAO(SetIndices), vivo_->estado.indices = b.lugar());
        return;
    }
    for (uint32_t i = 0; i < kFluxos; ++i) {
        if (lig_.fluxos[i].b && &lig_.fluxos[i].b->bytes == &b) pedir_fluxo(i);
    }
}

// ---------------------------------------------------------------- desenhar

void Dispositivo::mandar_abertos() {
    tentar("um desenho com o buffer aberto", [&] {
        for (const auto& f : lig_.fluxos) if (f.b) f.b->bytes.mandar_aberto();
        if (lig_.indices) lig_.indices->bytes.mandar_aberto();
        return D3D_OK;
    });
}
HRESULT Dispositivo::DrawPrimitive(D3DPRIMITIVETYPE figura, UINT primeiro, UINT n) {
    if (!n) return D3D_OK;
    const Dentro t(trinco);
    antes_de_desenhar();
    vivo_->pedir(POSICAO(DrawPrimitive), figura, primeiro, n);
    vivo_->desenhou();
    return D3D_OK;
}
HRESULT Dispositivo::DrawIndexedPrimitive(D3DPRIMITIVETYPE figura, INT base, UINT menor, UINT vertices, UINT primeiro, UINT n) {
    const Dentro t(trinco);
    if (!lig_.indices) return D3DERR_INVALIDCALL;
    if (!n) return D3D_OK;
    antes_de_desenhar();
    vivo_->pedir(POSICAO(DrawIndexedPrimitive), figura, base, menor, vertices, primeiro, n);
    vivo_->desenhou();
    return D3D_OK;
}
void Dispositivo::soltar_fluxo_zero() {  // o Direct3D 9 esquece o fluxo 0 depois de um desenho com os vértices junto
    auto& f = lig_.fluxos[0];
    trocar<Vertices>(f.b, nullptr);
    f.inicio = f.passo = 0;
    const uint32_t frequencia = vivo_->estado.fluxo[0].frequencia;
    vivo_->estado.fluxo[0] = {};
    if (frequencia == 1) return;
    vivo_->estado.fluxo[0].frequencia = frequencia;
    vivo_->pedir(POSICAO(SetStreamSourceFreq), 0u, frequencia);
}
HRESULT Dispositivo::DrawPrimitiveUP(D3DPRIMITIVETYPE figura, UINT n, const void* v, UINT passo) {
    if (!n) return D3D_OK;
    if (!v || !passo) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const size_t bytes = static_cast<size_t>(quantos_indices(figura, n)) * passo;
    uint8_t* p = vivo_->anotar(POSICAO(DrawPrimitiveUP), 12 + bytes);
    const DWORD u[] = {static_cast<DWORD>(figura), n, passo};
    std::memcpy(p, u, 12);
    std::memcpy(p + 12, v, bytes);
    soltar_fluxo_zero();
    vivo_->desenhou();
    return D3D_OK;
}
HRESULT Dispositivo::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE figura, UINT menor, UINT vertices, UINT n, const void* indices, D3DFORMAT f, const void* v, UINT passo) {
    if (!n) return D3D_OK;
    if (!v || !indices || !passo) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    const DWORD dos_indices = quantos_indices(figura, n) * (f == D3DFMT_INDEX32 ? 4u : 2u);
    const size_t dos_vertices = static_cast<size_t>(menor + vertices) * passo, antes = 28 + ((dos_indices + 3) & ~static_cast<size_t>(3));
    uint8_t* p = vivo_->anotar(POSICAO(DrawIndexedPrimitiveUP), antes + dos_vertices);
    const DWORD u[] = {static_cast<DWORD>(figura), menor, vertices, n, static_cast<DWORD>(f), passo, dos_indices};
    std::memcpy(p, u, 28);
    std::memcpy(p + 28, indices, dos_indices);
    std::memcpy(p + antes, v, dos_vertices);
    soltar_fluxo_zero();
    trocar<Indices>(lig_.indices, nullptr);
    vivo_->estado.indices = 0;
    vivo_->desenhou();
    return D3D_OK;
}

HRESULT Dispositivo::CreateQuery(D3DQUERYTYPE tipo, IDirect3DQuery9** saida) {
    if (!Pergunta::existe(tipo)) return D3DERR_NOTAVAILABLE;
    if (!saida) return D3D_OK;
    return criar<Pergunta>("CreateQuery", saida, tipo);
}

// ---------------------------------------------------------------- blocos de estado

HRESULT Dispositivo::CreateStateBlock(D3DSTATEBLOCKTYPE tipo, IDirect3DStateBlock9** saida) {
    if (tipo < D3DSBT_ALL || tipo > D3DSBT_VERTEXSTATE) return D3DERR_INVALIDCALL;
    return criar<Ajustados>("CreateStateBlock", saida, tipo);
}
HRESULT Dispositivo::BeginStateBlock() {
    const Dentro t(trinco);
    if (gravando_) return D3DERR_INVALIDCALL;
    IDirect3DStateBlock9* b = nullptr;
    const HRESULT hr = criar<Ajustados>("BeginStateBlock", &b, static_cast<D3DSTATEBLOCKTYPE>(0));
    gravando_ = static_cast<Ajustados*>(b);
    return hr;
}
HRESULT Dispositivo::EndStateBlock(IDirect3DStateBlock9** saida) {
    if (!saida) return D3DERR_INVALIDCALL;
    const Dentro t(trinco);
    if (!gravando_) return D3DERR_INVALIDCALL;
    *saida = std::exchange(gravando_, nullptr);
    return D3D_OK;
}

namespace {
constexpr uint8_t kAjustesDosPontosRs[] = {
    D3DRS_ZENABLE, D3DRS_FILLMODE, D3DRS_SHADEMODE, D3DRS_ZWRITEENABLE, D3DRS_ALPHATESTENABLE, D3DRS_LASTPIXEL, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_ZFUNC,
    D3DRS_ALPHAREF, D3DRS_ALPHAFUNC, D3DRS_DITHERENABLE, D3DRS_FOGSTART, D3DRS_FOGEND, D3DRS_FOGDENSITY, D3DRS_ALPHABLENDENABLE, D3DRS_DEPTHBIAS, D3DRS_STENCILENABLE,
    D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS, D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK, D3DRS_TEXTUREFACTOR,
    D3DRS_WRAP0, D3DRS_WRAP1, D3DRS_WRAP2, D3DRS_WRAP3, D3DRS_WRAP4, D3DRS_WRAP5, D3DRS_WRAP6, D3DRS_WRAP7, D3DRS_WRAP8, D3DRS_WRAP9, D3DRS_WRAP10, D3DRS_WRAP11,
    D3DRS_WRAP12, D3DRS_WRAP13, D3DRS_WRAP14, D3DRS_WRAP15, D3DRS_COLORWRITEENABLE, D3DRS_BLENDOP, D3DRS_SCISSORTESTENABLE, D3DRS_SLOPESCALEDEPTHBIAS,
    D3DRS_ANTIALIASEDLINEENABLE, D3DRS_TWOSIDEDSTENCILMODE, D3DRS_CCW_STENCILFAIL, D3DRS_CCW_STENCILZFAIL, D3DRS_CCW_STENCILPASS, D3DRS_CCW_STENCILFUNC,
    D3DRS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3, D3DRS_BLENDFACTOR, D3DRS_SRGBWRITEENABLE, D3DRS_SEPARATEALPHABLENDENABLE,
    D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA, D3DRS_BLENDOPALPHA};
constexpr uint8_t kAjustesDosVerticesRs[] = {
    D3DRS_CULLMODE, D3DRS_FOGENABLE, D3DRS_FOGCOLOR, D3DRS_FOGTABLEMODE, D3DRS_FOGSTART, D3DRS_FOGEND, D3DRS_FOGDENSITY, D3DRS_RANGEFOGENABLE, D3DRS_AMBIENT,
    D3DRS_COLORVERTEX, D3DRS_FOGVERTEXMODE, D3DRS_CLIPPING, D3DRS_LIGHTING, D3DRS_LOCALVIEWER, D3DRS_EMISSIVEMATERIALSOURCE, D3DRS_AMBIENTMATERIALSOURCE,
    D3DRS_DIFFUSEMATERIALSOURCE, D3DRS_SPECULARMATERIALSOURCE, D3DRS_VERTEXBLEND, D3DRS_CLIPPLANEENABLE, D3DRS_POINTSIZE, D3DRS_POINTSIZE_MIN,
    D3DRS_POINTSPRITEENABLE, D3DRS_POINTSCALEENABLE, D3DRS_POINTSCALE_A, D3DRS_POINTSCALE_B, D3DRS_POINTSCALE_C, D3DRS_MULTISAMPLEANTIALIAS, D3DRS_MULTISAMPLEMASK,
    D3DRS_PATCHEDGESTYLE, D3DRS_POINTSIZE_MAX, D3DRS_INDEXEDVERTEXBLENDENABLE, D3DRS_TWEENFACTOR, D3DRS_POSITIONDEGREE, D3DRS_NORMALDEGREE,
    D3DRS_MINTESSELLATIONLEVEL, D3DRS_MAXTESSELLATIONLEVEL, D3DRS_ADAPTIVETESS_X, D3DRS_ADAPTIVETESS_Y, D3DRS_ADAPTIVETESS_Z, D3DRS_ADAPTIVETESS_W,
    D3DRS_ENABLEADAPTIVETESSELLATION, D3DRS_NORMALIZENORMALS, D3DRS_SPECULARENABLE, D3DRS_SHADEMODE};
}  // namespace

Ajustados::Ajustados(Dispositivo* d, D3DSTATEBLOCKTYPE tipo) : Filho(d) {
    const bool todos = tipo == D3DSBT_ALL;
    if (todos || tipo == D3DSBT_PIXELSTATE) {
        for (const uint8_t r : kAjustesDosPontosRs) rs.set(r);
        ps = true;
        cp.set(), inteiros_p.set(), sim_p.set(), ts.set(), ler.set();
        for (uint32_t i = 0; tipo == D3DSBT_PIXELSTATE && i < 4 * 14; ++i) ler.reset(16 * 14 + i);
    }
    if (todos || tipo == D3DSBT_VERTEXSTATE) {
        for (const uint8_t r : kAjustesDosVerticesRs) rs.set(r);
        vs = formato = luzes = true;
        cv.set(), inteiros_v.set(), sim_v.set(), frequencias.set();
    }
    if (todos) {
        texturas.set(), fluxos.set(), planos.set(), matrizes.set();
        indices = janela = recorte = material = true;
    }
    if (tipo) copiar_do_device();
}
Ajustados::~Ajustados() { prender_objetos(false); }

// Solta os que estão aqui, ou prende os que acabaram de ser copiados.
void Ajustados::prender_objetos(bool sim) {
    const auto um = [&](auto*& x) {
        if (!x) return;
        if (sim) x->ligar();
        else x->desligar(), x = nullptr;
    };
    for (IDirect3DBaseTexture9*& t : o.texturas) {
        ligar_textura(t, sim);
        if (!sim) t = nullptr;
    }
    for (auto& f : o.fluxos) um(f.b);
    um(o.indices);
    um(o.vs);
    um(o.ps);
    um(o.formato);
}
void Ajustados::copiar_do_device() {
    const Vivo::Estado& e = d_->vivo().estado;
    const Ligado& l = d_->lig_;
    const uint32_t meu_fvf = v.fvf;
    // Os números vão todos: só os marcados são usados.
    std::memcpy(v.rs, e.rs, sizeof v.rs);
    std::memcpy(v.ts, e.ts, sizeof v.ts);
    std::copy(std::begin(e.ler), std::end(e.ler), v.ler);
    std::memcpy(v.cv, e.cv, sizeof v.cv);
    std::memcpy(v.cp, e.cp, sizeof v.cp);
    std::memcpy(v.material, e.material, sizeof v.material);
    std::memcpy(v.janela, e.janela, sizeof v.janela);
    std::memcpy(v.recorte, e.recorte, sizeof v.recorte);
    std::copy(std::begin(e.fluxo), std::end(e.fluxo), v.fluxo);
    v.fvf = formato ? e.fvf : meu_fvf;
    // Os objetos novos são presos antes de os antigos serem soltos.
    Ligado novo;
    for (uint32_t i = 0; i < kLugares; ++i) novo.texturas[i] = texturas[i] ? l.texturas[i] : nullptr;
    for (uint32_t i = 0; i < kFluxos; ++i) if (fluxos[i]) novo.fluxos[i] = l.fluxos[i];
    novo.indices = indices ? l.indices : nullptr;
    novo.vs = vs ? l.vs : nullptr;
    novo.ps = ps ? l.ps : nullptr;
    novo.formato = formato ? l.formato : nullptr;
    std::memcpy(novo.inteiros_v, l.inteiros_v, sizeof novo.inteiros_v);
    std::memcpy(novo.inteiros_p, l.inteiros_p, sizeof novo.inteiros_p);
    std::memcpy(novo.sim_v, l.sim_v, sizeof novo.sim_v);
    std::memcpy(novo.sim_p, l.sim_p, sizeof novo.sim_p);
    novo.matrizes = l.matrizes;
    novo.luzes = l.luzes;
    novo.luzes_acesas = l.luzes_acesas;
    std::swap(o, novo);
    prender_objetos(true);
    std::swap(o, novo);
    prender_objetos(false);
    std::swap(o, novo);
}
HRESULT Ajustados::Capture() {
    const Dentro t(d_);
    copiar_do_device();
    return D3D_OK;
}
HRESULT Ajustados::Apply() {
    const Dentro t(d_);
    if (d_->gravando_) return D3DERR_INVALIDCALL;
    Dispositivo& d = *d_;
    for (uint32_t i = 0; i < 256; ++i) if (rs[i]) d.SetRenderState(static_cast<D3DRENDERSTATETYPE>(i), v.rs[i]);
    for (uint32_t i = 0; i < ts.size(); ++i) if (ts[i] && i % 33) d.SetTextureStageState(i / 33, static_cast<D3DTEXTURESTAGESTATETYPE>(i % 33), v.ts[i / 33][i % 33]);
    const auto estagio = [](uint32_t l) { return l < 16 ? l : D3DVERTEXTEXTURESAMPLER0 + l - 16; };
    for (uint32_t i = 0; i < ler.size(); ++i) if (ler[i] && i % 14) d.SetSamplerState(estagio(i / 14), static_cast<D3DSAMPLERSTATETYPE>(i % 14), v.ler[i / 14][i % 14]);
    for (uint32_t i = 0; i < kLugares; ++i) if (texturas[i]) d.SetTexture(estagio(i), o.texturas[i]);
    for (uint32_t i = 0; i < kFluxos; ++i) if (fluxos[i]) d.SetStreamSource(i, o.fluxos[i].b, o.fluxos[i].inicio, o.fluxos[i].passo);
    for (uint32_t i = 0; i < kFluxos; ++i) if (frequencias[i]) d.SetStreamSourceFreq(i, v.fluxo[i].frequencia);
    if (indices) d.SetIndices(o.indices);
    if (vs) d.SetVertexShader(o.vs);
    if (ps) d.SetPixelShader(o.ps);
    if (formato) d.por_formato(o.formato, v.fvf);
    const auto trechos = [](const auto& quais, auto f) {
        for (size_t i = 0; i < quais.size();) {
            size_t ate = i;
            while (ate < quais.size() && quais[ate]) ++ate;
            if (ate > i) f(static_cast<UINT>(i), static_cast<UINT>(ate - i));
            i = ate + 1;
        }
    };
    trechos(cv, [&](UINT i, UINT n) { d.SetVertexShaderConstantF(i, v.cv[kNossosDosVertices + i], n); });
    trechos(cp, [&](UINT i, UINT n) { d.SetPixelShaderConstantF(i, v.cp[kNossosDosPontos + i], n); });
    trechos(inteiros_v, [&](UINT i, UINT n) { d.SetVertexShaderConstantI(i, o.inteiros_v[i], n); });
    trechos(inteiros_p, [&](UINT i, UINT n) { d.SetPixelShaderConstantI(i, o.inteiros_p[i], n); });
    trechos(sim_v, [&](UINT i, UINT n) { d.SetVertexShaderConstantB(i, o.sim_v + i, n); });
    trechos(sim_p, [&](UINT i, UINT n) { d.SetPixelShaderConstantB(i, o.sim_p + i, n); });
    for (uint32_t i = 0; i < kPlanos; ++i) if (planos[i]) d.SetClipPlane(i, v.cv[i]);
    for (const auto& m : o.matrizes) if (matrizes[m.first]) d.SetTransform(static_cast<D3DTRANSFORMSTATETYPE>(m.first), &m.second);
    if (material) d.SetMaterial(reinterpret_cast<const D3DMATERIAL9*>(v.material));
    if (luzes) {
        for (const auto& l : o.luzes) d.lig_.luzes[l.first] = l.second;
        for (const auto& l : o.luzes_acesas) d.lig_.luzes_acesas[l.first] = l.second;
    }
    if (janela) d.SetViewport(reinterpret_cast<const D3DVIEWPORT9*>(v.janela));
    if (recorte) d.SetScissorRect(reinterpret_cast<const RECT*>(v.recorte));
    return D3D_OK;
}

}  // namespace arc
