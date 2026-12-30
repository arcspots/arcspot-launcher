#include "motor_proprio.h"

#include "arquivos.h"

namespace arc {
namespace {

constexpr unsigned kQuadrosParaConfiar = 600;

// Existe enquanto o motor ainda não provou que funciona. Se o jogo abre e ela já está lá, a última vez acabou mal.
std::wstring marca() { return pasta_arcspot() + L"motor_abrindo.txt"; }

// Mods que trocam o Direct3D, como o FusionFix, contam os quadros para saber se a escolha deles funcionou. Se o de
// sempre nunca mostrasse nada, eles achariam que falhou e desligariam o Vulkan. Uma janela escondida resolve.
void acordar(IDirect3D9* d3d) {
    const HWND janela = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, nullptr, nullptr);
    if (!janela) return;
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = pp.BackBufferHeight = 16;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.Windowed = TRUE;
    pp.hDeviceWindow = janela;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    IDirect3DDevice9* d = nullptr;
    const HRESULT hr = d3d->CreateDevice(0, D3DDEVTYPE_HAL, janela, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED | D3DCREATE_FPU_PRESERVE, &pp, &d);
    for (int i = 0; SUCCEEDED(hr) && d && i < 3; ++i) d->Present(nullptr, nullptr, nullptr, nullptr);
    if (d) d->Release();
    DestroyWindow(janela);
    registrar(formatar("motor proprio: o Direct3D de sempre ficou de reserva (%#lx)", static_cast<unsigned long>(hr)));
}

template <class F, class... A>
auto pela_placa(F f, A... a) {
    return (motor_proprio().de_sempre()->*f)(a...);
}
HRESULT STDMETHODCALLTYPE nosso_Identifier(Capa*, UINT placa, DWORD jeito, D3DADAPTER_IDENTIFIER9* i) { return pela_placa(&IDirect3D9::GetAdapterIdentifier, placa, jeito, i); }
UINT STDMETHODCALLTYPE nosso_ModeCount(Capa*, UINT placa, D3DFORMAT f) { return pela_placa(&IDirect3D9::GetAdapterModeCount, placa, f); }
HRESULT STDMETHODCALLTYPE nosso_EnumModes(Capa*, UINT placa, D3DFORMAT f, UINT qual, D3DDISPLAYMODE* m) { return pela_placa(&IDirect3D9::EnumAdapterModes, placa, f, qual, m); }
HRESULT STDMETHODCALLTYPE nosso_AdapterMode(Capa*, UINT placa, D3DDISPLAYMODE* m) { return pela_placa(&IDirect3D9::GetAdapterDisplayMode, placa, m); }

}  // namespace

MotorProprio& motor_proprio() {
    static MotorProprio m;
    return m;
}

const std::vector<Nossa>& MotorProprio::perguntas_sobre_a_placa() const {
    static const std::vector<Nossa> lista = {{5, reinterpret_cast<void*>(&nosso_Identifier)},
                                             {6, reinterpret_cast<void*>(&nosso_ModeCount)},
                                             {7, reinterpret_cast<void*>(&nosso_EnumModes)},
                                             {8, reinterpret_cast<void*>(&nosso_AdapterMode)}};
    return lista;
}

void MotorProprio::desligar(const char* motivo) {
    registrar(std::string("motor proprio: DESLIGADO, ") + motivo);
    if (!gravar_opcao(L"motor", L"ligado", 0)) registrar("ERRO: nao deu para gravar isso no arcspot.ini");
    DeleteFileW(marca().c_str());
}

IDirect3D9* MotorProprio::abrir(IDirect3D9* de_sempre) {
    if (!de_sempre || nosso_ || ler_opcao(L"motor", L"ligado", 0) != 1) return nullptr;
    if (GetFileAttributesW(marca().c_str()) != INVALID_FILE_ATTRIBUTES) return desligar("na ultima vez o jogo fechou antes de o motor se firmar"), nullptr;
    const HMODULE dll = LoadLibraryW((pasta_arcspot() + L"arcspot_motor.dll").c_str());
    const auto criar = dll ? reinterpret_cast<IDirect3D9*(WINAPI*)(UINT)>(reinterpret_cast<void*>(GetProcAddress(dll, "Direct3DCreate9"))) : nullptr;
    if (!criar) return desligar("a arcspot\\arcspot_motor.dll nao abriu"), nullptr;
    gravar(marca(), "O motor proprio esta abrindo. Este arquivo some sozinho.\r\n", false);
    nosso_ = criar(D3D_SDK_VERSION);
    if (!nosso_) return desligar("o motor nao abriu (o motivo esta no motor.log)"), nullptr;
    de_sempre->AddRef();
    de_sempre_ = de_sempre;
    nosso_->AddRef();
    registrar("motor proprio: LIGADO, no lugar do Direct3D");
    return nosso_;
}

HRESULT MotorProprio::criou(HRESULT hr, UINT placa, D3DDEVTYPE tipo, HWND janela, DWORD flags, D3DPRESENT_PARAMETERS* pp, const D3DPRESENT_PARAMETERS& pedido,
                            IDirect3DDevice9** saida) {
    if (SUCCEEDED(hr) && saida && *saida) {
        device_ = *saida;
        acordar(de_sempre_);
        return hr;
    }
    desligar("o CreateDevice dele falhou; o jogo segue pelo caminho de sempre");
    if (pp) *pp = pedido;
    return de_sempre_->CreateDevice(placa, tipo, janela, flags, pp, saida);
}

void MotorProprio::entregou(const void* device, HRESULT hr) {
    if (!device_ || device != device_) return;
    if (SUCCEEDED(hr)) {
        if (++quadros_ == kQuadrosParaConfiar) {
            DeleteFileW(marca().c_str());
            registrar("motor proprio: 600 quadros entregues sem parar");
        }
        return;
    }
    if (hr != D3DERR_DRIVERINTERNALERROR) return;
    device_ = nullptr;
    desligar("ele parou (o motivo esta no motor.log)");
    MessageBoxW(nullptr,
                L"O motor próprio do ARCSPOT parou, e o jogo ficou sem imagem.\n\nEle já foi desligado: na próxima vez o jogo abre do jeito de sempre. "
                L"O motivo está no arquivo arcspot\\motor.log.\n\nO jogo vai fechar agora.",
                L"ARCSPOT", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
    TerminateProcess(GetCurrentProcess(), 1);
}

}  // namespace arc
