// O device: as 119 funções do IDirect3DDevice9, por cima do motor ao vivo.
#pragma once
#include <bitset>

#include "objetos.h"

namespace arc {

constexpr uint32_t kEstagios = 8;

// Tudo que o jogo ajusta e que o motor não guarda no `Vivo::estado`: os objetos, e o que só serve para devolver.
struct Ligado {
    IDirect3DBaseTexture9* texturas[kLugares] = {};
    struct {
        Vertices* b = nullptr;
        UINT inicio = 0, passo = 0;
    } fluxos[kFluxos];
    Indices* indices = nullptr;
    ShaderV* vs = nullptr;
    ShaderP* ps = nullptr;
    FormatoV* formato = nullptr;
    int inteiros_v[16][4] = {}, inteiros_p[16][4] = {};
    BOOL sim_v[16] = {}, sim_p[16] = {};
    std::map<DWORD, D3DMATRIX> matrizes;  // as que o motor não usa também
    std::map<DWORD, D3DLIGHT9> luzes;
    std::map<DWORD, BOOL> luzes_acesas;
};

class Ajustados;

class Dispositivo final : public IDirect3DDevice9 {
public:
    // O `vivo` já aberto. Lança exceção se faltar memória.
    Dispositivo(IDirect3D9* pai, std::unique_ptr<Vivo> vivo, HWND janela_do_foco, DWORD jeito, const D3DPRESENT_PARAMETERS& pp);
    ~Dispositivo();

    Trinco trinco;
    Vivo& vivo() { return *vivo_; }

    // Faz `f`, e traduz as falhas de memória e do Vulkan para as respostas do Direct3D.
    template <class F>
    HRESULT tentar(const char* o_que, F f) {
        try {
            return f();
        } catch (const std::bad_alloc&) {
            anotar(std::string("faltou memoria em ") + o_que);
            return D3DERR_OUTOFVIDEOMEMORY;
        } catch (const std::exception& e) {
            anotar(std::string(o_que) + ": " + e.what());
            return D3DERR_INVALIDCALL;
        }
    }
    // O buffer trocou de pedaço enquanto estava ligado.
    void mudou_de_lugar(const Bytes& b, bool indices);
    uint32_t escrevendo = 0;  // quantos buffers comuns o jogo está escrevendo agora

    void pedido_de_tela(D3DPRESENT_PARAMETERS* pp) const { *pp = pp_; }

    ARC_IUNKNOWN(&IID_IDirect3DDevice9)
    ULONG STDMETHODCALLTYPE AddRef() override { return ++n_; }
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override { return vivo_->parou ? D3DERR_DRIVERINTERNALERROR : D3D_OK; }
    UINT STDMETHODCALLTYPE GetAvailableTextureMem() override;
    HRESULT STDMETHODCALLTYPE EvictManagedResources() override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D9** saida) override;
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS9* c) override;
    HRESULT STDMETHODCALLTYPE GetDisplayMode(UINT troca, D3DDISPLAYMODE* m) override;
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS* p) override;
    HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT, UINT, IDirect3DSurface9*) override { return falta("SetCursorProperties"), D3D_OK; }
    void STDMETHODCALLTYPE SetCursorPosition(int x, int y, DWORD) override { SetCursorPos(x, y); }
    BOOL STDMETHODCALLTYPE ShowCursor(BOOL) override { return FALSE; }
    HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS*, IDirect3DSwapChain9**) override { return falta("CreateAdditionalSwapChain"); }
    HRESULT STDMETHODCALLTYPE GetSwapChain(UINT qual, IDirect3DSwapChain9** saida) override;
    UINT STDMETHODCALLTYPE GetNumberOfSwapChains() override { return 1; }
    HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS* pp) override;
    HRESULT STDMETHODCALLTYPE Present(const RECT* de, const RECT* para, HWND janela, const RGNDATA* area) override;
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT troca, UINT qual, D3DBACKBUFFER_TYPE tipo, IDirect3DSurface9** saida) override;
    HRESULT STDMETHODCALLTYPE GetRasterStatus(UINT, D3DRASTER_STATUS* s) override { return s ? *s = {}, D3D_OK : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE SetDialogBoxMode(BOOL) override { return D3D_OK; }
    void STDMETHODCALLTYPE SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP* r) override;
    void STDMETHODCALLTYPE GetGammaRamp(UINT, D3DGAMMARAMP* r) override { if (r) *r = gama_; }
    HRESULT STDMETHODCALLTYPE CreateTexture(UINT l, UINT a, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DTexture9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateVolumeTexture(UINT l, UINT a, UINT p, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DVolumeTexture9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateCubeTexture(UINT l, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DCubeTexture9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateVertexBuffer(UINT n, DWORD uso, DWORD fvf, D3DPOOL lugar, IDirect3DVertexBuffer9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateIndexBuffer(UINT n, DWORD uso, D3DFORMAT f, D3DPOOL lugar, IDirect3DIndexBuffer9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateRenderTarget(UINT l, UINT a, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL trava, IDirect3DSurface9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE CreateDepthStencilSurface(UINT l, UINT a, D3DFORMAT f, D3DMULTISAMPLE_TYPE m, DWORD q, BOOL joga, IDirect3DSurface9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE UpdateSurface(IDirect3DSurface9* de, const RECT* onde, IDirect3DSurface9* para, const POINT* canto) override;
    HRESULT STDMETHODCALLTYPE UpdateTexture(IDirect3DBaseTexture9* de, IDirect3DBaseTexture9* para) override;
    HRESULT STDMETHODCALLTYPE GetRenderTargetData(IDirect3DSurface9* de, IDirect3DSurface9* para) override;
    HRESULT STDMETHODCALLTYPE GetFrontBufferData(UINT troca, IDirect3DSurface9* para) override;
    HRESULT STDMETHODCALLTYPE StretchRect(IDirect3DSurface9* de, const RECT* a, IDirect3DSurface9* para, const RECT* b, D3DTEXTUREFILTERTYPE f) override;
    HRESULT STDMETHODCALLTYPE ColorFill(IDirect3DSurface9* s, const RECT* onde, D3DCOLOR cor) override;
    HRESULT STDMETHODCALLTYPE CreateOffscreenPlainSurface(UINT l, UINT a, D3DFORMAT f, D3DPOOL lugar, IDirect3DSurface9** saida, HANDLE*) override;
    HRESULT STDMETHODCALLTYPE SetRenderTarget(DWORD i, IDirect3DSurface9* s) override;
    HRESULT STDMETHODCALLTYPE GetRenderTarget(DWORD i, IDirect3DSurface9** saida) override;
    HRESULT STDMETHODCALLTYPE SetDepthStencilSurface(IDirect3DSurface9* s) override;
    HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface9** saida) override;
    HRESULT STDMETHODCALLTYPE BeginScene() override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE EndScene() override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE Clear(DWORD n, const D3DRECT* onde, DWORD o_que, D3DCOLOR cor, float z, DWORD estencil) override;
    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE qual, const D3DMATRIX* m) override;
    HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE qual, D3DMATRIX* m) override;
    HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE qual, const D3DMATRIX* m) override;
    HRESULT STDMETHODCALLTYPE SetViewport(const D3DVIEWPORT9* j) override;
    HRESULT STDMETHODCALLTYPE GetViewport(D3DVIEWPORT9* j) override;
    HRESULT STDMETHODCALLTYPE SetMaterial(const D3DMATERIAL9* m) override;
    HRESULT STDMETHODCALLTYPE GetMaterial(D3DMATERIAL9* m) override;
    HRESULT STDMETHODCALLTYPE SetLight(DWORD i, const D3DLIGHT9* l) override;
    HRESULT STDMETHODCALLTYPE GetLight(DWORD i, D3DLIGHT9* l) override;
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD i, BOOL sim) override;
    HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD i, BOOL* sim) override;
    HRESULT STDMETHODCALLTYPE SetClipPlane(DWORD i, const float* p) override;
    HRESULT STDMETHODCALLTYPE GetClipPlane(DWORD i, float* p) override;
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE qual, DWORD valor) override;
    HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE qual, DWORD* valor) override;
    HRESULT STDMETHODCALLTYPE CreateStateBlock(D3DSTATEBLOCKTYPE tipo, IDirect3DStateBlock9** saida) override;
    HRESULT STDMETHODCALLTYPE BeginStateBlock() override;
    HRESULT STDMETHODCALLTYPE EndStateBlock(IDirect3DStateBlock9** saida) override;
    HRESULT STDMETHODCALLTYPE SetClipStatus(const D3DCLIPSTATUS9*) override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE GetClipStatus(D3DCLIPSTATUS9* s) override { return s ? *s = {0, ~0u}, D3D_OK : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE GetTexture(DWORD i, IDirect3DBaseTexture9** saida) override;
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD i, IDirect3DBaseTexture9* t) override;
    HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD i, D3DTEXTURESTAGESTATETYPE qual, DWORD* valor) override;
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD i, D3DTEXTURESTAGESTATETYPE qual, DWORD valor) override;
    HRESULT STDMETHODCALLTYPE GetSamplerState(DWORD i, D3DSAMPLERSTATETYPE qual, DWORD* valor) override;
    HRESULT STDMETHODCALLTYPE SetSamplerState(DWORD i, D3DSAMPLERSTATETYPE qual, DWORD valor) override;
    HRESULT STDMETHODCALLTYPE ValidateDevice(DWORD* passadas) override { return passadas ? *passadas = 1, D3D_OK : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE SetPaletteEntries(UINT, const PALETTEENTRY*) override { return falta("SetPaletteEntries"); }
    HRESULT STDMETHODCALLTYPE GetPaletteEntries(UINT, PALETTEENTRY*) override { return D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE SetCurrentTexturePalette(UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE GetCurrentTexturePalette(UINT*) override { return D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE SetScissorRect(const RECT* r) override;
    HRESULT STDMETHODCALLTYPE GetScissorRect(RECT* r) override;
    HRESULT STDMETHODCALLTYPE SetSoftwareVertexProcessing(BOOL) override { return D3D_OK; }
    BOOL STDMETHODCALLTYPE GetSoftwareVertexProcessing() override { return FALSE; }
    HRESULT STDMETHODCALLTYPE SetNPatchMode(float) override { return D3D_OK; }
    float STDMETHODCALLTYPE GetNPatchMode() override { return 0; }
    HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE figura, UINT primeiro, UINT n) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE figura, INT base, UINT menor, UINT vertices, UINT primeiro, UINT n) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(D3DPRIMITIVETYPE figura, UINT n, const void* p, UINT passo) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE figura, UINT menor, UINT vertices, UINT n, const void* indices, D3DFORMAT f, const void* p, UINT passo) override;
    HRESULT STDMETHODCALLTYPE ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9*, IDirect3DVertexDeclaration9*, DWORD) override { return falta("ProcessVertices"); }
    HRESULT STDMETHODCALLTYPE CreateVertexDeclaration(const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** saida) override;
    HRESULT STDMETHODCALLTYPE SetVertexDeclaration(IDirect3DVertexDeclaration9* f) override;
    HRESULT STDMETHODCALLTYPE GetVertexDeclaration(IDirect3DVertexDeclaration9** saida) override;
    HRESULT STDMETHODCALLTYPE SetFVF(DWORD fvf) override;
    HRESULT STDMETHODCALLTYPE GetFVF(DWORD* fvf) override;
    HRESULT STDMETHODCALLTYPE CreateVertexShader(const DWORD* c, IDirect3DVertexShader9** saida) override;
    HRESULT STDMETHODCALLTYPE SetVertexShader(IDirect3DVertexShader9* s) override;
    HRESULT STDMETHODCALLTYPE GetVertexShader(IDirect3DVertexShader9** saida) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantF(UINT i, const float* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantF(UINT i, float* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantI(UINT i, const int* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantI(UINT i, int* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstantB(UINT i, const BOOL* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstantB(UINT i, BOOL* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE SetStreamSource(UINT i, IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) override;
    HRESULT STDMETHODCALLTYPE GetStreamSource(UINT i, IDirect3DVertexBuffer9** b, UINT* inicio, UINT* passo) override;
    HRESULT STDMETHODCALLTYPE SetStreamSourceFreq(UINT i, UINT f) override;
    HRESULT STDMETHODCALLTYPE GetStreamSourceFreq(UINT i, UINT* f) override;
    HRESULT STDMETHODCALLTYPE SetIndices(IDirect3DIndexBuffer9* b) override;
    HRESULT STDMETHODCALLTYPE GetIndices(IDirect3DIndexBuffer9** saida) override;
    HRESULT STDMETHODCALLTYPE CreatePixelShader(const DWORD* c, IDirect3DPixelShader9** saida) override;
    HRESULT STDMETHODCALLTYPE SetPixelShader(IDirect3DPixelShader9* s) override;
    HRESULT STDMETHODCALLTYPE GetPixelShader(IDirect3DPixelShader9** saida) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantF(UINT i, const float* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantF(UINT i, float* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantI(UINT i, const int* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantI(UINT i, int* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstantB(UINT i, const BOOL* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstantB(UINT i, BOOL* v, UINT n) override;
    HRESULT STDMETHODCALLTYPE DrawRectPatch(UINT, const float*, const D3DRECTPATCH_INFO*) override { return falta("DrawRectPatch"); }
    HRESULT STDMETHODCALLTYPE DrawTriPatch(UINT, const float*, const D3DTRIPATCH_INFO*) override { return falta("DrawTriPatch"); }
    HRESULT STDMETHODCALLTYPE DeletePatch(UINT) override { return D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE CreateQuery(D3DQUERYTYPE tipo, IDirect3DQuery9** saida) override;

private:
    friend class Ajustados;
    friend class Troca;

    void abrir_tela(D3DPRESENT_PARAMETERS& pp);
    void ajustes_de_fabrica();
    void soltar_objetos();
    void aplicar_janela();
    void contar_problemas();
    void contar_o_ritmo(bool acabou);
    template <class T, class I, class... A>
    HRESULT criar(const char* o_que, I** saida, A&&... a);
    HRESULT superficie_nova(const char* o_que, uint32_t classe, UINT l, UINT a, D3DFORMAT f, DWORD uso, D3DPOOL lugar, UINT amostras, UINT qualidade, bool trava, IDirect3DSurface9** saida);
    void por_formato(FormatoV* f, DWORD fvf);
    void por_alvo(DWORD i, Superf* s);
    void por_fundo(Superf* s);
    void soltar_fluxo_zero();
    void pedir_fluxo(uint32_t i);
    void antes_de_desenhar() { if (escrevendo) mandar_abertos(); }
    void mandar_abertos();
    static size_t palavras_do_shader(const DWORD* c);

    std::atomic<ULONG> n_{1};
    IDirect3D9* const pai_;
    std::unique_ptr<Vivo> vivo_;
    const HWND foco_;
    const DWORD jeito_;
    D3DPRESENT_PARAMETERS pp_ = {};
    D3DGAMMARAMP gama_ = {};
    Superf* tela_ = nullptr;
    Superf* fundo_da_tela_ = nullptr;
    Superf* alvos_[4] = {};
    Superf* fundo_ = nullptr;
    Ligado lig_;
    IDirect3DSwapChain9* troca_ = nullptr;
    Ajustados* gravando_ = nullptr;  // entre BeginStateBlock e EndStateBlock
    size_t problemas_vistos_ = 0;
    Ritmo ritmo_;
    double fim_do_quadro_ = 0;
    uint32_t quadros_ = 0, parar_em_ = 0;
};

// Um bloco de estado: quais ajustes ele guarda, e os valores.
class Ajustados final : public IDirect3DStateBlock9, public Filho {
public:
    Ajustados(Dispositivo* d, D3DSTATEBLOCKTYPE tipo);  // zero: vazio, para gravar
    ~Ajustados() override;
    ARC_IUNKNOWN(&IID_IDirect3DStateBlock9)
    ARC_CONTAGEM
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(device(), saida); }
    HRESULT STDMETHODCALLTYPE Capture() override;
    HRESULT STDMETHODCALLTYPE Apply() override;

    // Quais.
    std::bitset<256> rs, cv;
    std::bitset<224> cp;
    std::bitset<kEstagios * 33> ts;
    std::bitset<kLugares * 14> ler;
    std::bitset<kLugares> texturas;
    std::bitset<16> fluxos, frequencias, inteiros_v, inteiros_p, sim_v, sim_p;
    std::bitset<6> planos;
    std::bitset<512> matrizes;
    bool indices = false, vs = false, ps = false, formato = false, janela = false, recorte = false, material = false, luzes = false;
    // Os valores. Os objetos ficam presos enquanto estão aqui.
    Vivo::Estado v = {};
    Ligado o;

private:
    void copiar_do_device();
    void prender_objetos(bool sim);
};

HRESULT capacidades(D3DCAPS9* c);
bool da_para_criar(uint32_t formato, DWORD uso, uint32_t classe);
uint32_t niveis_de(UINT pedidos, UINT maior, DWORD uso);

}  // namespace arc
