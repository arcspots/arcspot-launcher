// A porta da DLL: Direct3DCreate9 e o IDirect3D9, que dizem ao jogo o que esta placa sabe fazer.
// Se o Vulkan não abrir, Direct3DCreate9 devolve nada, e quem chamou segue com o Direct3D 9 de sempre.
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include <set>
#include <tuple>

#include "dispositivo.h"

namespace arc {

namespace {

std::mutex g_tranca_do_registro;
std::wstring g_registro;

// arcspot\motor.log, ao lado do programa. Recomeça a cada vez; sem a pasta, não grava nada.
void escolher_registro() {
    wchar_t nome[1024] = L"";
    const DWORD n = GetModuleFileNameW(nullptr, nome, 1024);
    std::wstring p(nome, n < 1024 ? n : 0);
    p = p.substr(0, p.find_last_of(L"\\/") + 1) + L"arcspot\\motor.log";
    const std::lock_guard<std::mutex> t(g_tranca_do_registro);
    if (!g_registro.empty()) return;
    g_registro = p;
    if (FILE* f = _wfopen(p.c_str(), L"wb")) std::fclose(f);
}

// arcspot\motor_materiais.bin: o que preparar antes. Um programa de cada vez; sem a pasta, ou com outro usando,
// o motor só não lembra.
void abrir_livro(Vivo& v) {
    std::wstring p;
    {
        const std::lock_guard<std::mutex> t(g_tranca_do_registro);
        p = g_registro;
    }
    if (p.empty()) return;
    p = p.substr(0, p.find_last_of(L'\\') + 1) + L"motor_materiais.bin";
    FILE* f = _wfsopen(p.c_str(), L"r+b", _SH_DENYRW);
    if (!f && GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) f = _wfsopen(p.c_str(), L"w+b", _SH_DENYRW);
    if (f) v.lembrar(f, GetEnvironmentVariableW(L"ARCSPOT_ESPERAR_LIVRO", nullptr, 0) != 0);
}

}  // namespace

void anotar(const std::string& linha) { anotar(std::vector<std::string>{linha}); }
void anotar(const std::vector<std::string>& linhas) {
    SYSTEMTIME h;
    GetLocalTime(&h);
    char hora[16];
    std::snprintf(hora, sizeof hora, "%02u:%02u:%02u  ", h.wHour % 100u, h.wMinute % 100u, h.wSecond % 100u);
    const std::lock_guard<std::mutex> t(g_tranca_do_registro);
    FILE* const f = g_registro.empty() ? nullptr : _wfopen(g_registro.c_str(), L"ab");
    if (!f) return;
    for (const std::string& l : linhas) std::fprintf(f, "%s%s\r\n", hora, l.c_str());
    std::fclose(f);
}
namespace {
void uma_vez(const std::string& linha) {
    static std::mutex tranca;
    static std::set<std::string> ditos;
    const std::lock_guard<std::mutex> t(tranca);
    if (ditos.size() < 200 && ditos.insert(linha).second) anotar(linha);
}
}  // namespace
HRESULT falta(const char* o_que) {
    uma_vez(std::string("FALTA: ") + o_que);
    return D3DERR_INVALIDCALL;
}
void notar(const char* o_que) { uma_vez(std::string("nota: ") + o_que); }

bool da_para_criar(uint32_t formato, DWORD uso, uint32_t classe) {
    const Formato f = formato_de(formato);
    if (f.f == VK_FORMAT_UNDEFINED || (!f.profundidade && !medida(formato).bytes)) return false;
    const bool fundo = (uso & D3DUSAGE_DEPTHSTENCIL) || classe == kProfundidade;
    const bool cor = (uso & D3DUSAGE_RENDERTARGET) || classe == kAlvo;
    // Um alvo é escrito sem trocar as cores de lugar: só servem os formatos em que a ordem já é a mesma.
    const bool misturado = formato == D3DFMT_A8 || formato == D3DFMT_A8L8 || medida(formato).lado > 1;
    if (fundo) return f.profundidade && !cor && classe != kVolume && classe != kCubo;
    if (cor) return !f.profundidade && !misturado && classe != kVolume;
    return !f.profundidade || formato == quatro_letras('I', 'N', 'T', 'Z');
}
uint32_t niveis_de(UINT pedidos, UINT maior, DWORD uso) {
    uint32_t todos = 1;
    while (maior >> todos) ++todos;
    if ((uso & D3DUSAGE_AUTOGENMIPMAP) || pedidos == 0) return todos;
    return std::min(pedidos, todos);
}

// O que um GTA IV de 2008 procura: shaders 3.0, texturas de 8192, quatro alvos e instâncias.
HRESULT capacidades(D3DCAPS9* c) {
    if (!c) return D3DERR_INVALIDCALL;
    *c = {};
    c->DeviceType = D3DDEVTYPE_HAL;
    c->Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
    c->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
    c->PresentationIntervals = D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
    c->CursorCaps = D3DCURSORCAPS_COLOR;
    c->DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY |
                 D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX | D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_TEXTURENONLOCALVIDMEM |
                 D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX | D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_PUREDEVICE;
    c->PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE |
                           D3DPMISCCAPS_CLIPTLVERTS | D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_INDEPENDENTWRITEMASKS |
                           D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS | D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING;
    c->RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_MIPMAPLODBIAS |
                    D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_ZFOG | D3DPRASTERCAPS_COLORPERSPECTIVE | D3DPRASTERCAPS_SCISSORTEST |
                    D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS | D3DPRASTERCAPS_DEPTHBIAS;
    c->ZCmpCaps = c->AlphaCmpCaps = c->StencilCaps = 0xFF;
    c->StencilCaps |= D3DSTENCILCAPS_TWOSIDED;
    c->SrcBlendCaps = c->DestBlendCaps = 0x1FFF | D3DPBLENDCAPS_BLENDFACTOR;
    c->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    c->TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE | D3DPTEXTURECAPS_PROJECTED |
                     D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP | D3DPTEXTURECAPS_MIPCUBEMAP;
    c->TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MINFANISOTROPIC | D3DPTFILTERCAPS_MIPFPOINT |
                           D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    c->CubeTextureFilterCaps = c->VolumeTextureFilterCaps = c->TextureFilterCaps;
    c->VertexTextureFilterCaps = c->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    c->TextureAddressCaps = c->VolumeTextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP | D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV;
    c->LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP | D3DLINECAPS_FOG;
    c->MaxTextureWidth = c->MaxTextureHeight = 8192;
    c->MaxVolumeExtent = 2048;
    c->MaxTextureRepeat = 8192;
    c->MaxTextureAspectRatio = 8192;
    c->MaxAnisotropy = 16;
    c->MaxVertexW = 1e10f;
    c->GuardBandLeft = c->GuardBandTop = -32768.f;
    c->GuardBandRight = c->GuardBandBottom = 32768.f;
    c->FVFCaps = 8 | D3DFVFCAPS_PSIZE;
    c->TextureOpCaps = 0x03FFFFFF;
    c->MaxTextureBlendStages = kEstagios;
    c->MaxSimultaneousTextures = kEstagios;
    c->VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS | D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
    c->MaxActiveLights = 8;
    c->MaxUserClipPlanes = kPlanos;
    c->MaxVertexBlendMatrices = 4;
    c->MaxPointSize = 256;
    c->MaxPrimitiveCount = 0x555555;
    c->MaxVertexIndex = 0xFFFFFF;
    c->MaxStreams = kFluxos;
    c->MaxStreamStride = 508;
    c->VertexShaderVersion = D3DVS_VERSION(3, 0);
    c->PixelShaderVersion = D3DPS_VERSION(3, 0);
    c->MaxVertexShaderConst = kAjustesDosVertices;
    c->PixelShader1xMaxValue = 3.4e38f;
    c->DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES;
    c->NumberOfAdaptersInGroup = 1;
    c->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N | D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    c->NumSimultaneousRTs = 4;
    c->VS20Caps = {D3DVS20CAPS_PREDICATION, D3DVS20_MAX_DYNAMICFLOWCONTROLDEPTH, D3DVS20_MAX_NUMTEMPS, D3DVS20_MAX_STATICFLOWCONTROLDEPTH};
    c->PS20Caps = {D3DPS20CAPS_ARBITRARYSWIZZLE | D3DPS20CAPS_GRADIENTINSTRUCTIONS | D3DPS20CAPS_PREDICATION | D3DPS20CAPS_NODEPENDENTREADLIMIT | D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT,
                   D3DPS20_MAX_DYNAMICFLOWCONTROLDEPTH, D3DPS20_MAX_NUMTEMPS, D3DPS20_MAX_STATICFLOWCONTROLDEPTH, D3DPS20_MAX_NUMINSTRUCTIONSLOTS};
    c->MaxVShaderInstructionsExecuted = c->MaxPShaderInstructionsExecuted = 65535;
    c->MaxVertexShader30InstructionSlots = c->MaxPixelShader30InstructionSlots = 32768;
    return D3D_OK;
}

class Entrada final : public IDirect3D9 {
public:
    explicit Entrada(std::unique_ptr<Vivo> v) : dados_(v->v.dados), vivo_(std::move(v)) { ler_modos(); }

    ARC_IUNKNOWN(&IID_IDirect3D9)
    ULONG STDMETHODCALLTYPE AddRef() override { return ++n_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG n = --n_;
        if (n == 0) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void*) override { return D3DERR_INVALIDCALL; }
    UINT STDMETHODCALLTYPE GetAdapterCount() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetAdapterIdentifier(UINT placa, DWORD, D3DADAPTER_IDENTIFIER9* i) override {
        if (placa || !i) return D3DERR_INVALIDCALL;
        *i = {};
        std::snprintf(i->Description, sizeof i->Description, "%s", dados_.deviceName);
        std::snprintf(i->DeviceName, sizeof i->DeviceName, "\\\\.\\DISPLAY1");
        const char* const driver = dados_.vendorID == 0x10DE ? "nvd3dum.dll" : dados_.vendorID == 0x1002 ? "aticfx32.dll" : "igdumd32.dll";
        std::snprintf(i->Driver, sizeof i->Driver, "%s", driver);
        // A versão, do jeito que o Windows escreve a de cada marca: a 572.83 da NVIDIA é a 32.0.15.7283.
        uint32_t fim = dados_.driverVersion & 0xFFFF, meio = 15;
        if (dados_.vendorID == 0x10DE) {
            const uint32_t n = (dados_.driverVersion >> 22) * 100 + (dados_.driverVersion >> 14 & 0xFF);
            fim = n % 10000;
            meio = 10 + n / 10000;
        }
        i->DriverVersion.HighPart = 32 << 16;
        i->DriverVersion.LowPart = meio << 16 | fim;
        i->VendorId = dados_.vendorID;
        i->DeviceId = dados_.deviceID;
        i->DeviceIdentifier = {dados_.vendorID, static_cast<WORD>(dados_.deviceID), 0xA5C, {'a', 'r', 'c', 's', 'p', 'o', 't', '3'}};
        i->WHQLLevel = 1;
        return D3D_OK;
    }
    UINT STDMETHODCALLTYPE GetAdapterModeCount(UINT placa, D3DFORMAT f) override { return placa || !de_tela(f) ? 0 : static_cast<UINT>(modos_.size()); }
    HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT placa, D3DFORMAT f, UINT qual, D3DDISPLAYMODE* m) override {
        if (!m || qual >= GetAdapterModeCount(placa, f)) return D3DERR_INVALIDCALL;
        *m = modos_[qual];
        m->Format = f;
        return D3D_OK;
    }
    HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT placa, D3DDISPLAYMODE* m) override {
        DEVMODEW d = {};
        d.dmSize = sizeof d;
        if (placa || !m) return D3DERR_INVALIDCALL;
        if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &d)) return D3DERR_NOTAVAILABLE;
        *m = {d.dmPelsWidth, d.dmPelsHeight, d.dmDisplayFrequency, D3DFMT_X8R8G8B8};
        return D3D_OK;
    }
    HRESULT STDMETHODCALLTYPE CheckDeviceType(UINT placa, D3DDEVTYPE tipo, D3DFORMAT tela, D3DFORMAT fundo, BOOL) override {
        if (placa) return D3DERR_INVALIDCALL;
        return tipo == D3DDEVTYPE_HAL && de_tela(tela) && (fundo == D3DFMT_UNKNOWN || de_tela(fundo) || fundo == D3DFMT_A8R8G8B8) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE CheckDeviceFormat(UINT placa, D3DDEVTYPE tipo, D3DFORMAT, DWORD uso, D3DRESOURCETYPE recurso, D3DFORMAT f) override {
        if (placa) return D3DERR_INVALIDCALL;
        if (tipo != D3DDEVTYPE_HAL) return D3DERR_NOTAVAILABLE;
        if (recurso == D3DRTYPE_VERTEXBUFFER || recurso == D3DRTYPE_INDEXBUFFER) return D3D_OK;
        const uint32_t classe = recurso == D3DRTYPE_CUBETEXTURE ? kCubo : recurso == D3DRTYPE_VOLUMETEXTURE || recurso == D3DRTYPE_VOLUME ? kVolume : kTextura;
        if (!da_para_criar(f, uso, classe)) return D3DERR_NOTAVAILABLE;
        // Sem a conta de sRGB no alvo: a GTX 1050 faz, o motor ainda não.
        if ((uso & D3DUSAGE_QUERY_SRGBWRITE) != 0) return D3DERR_NOTAVAILABLE;
        return D3D_OK;
    }
    HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(UINT placa, D3DDEVTYPE, D3DFORMAT f, BOOL, D3DMULTISAMPLE_TYPE m, DWORD* q) override {
        if (placa) return D3DERR_INVALIDCALL;
        if (q) *q = 1;
        return m == D3DMULTISAMPLE_NONE && formato_de(f).f != VK_FORMAT_UNDEFINED ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(UINT placa, D3DDEVTYPE, D3DFORMAT, D3DFORMAT alvo, D3DFORMAT fundo) override {
        if (placa) return D3DERR_INVALIDCALL;
        return da_para_criar(alvo, D3DUSAGE_RENDERTARGET, kAlvo) && da_para_criar(fundo, D3DUSAGE_DEPTHSTENCIL, kProfundidade) ? D3D_OK : D3DERR_NOTAVAILABLE;
    }
    HRESULT STDMETHODCALLTYPE CheckDeviceFormatConversion(UINT, D3DDEVTYPE, D3DFORMAT, D3DFORMAT) override { return D3D_OK; }
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT placa, D3DDEVTYPE, D3DCAPS9* c) override { return placa ? D3DERR_INVALIDCALL : capacidades(c); }
    HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT) override { return MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY); }
    HRESULT STDMETHODCALLTYPE CreateDevice(UINT placa, D3DDEVTYPE tipo, HWND janela, DWORD jeito, D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** saida) override {
        if (placa || !pp || !saida || tipo != D3DDEVTYPE_HAL) return D3DERR_INVALIDCALL;
        *saida = nullptr;
        if (!janela && !pp->hDeviceWindow) return D3DERR_INVALIDCALL;
        try {
            std::unique_ptr<Vivo> v = std::move(vivo_);
            if (!v) {  // o segundo device
                v = std::make_unique<Vivo>();
                const std::string erro = v->abrir(false);
                if (!erro.empty()) return anotar(erro), D3DERR_NOTAVAILABLE;
            }
            abrir_livro(*v);
            auto* const d = new Dispositivo(this, std::move(v), janela, jeito, *pp);
            d->pedido_de_tela(pp);
            *saida = d;
            anotar("device criado: " + std::to_string(pp->BackBufferWidth) + "x" + std::to_string(pp->BackBufferHeight) + (pp->Windowed ? ", janela" : ", tela cheia"));
            return D3D_OK;
        } catch (const std::exception& e) {
            anotar(std::string("CreateDevice falhou: ") + e.what());
            return D3DERR_NOTAVAILABLE;
        }
    }

private:
    static bool de_tela(D3DFORMAT f) { return f == D3DFMT_X8R8G8B8; }
    void ler_modos() {
        DEVMODEW d = {};
        d.dmSize = sizeof d;
        for (DWORD i = 0; EnumDisplaySettingsW(nullptr, i, &d); ++i) {
            if (d.dmBitsPerPel != 32) continue;
            const auto igual = [&](const D3DDISPLAYMODE& m) { return m.Width == d.dmPelsWidth && m.Height == d.dmPelsHeight && m.RefreshRate == d.dmDisplayFrequency; };
            if (std::none_of(modos_.begin(), modos_.end(), igual)) modos_.push_back({d.dmPelsWidth, d.dmPelsHeight, d.dmDisplayFrequency, D3DFMT_X8R8G8B8});
        }
        std::sort(modos_.begin(), modos_.end(), [](const D3DDISPLAYMODE& a, const D3DDISPLAYMODE& b) {
            return std::tie(a.Width, a.Height, a.RefreshRate) < std::tie(b.Width, b.Height, b.RefreshRate);
        });
    }

    std::atomic<ULONG> n_{1};
    const VkPhysicalDeviceProperties dados_;
    std::unique_ptr<Vivo> vivo_;  // já aberto, esperando o primeiro device
    std::vector<D3DDISPLAYMODE> modos_;
};

}  // namespace arc

// O launcher procura este texto antes de copiar, trocar ou apagar a DLL.
extern "C" __declspec(dllexport) const char arcspot_marca_do_motor[] = "ARCSPOT-MOTOR-D3D9";

extern "C" IDirect3D9* WINAPI arcspot_Direct3DCreate9(UINT) {
    arc::escolher_registro();
    try {
        auto v = std::make_unique<arc::Vivo>();
        const std::string erro = v->abrir(GetEnvironmentVariableW(L"ARCSPOT_VALIDAR", nullptr, 0) != 0);
        if (!erro.empty()) return arc::anotar("o Vulkan nao abriu: " + erro), nullptr;
        arc::anotar(std::string("motor proprio aberto em ") + v->v.dados.deviceName);
        return new arc::Entrada(std::move(v));
    } catch (const std::exception& e) {
        arc::anotar(std::string("o motor nao abriu: ") + e.what());
        return nullptr;
    }
}
