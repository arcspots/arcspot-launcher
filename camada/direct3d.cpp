#include "direct3d.h"

#include <algorithm>
#include <map>
#include <string>

#include "arquivos.h"
#include "capa.h"
#include "captura.h"
#include "escala.h"
#include "funcoes_d3d9.h"
#include "motor_proprio.h"
#include "quadro.h"
#include "raio_x.h"
#include "reflexo.h"
#include "sombras.h"

namespace arc {

Create9_t g_create9 = nullptr;
Create9Ex_t g_create9ex = nullptr;

namespace {

// Posições na tabela de funções, na ordem em que a Microsoft declara em d3d9.h.
enum : int {
    kQueryInterface = 0,  // igual em todos
    kD3D_CreateDevice = 16,
    kD3D_CreateDeviceEx = 20,
    kD3D_total = 22,
    kDevice_TestCooperativeLevel = posicao_de("TestCooperativeLevel"),
    kDevice_GetSwapChain = posicao_de("GetSwapChain"),
    kDevice_GetBackBuffer = posicao_de("GetBackBuffer"),
    kDevice_GetDisplayMode = posicao_de("GetDisplayMode"),
    kDevice_Reset = posicao_de("Reset"),
    kDevice_Present = posicao_de("Present"),
    kDevice_PresentEx = posicao_de("PresentEx"),
    kDevice_total = kFuncoesDoDevice,
    kSwap_Present = 3,
    kSwap_GetBackBuffer = 5,
    kSwap_GetDisplayMode = 7,
    kSwap_GetDevice = 8,
    kSwap_GetPresentParameters = 9,
    kSwap_total = 13,
};

// ---------------------------------------------------------------- o quadro pronto

template <class Chamar>
HRESULT apresentar(IDirect3DDevice9* d, IDirect3DSurface9* tela, Chamar chamar) {
    static bool primeiro = true;
    if (primeiro) registrar("primeiro quadro: vou desenhar");
    antes_de_apresentar(d, tela);
    if (tela) tela->Release();
    if (primeiro) registrar("primeiro quadro: desenhei, vou entregar");
    const double entrou = agora_ms();
    const HRESULT hr = chamar();
    depois_de_apresentar(hr, entrou, agora_ms());
    motor_proprio().entregou(d, hr);
    if (primeiro) registrar("primeiro quadro: entregue");
    primeiro = false;
    return hr;
}

IDirect3DSurface9* tela_do(IDirect3DDevice9* d) {
    IDirect3DSurface9* s = nullptr;
    return SUCCEEDED(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &s)) ? s : nullptr;
}

HRESULT STDMETHODCALLTYPE nosso_QueryInterface(Capa* eu, REFIID qual, void** saida) {
    const HRESULT hr = dentro<IUnknown>(eu)->QueryInterface(qual, saida);
    // Se ele respondeu com ele mesmo, continua valendo a capa.
    if (SUCCEEDED(hr) && saida && *saida == eu->verdadeiro) *saida = eu;
    return hr;
}

// Com a escala, os retângulos do jogo falam da tela de mentira; a de verdade vai inteira.
template <class R>
void sem_retangulos(const void* device, R& de, R& para) {
    if (!escala().ativa_em(device) || (!de && !para)) return;
    static bool avisou = false;
    if (!avisou) registrar("escala: o jogo pediu um pedaco da tela no Present; vai a tela inteira");
    avisou = true;
    de = para = nullptr;
}

HRESULT STDMETHODCALLTYPE nosso_Present(Capa* eu, const RECT* de, const RECT* para, HWND janela, const RGNDATA* area) {
    auto* d = dentro<IDirect3DDevice9>(eu);
    sem_retangulos(d, de, para);
    return apresentar(d, tela_do(d), [&] { return d->Present(de, para, janela, area); });
}

HRESULT STDMETHODCALLTYPE nosso_PresentEx(Capa* eu, const RECT* de, const RECT* para, HWND janela, const RGNDATA* area,
                                          DWORD flags) {
    auto* d = dentro<IDirect3DDevice9Ex>(eu);
    sem_retangulos(d, de, para);
    return apresentar(d, tela_do(d), [&] { return d->PresentEx(de, para, janela, area, flags); });
}

HRESULT STDMETHODCALLTYPE nosso_SwapPresent(Capa* eu, const RECT* de, const RECT* para, HWND janela, const RGNDATA* area,
                                            DWORD flags) {
    auto* s = dentro<IDirect3DSwapChain9>(eu);
    IDirect3DDevice9* d = nullptr;
    if (FAILED(s->GetDevice(&d)) || !d) return s->Present(de, para, janela, area, flags);
    sem_retangulos(d, de, para);
    IDirect3DSurface9* tela = nullptr;
    if (FAILED(s->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &tela))) tela = nullptr;
    const HRESULT hr = apresentar(d, tela, [&] { return s->Present(de, para, janela, area, flags); });
    d->Release();
    return hr;
}

// Quem está por trás do device? O FusionFix pode colocar Vulkan ou DirectX 12 no lugar do 9.
// Olha uma função que nenhum mod costuma trocar; o Present de outro mod daria a resposta errada.
std::string descobrir_api(void* device, std::string& onde) {
    HMODULE dono = nullptr;
    wchar_t nome[1024] = L"";
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>((*static_cast<void***>(device))[kDevice_TestCooperativeLevel]), &dono)) {
        return "?";
    }
    const DWORD n = GetModuleFileNameW(dono, nome, 1024);
    const std::wstring caminho(nome, n < 1024 ? n : 0);
    onde = estreito(caminho);
    registrar("quem desenha: " + onde);
    std::string arquivo = estreito(caminho.substr(caminho.find_last_of(L"\\/") + 1));
    for (char& c : arquivo) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    if (arquivo == "d3d9.dll") return GetModuleHandleW(L"d3d9on12.dll") ? "DirectX 12 (9on12)" : "DirectX 9";
    if (arquivo == "arcspot_motor.dll") return "ARCSPOT";
    return arquivo == "vulkan.dll" ? "Vulkan" : arquivo;
}

std::string modo(const D3DPRESENT_PARAMETERS* pp) {
    if (!pp) return "?";
    return formatar("%ux%u, %s, vsync %s", pp->BackBufferWidth, pp->BackBufferHeight, pp->Windowed ? "janela" : "tela cheia",
                    pp->PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE ? "desligado" : "ligado");
}

HRESULT STDMETHODCALLTYPE nosso_GetDevice(Capa* eu, IDirect3DDevice9** saida);

// ---------------------------------------------------------------- a escala, vista pelo jogo

// Com a escala, a tela que o jogo recebe é a de mentira, no tamanho que ele pediu.
HRESULT entregar_tela_de_mentira(IDirect3DSurface9** saida) {
    if (!saida) return D3DERR_INVALIDCALL;
    *saida = escala().superficie();
    (*saida)->AddRef();
    return D3D_OK;
}

void modo_pedido(D3DDISPLAYMODE* modo) {
    modo->Width = escala().largura();
    modo->Height = escala().altura();
}

HRESULT STDMETHODCALLTYPE nosso_GetBackBuffer(Capa* eu, UINT troca, UINT qual, D3DBACKBUFFER_TYPE tipo, IDirect3DSurface9** saida) {
    auto* d = dentro<IDirect3DDevice9>(eu);
    if (troca == 0 && escala().ativa_em(d)) return entregar_tela_de_mentira(saida);
    return d->GetBackBuffer(troca, qual, tipo, saida);
}

HRESULT STDMETHODCALLTYPE nosso_GetDisplayMode(Capa* eu, UINT troca, D3DDISPLAYMODE* modo) {
    auto* d = dentro<IDirect3DDevice9>(eu);
    const HRESULT hr = d->GetDisplayMode(troca, modo);
    if (SUCCEEDED(hr) && modo && troca == 0 && escala().ativa_em(d)) modo_pedido(modo);
    return hr;
}

HRESULT STDMETHODCALLTYPE nosso_SwapGetBackBuffer(Capa* eu, UINT qual, D3DBACKBUFFER_TYPE tipo, IDirect3DSurface9** saida) {
    auto* s = dentro<IDirect3DSwapChain9>(eu);
    if (escala().e_a_troca(s)) return entregar_tela_de_mentira(saida);
    return s->GetBackBuffer(qual, tipo, saida);
}

HRESULT STDMETHODCALLTYPE nosso_SwapGetDisplayMode(Capa* eu, D3DDISPLAYMODE* modo) {
    auto* s = dentro<IDirect3DSwapChain9>(eu);
    const HRESULT hr = s->GetDisplayMode(modo);
    if (SUCCEEDED(hr) && modo && escala().e_a_troca(s)) modo_pedido(modo);
    return hr;
}

HRESULT STDMETHODCALLTYPE nosso_SwapGetPresentParameters(Capa* eu, D3DPRESENT_PARAMETERS* pp) {
    auto* s = dentro<IDirect3DSwapChain9>(eu);
    const HRESULT hr = s->GetPresentParameters(pp);
    if (SUCCEEDED(hr) && escala().e_a_troca(s)) escala().devolver_pedido(pp);
    return hr;
}

void** tabela_da_swap() {
    static void** const t = fazer_tabela(kSwap_total, {
        {kQueryInterface, reinterpret_cast<void*>(&nosso_QueryInterface)},
        {kSwap_Present, reinterpret_cast<void*>(&nosso_SwapPresent)},
        {kSwap_GetBackBuffer, reinterpret_cast<void*>(&nosso_SwapGetBackBuffer)},
        {kSwap_GetDisplayMode, reinterpret_cast<void*>(&nosso_SwapGetDisplayMode)},
        {kSwap_GetDevice, reinterpret_cast<void*>(&nosso_GetDevice)},
        {kSwap_GetPresentParameters, reinterpret_cast<void*>(&nosso_SwapGetPresentParameters)},
    });
    return t;
}

HRESULT STDMETHODCALLTYPE nosso_GetSwapChain(Capa* eu, UINT qual, IDirect3DSwapChain9** saida) {
    const HRESULT hr = dentro<IDirect3DDevice9>(eu)->GetSwapChain(qual, saida);
    if (SUCCEEDED(hr) && saida) *saida = vestir_como(*saida, tabela_da_swap());
    return hr;
}

// Troca de resolução ou volta do alt+tab.
HRESULT STDMETHODCALLTYPE nosso_Reset(Capa* eu, D3DPRESENT_PARAMETERS* pp) {
    registrar("Reset pedido");
    auto* d = dentro<IDirect3DDevice9>(eu);
    antes_do_reset();
    escala().soltar();  // a tela de mentira também prenderia o Reset
    const D3DPRESENT_PARAMETERS pedido = pp ? *pp : D3DPRESENT_PARAMETERS{};
    const bool ampliar = escala().preparar(pp, 0);
    HRESULT hr = d->Reset(pp);
    if (ampliar) {
        if (FAILED(hr) || !escala().vestir(d)) {
            escala().desistir(FAILED(hr) ? "o Reset no tamanho do monitor falhou" : "a tela de mentira falhou");
            *pp = pedido;
            hr = d->Reset(pp);
        } else {
            escala().devolver_pedido(pp);
        }
    }
    registrar(formatar("Reset: %#lx, ", static_cast<unsigned long>(hr)) + modo(pp));
    return hr;
}

const std::vector<Nossa>& nossas_do_device() {
    static const std::vector<Nossa> lista = {
        {kQueryInterface, reinterpret_cast<void*>(&nosso_QueryInterface)},
        {kDevice_GetSwapChain, reinterpret_cast<void*>(&nosso_GetSwapChain)},
        {kDevice_GetBackBuffer, reinterpret_cast<void*>(&nosso_GetBackBuffer)},
        {kDevice_GetDisplayMode, reinterpret_cast<void*>(&nosso_GetDisplayMode)},
        {kDevice_Reset, reinterpret_cast<void*>(&nosso_Reset)},
        {kDevice_Present, reinterpret_cast<void*>(&nosso_Present)},
        {kDevice_PresentEx, reinterpret_cast<void*>(&nosso_PresentEx)},
    };
    return lista;
}

void** tabela_do_device() {
    static void** const t = fazer_tabela(kDevice_total, nossas_do_device());
    return t;
}

// A mesma, só que contando cada chamada e com relógio nas funções mais usadas.
void** tabela_do_raio_x() {
    static void** const t = [] {
        std::vector<Nossa> todas = funcoes_cronometradas();
        todas.insert(todas.end(), nossas_do_device().begin(), nossas_do_device().end());
        return fazer_tabela(kDevice_total, todas, g_contadores.vezes);
    }();
    return t;
}

// A que pula o reflexo da água, sozinha ou por cima da do raio-x.
void** tabela_do_reflexo(bool com_raio_x) {
    const auto fazer = [](bool contando) {
        std::vector<Nossa> todas = contando ? funcoes_cronometradas() : std::vector<Nossa>();
        todas.insert(todas.end(), funcoes_do_reflexo().begin(), funcoes_do_reflexo().end());
        todas.insert(todas.end(), nossas_do_device().begin(), nossas_do_device().end());
        return fazer_tabela(kDevice_total, todas, contando ? g_contadores.vezes : nullptr);
    };
    static void** const sozinha = fazer(false);
    static void** const contando = fazer(true);
    return com_raio_x ? contando : sozinha;
}

// A que pula as sombras fora do mapa: uma cópia da que estiver embaixo, com as nossas funções por cima.
void** tabela_das_sombras(void** embaixo) {
    static std::map<void**, void**> feitas;  // são quatro no máximo, e nunca apagadas: alguém pode estar no meio de uma
    void**& t = feitas[embaixo];
    if (!t) {
        t = new void*[kDevice_total];
        std::copy(embaixo, embaixo + kDevice_total, t);
        for (const Nossa& n : funcoes_das_sombras()) t[n.posicao] = n.funcao;
    }
    return t;
}

bool g_raio_x_ligado = false, g_reflexo_ligado = false, g_sombras_ligadas = false, g_captura_ligada = false;

// A de gravar um quadro. As funções que ela não grava são contadas, para o relatório dizer.
void** tabela_da_captura() {
    static void** const t = [] {
        std::vector<Nossa> todas = funcoes_da_captura();
        todas.insert(todas.end(), nossas_do_device().begin(), nossas_do_device().end());
        return fazer_tabela(kDevice_total, todas, g_passaram_direto);
    }();
    return t;
}

// A tabela que vale agora, pelo que está ligado. Falso se faltou memória para ela.
bool usar_tabela(bool captura, bool raio, bool reflexo_da_agua, bool sombras_de_fora) {
    void** nova = nullptr;
    if (captura) nova = tabela_da_captura();
    else if (reflexo_da_agua) nova = tabela_do_reflexo(raio);
    else if (raio) nova = tabela_do_raio_x();
    if (!nova && (captura || reflexo_da_agua || raio)) return false;
    if (sombras_de_fora && !captura) {
        void** const embaixo = nova ? nova : tabela_do_device();
        if (!embaixo) return false;
        g_embaixo_das_sombras.store(embaixo, std::memory_order_release);
        nova = tabela_das_sombras(embaixo);
    }
    g_captura_ligada = captura;
    g_raio_x_ligado = raio;
    g_reflexo_ligado = reflexo_da_agua;
    g_sombras_ligadas = sombras_de_fora;
    g_reflexo_com_raio_x.store(raio, std::memory_order_relaxed);
    reflexo().pausar(captura);
    sombras().pausar(captura);
    trocar_tabelas(tabela_do_device(), nova);
    return true;
}

HRESULT STDMETHODCALLTYPE nosso_GetDevice(Capa* eu, IDirect3DDevice9** saida) {
    const HRESULT hr = dentro<IDirect3DSwapChain9>(eu)->GetDevice(saida);
    if (SUCCEEDED(hr) && saida) *saida = vestir_como(*saida, tabela_do_device());
    return hr;
}

template <class T>
void receber_device(HRESULT hr, T** saida, const D3DPRESENT_PARAMETERS* pp, DWORD flags) {
    if (FAILED(hr) || !saida || !*saida) {
        registrar(formatar("CreateDevice falhou: %#lx", static_cast<unsigned long>(hr)));
        return;
    }
    std::string onde;
    const std::string api = descobrir_api(*saida, onde);
    if (api != "?") anotar_api(api, onde);
    T* const verdadeiro = *saida;
    *saida = vestir_como(verdadeiro, tabela_do_device());
    usar_tabela(g_captura_ligada, g_raio_x_ligado, g_reflexo_ligado, g_sombras_ligadas);
    registrar("device criado: " + modo(pp) + formatar(", flags %#lx, api %s%s", flags, api.c_str(),
                                                      *saida != verdadeiro ? "" : " (ERRO: sem memoria para a capa)"));
}

HRESULT STDMETHODCALLTYPE nosso_CreateDevice(Capa* eu, UINT placa, D3DDEVTYPE tipo, HWND janela, DWORD flags,
                                             D3DPRESENT_PARAMETERS* pp, IDirect3DDevice9** saida) {
    registrar("CreateDevice: " + modo(pp));
    auto* d3d = dentro<IDirect3D9>(eu);
    escala().soltar(false);  // a de um device anterior, sem chamar o device antigo
    escala().novo_device();
    const D3DPRESENT_PARAMETERS pedido = pp ? *pp : D3DPRESENT_PARAMETERS{};
    const bool ampliar = escala().preparar(pp, placa);
    HRESULT hr = d3d->CreateDevice(placa, tipo, janela, flags, pp, saida);
    if (ampliar) {
        if (FAILED(hr) || !saida || !*saida || !escala().vestir(*saida)) {
            escala().desistir(FAILED(hr) ? "o CreateDevice no tamanho do monitor falhou" : "a tela de mentira falhou");
            if (SUCCEEDED(hr) && saida && *saida) (*saida)->Release();
            *pp = pedido;
            hr = d3d->CreateDevice(placa, tipo, janela, flags, pp, saida);
        } else {
            escala().devolver_pedido(pp);
        }
    }
    if (motor_proprio().e_o(d3d)) hr = motor_proprio().criou(hr, placa, tipo, janela, flags, pp, pedido, saida);
    receber_device(hr, saida, pp, flags);
    return hr;
}

HRESULT STDMETHODCALLTYPE nosso_CreateDeviceEx(Capa* eu, UINT placa, D3DDEVTYPE tipo, HWND janela, DWORD flags,
                                               D3DPRESENT_PARAMETERS* pp, D3DDISPLAYMODEEX* tela, IDirect3DDevice9Ex** saida) {
    registrar("CreateDeviceEx: " + modo(pp));
    const HRESULT hr = dentro<IDirect3D9Ex>(eu)->CreateDeviceEx(placa, tipo, janela, flags, pp, tela, saida);
    receber_device(hr, saida, pp, flags);
    return hr;
}

const std::vector<Nossa>& nossas_do_d3d() {
    static const std::vector<Nossa> lista = {
        {kQueryInterface, reinterpret_cast<void*>(&nosso_QueryInterface)},
        {kD3D_CreateDevice, reinterpret_cast<void*>(&nosso_CreateDevice)},
        {kD3D_CreateDeviceEx, reinterpret_cast<void*>(&nosso_CreateDeviceEx)},
    };
    return lista;
}

void** tabela_do_d3d() {
    static void** const t = fazer_tabela(kD3D_total, nossas_do_d3d());
    return t;
}

// Com o motor próprio, quem conta ao jogo o nome da placa e os modos do monitor é o Direct3D de sempre: assim o
// jogo não acha que a placa mudou, e guarda as opções de vídeo.
void** tabela_do_d3d_do_motor() {
    static void** const t = [] {
        std::vector<Nossa> todas = nossas_do_d3d();
        todas.insert(todas.end(), motor_proprio().perguntas_sobre_a_placa().begin(), motor_proprio().perguntas_sobre_a_placa().end());
        return fazer_tabela(kD3D_total, todas);
    }();
    return t;
}

}  // namespace

bool ligar_raio_x(bool ligado) {
    if (!usar_tabela(g_captura_ligada, ligado, g_reflexo_ligado, g_sombras_ligadas)) {
        registrar("ERRO: sem memoria para o raio-x");
        return false;
    }
    registrar(ligado ? "raio-x ligado" : "raio-x desligado");
    return true;
}

bool ligar_reflexo(bool ligado) {
    if (!usar_tabela(g_captura_ligada, g_raio_x_ligado, ligado, g_sombras_ligadas)) {
        registrar("ERRO: sem memoria para pular o reflexo");
        return false;
    }
    reflexo().ligar(ligado);
    registrar(ligado ? "pular reflexo: ligado" : "pular reflexo: desligado");
    return true;
}

bool ligar_sombras(bool ligado) {
    if (!usar_tabela(g_captura_ligada, g_raio_x_ligado, g_reflexo_ligado, ligado)) {
        registrar("ERRO: sem memoria para pular as sombras");
        return false;
    }
    sombras().ligar(ligado);
    registrar(ligado ? "pular sombras: ligado" : "pular sombras: desligado");
    return true;
}

bool ligar_captura(bool ligada) {
    if (usar_tabela(ligada, g_raio_x_ligado, g_reflexo_ligado, g_sombras_ligadas)) return true;
    registrar("ERRO: sem memoria para gravar o quadro");
    return false;
}

// O modo da área de trabalho, antes de o jogo trocar qualquer coisa: é o tamanho que a escala usa.
void conhecer_monitor(IDirect3D9* d3d) {
    D3DDISPLAYMODE m = {};
    if (d3d && SUCCEEDED(d3d->GetAdapterDisplayMode(0, &m))) escala().conhecer_monitor({m.Width, m.Height, m.RefreshRate});
}

IDirect3D9* WINAPI nosso_Create9(UINT versao) {
    IDirect3D9* d3d = g_create9(versao);
    registrar(d3d ? "Direct3DCreate9: ok" : "ERRO: Direct3DCreate9 falhou");
    conhecer_monitor(d3d);
    if (IDirect3D9* const motor = motor_proprio().abrir(d3d)) {
        d3d->Release();  // o motor guardou uma referência dele
        return vestir_como(motor, tabela_do_d3d_do_motor());
    }
    return vestir_como(d3d, tabela_do_d3d());
}

HRESULT WINAPI nosso_Create9Ex(UINT versao, IDirect3D9Ex** saida) {
    const HRESULT hr = g_create9ex(versao, saida);
    if (SUCCEEDED(hr) && saida) conhecer_monitor(*saida);
    if (SUCCEEDED(hr) && saida) *saida = vestir_como(*saida, tabela_do_d3d());
    registrar(formatar("Direct3DCreate9Ex: %#lx", static_cast<unsigned long>(hr)));
    return hr;
}

}  // namespace arc
