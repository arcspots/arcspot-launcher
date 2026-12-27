// Um "jogo" pequeno que usa o Direct3D 9 de verdade, para testar a gravação e a repetição de um
// quadro sem o GTA IV. A cena junta o que costuma dar errado: alvos que passam de um quadro para o
// outro, sombras em R32F, dois alvos juntos, buffers reescritos no meio do quadro, instâncias,
// texturas comprimidas que moram só na placa, cubo, volume e desenhos sem buffer.
#include <windows.h>
#include <d3d9.h>
#include <d3dcommon.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#define EXIGE(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                            \
        }                                                            \
    } while (0)
#define OK(c) EXIGE(SUCCEEDED(c))

namespace {

constexpr UINT kL = 640, kA = 480, kSombra = 256;
IDirect3DDevice9* d;

struct V {
    float x, y, z, u, v;
    DWORD cor;
};
constexpr DWORD kFvf = D3DFVF_XYZ | D3DFVF_TEX1 | D3DFVF_DIFFUSE;

template <class S>
S* shader(const char* fonte) {
    using Montar = HRESULT(WINAPI*)(const void*, SIZE_T, const char*, const void*, void*, UINT, ID3DBlob**, ID3DBlob**);
    static const auto montar = reinterpret_cast<Montar>(reinterpret_cast<void*>(GetProcAddress(LoadLibraryA("d3dcompiler_47.dll"), "D3DAssemble")));
    EXIGE(montar);
    ID3DBlob *codigo = nullptr, *erros = nullptr;
    if (FAILED(montar(fonte, std::strlen(fonte), nullptr, nullptr, nullptr, 0, &codigo, &erros))) {
        std::printf("%s\n", erros ? static_cast<char*>(erros->GetBufferPointer()) : "?");
        EXIGE(!"shader");
    }
    S* s = nullptr;
    const auto* c = static_cast<const DWORD*>(codigo->GetBufferPointer());
    if constexpr (std::is_same_v<S, IDirect3DVertexShader9>) OK(d->CreateVertexShader(c, &s));
    else OK(d->CreatePixelShader(c, &s));
    codigo->Release();
    return s;
}

DWORD ruido(DWORD& s) { return s = s * 1664525u + 1013904223u; }  // sempre os mesmos números

template <class T>
void encher(T* t, UINT nivel, UINT linhas, UINT por_linha, DWORD semente) {
    D3DLOCKED_RECT r;
    OK(t->LockRect(nivel, &r, nullptr, 0));
    for (UINT y = 0; y < linhas; ++y) {
        for (UINT x = 0; x < por_linha; ++x) static_cast<BYTE*>(r.pBits)[y * static_cast<UINT>(r.Pitch) + x] = static_cast<BYTE>(ruido(semente) >> 24);
    }
    OK(t->UnlockRect(nivel));
}

void tecla(BYTE k) {
    keybd_event(k, 0, 0, 0);
}
void solta(BYTE k) { keybd_event(k, 0, KEYEVENTF_KEYUP, 0); }

}  // namespace

int main(int n_args, char**) {
    const bool sem_gravar = n_args > 1;  // para comparar: gravar não pode mudar nada no jogo
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    EXIGE(LoadLibraryA("z_arcspot.asi"));  // como o FusionFix faz com os plugins
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    EXIGE(d3d);
    HWND janela = CreateWindowA("STATIC", "jogo", WS_POPUP | WS_VISIBLE, 0, 0, kL, kA, nullptr, nullptr, nullptr, nullptr);
    SetForegroundWindow(janela);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = kL;
    pp.BackBufferHeight = kA;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.Windowed = TRUE;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    OK(d3d->CreateDevice(0, D3DDEVTYPE_HAL, janela, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &d));

    // ---- alvos
    IDirect3DTexture9 *sombra, *cor, *extra, *historia;
    OK(d->CreateTexture(kSombra, kSombra, 1, D3DUSAGE_RENDERTARGET, D3DFMT_R32F, D3DPOOL_DEFAULT, &sombra, nullptr));
    OK(d->CreateTexture(kL, kA, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &cor, nullptr));
    OK(d->CreateTexture(kL, kA, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &extra, nullptr));
    OK(d->CreateTexture(kL, kA, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A16B16G16R16F, D3DPOOL_DEFAULT, &historia, nullptr));
    IDirect3DSurface9 *s_sombra, *s_cor, *s_extra, *s_historia, *tela, *z_sombra, *z;
    OK(sombra->GetSurfaceLevel(0, &s_sombra));
    OK(cor->GetSurfaceLevel(0, &s_cor));
    OK(extra->GetSurfaceLevel(0, &s_extra));
    OK(historia->GetSurfaceLevel(0, &s_historia));
    OK(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &tela));
    OK(d->CreateDepthStencilSurface(kSombra, kSombra, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &z_sombra, nullptr));
    OK(d->CreateDepthStencilSurface(kL, kA, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &z, nullptr));
    OK(d->ColorFill(s_historia, nullptr, 0xFF204060));

    // ---- texturas: comprimida comum, comprimida só na placa (com mips), cinza, cubo e volume
    IDirect3DTexture9 *dxt1, *dxt5, *cinza, *modelo;
    OK(d->CreateTexture(64, 64, 0, 0, D3DFMT_DXT1, D3DPOOL_MANAGED, &dxt1, nullptr));
    for (UINT n = 0; n < dxt1->GetLevelCount(); ++n) {
        const UINT b = ((64u >> n) + 3) / 4;
        encher(dxt1, n, b ? b : 1, (b ? b : 1) * 8, 11 + n);
    }
    OK(d->CreateTexture(32, 32, 0, 0, D3DFMT_DXT5, D3DPOOL_SYSTEMMEM, &modelo, nullptr));
    for (UINT n = 0; n < modelo->GetLevelCount(); ++n) {
        const UINT b = ((32u >> n) + 3) / 4;
        encher(modelo, n, b ? b : 1, (b ? b : 1) * 16, 77 + n);
    }
    OK(d->CreateTexture(32, 32, 0, 0, D3DFMT_DXT5, D3DPOOL_DEFAULT, &dxt5, nullptr));
    OK(d->UpdateTexture(modelo, dxt5));
    OK(d->CreateTexture(16, 16, 1, 0, D3DFMT_L8, D3DPOOL_MANAGED, &cinza, nullptr));
    encher(cinza, 0, 16, 16, 5);
    IDirect3DCubeTexture9* cubo;
    OK(d->CreateCubeTexture(16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &cubo, nullptr));
    for (int f = 0; f < 6; ++f) {
        D3DLOCKED_RECT r;
        OK(cubo->LockRect(static_cast<D3DCUBEMAP_FACES>(f), 0, &r, nullptr, 0));
        for (int i = 0; i < 256; ++i) static_cast<DWORD*>(r.pBits)[i] = 0xFF000000u | 0x203040u * static_cast<DWORD>(f + 1) | static_cast<DWORD>(i);
        OK(cubo->UnlockRect(static_cast<D3DCUBEMAP_FACES>(f), 0));
    }
    IDirect3DVolumeTexture9* volume;
    OK(d->CreateVolumeTexture(8, 8, 8, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &volume, nullptr));
    D3DLOCKED_BOX caixa;
    OK(volume->LockBox(0, &caixa, nullptr, 0));
    for (int zz = 0; zz < 8; ++zz)
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
                reinterpret_cast<DWORD*>(static_cast<BYTE*>(caixa.pBits) + zz * caixa.SlicePitch + y * caixa.RowPitch)[x] =
                    D3DCOLOR_ARGB(255, x * 36, y * 36, zz * 36);
    OK(volume->UnlockBox(0));

    // ---- shaders e formatos de vértice
    auto* vs = shader<IDirect3DVertexShader9>(
        "vs_3_0\n dcl_position v0\n dcl_texcoord v1\n dcl_color v2\n dcl_position o0\n dcl_texcoord o1\n dcl_color o2\n"
        "def c20, 0, 1, 0, 0\n mov r0, v0\n mov r0.w, c20.y\n"
        "if b0\n add r0.xyz, r0, c4\n endif\n"
        "dp4 o0.x, r0, c0\n dp4 o0.y, r0, c1\n dp4 o0.z, r0, c2\n dp4 o0.w, r0, c3\n mov o1, v1\n mov o2, v2\n");
    auto* vs_inst = shader<IDirect3DVertexShader9>(
        "vs_3_0\n dcl_position v0\n dcl_texcoord v1\n dcl_texcoord1 v2\n dcl_position o0\n dcl_texcoord o1\n dcl_color o2\n"
        "def c20, 0.05, 1, 0.5, 0\n mul r0.xyz, v0, c20.x\n add r0.xyz, r0, v2\n mov r0.w, c20.y\n mov o0, r0\n mov o1, v1\n mov o2, v2\n");
    auto* ps_z = shader<IDirect3DPixelShader9>("ps_3_0\n dcl_texcoord v0\n dcl_color v1\n mul r0, v0.xyxy, v1.x\n mov oC0, r0.x\n");
    auto* ps_cor = shader<IDirect3DPixelShader9>(
        "ps_3_0\n dcl_texcoord v0\n dcl_color v1\n dcl_2d s0\n dcl_2d s1\n dcl_2d s2\n dcl_cube s3\n dcl_volume s4\n"
        "def c10, 0.5, 0.25, 0.125, 1\n texld r0, v0, s0\n texld r1, v0, s1\n texld r2, v0, s2\n mov r3.xyz, v0.xyxw\n mov r3.z, c10.x\n texld r4, r3, s3\n"
        "texld r5, r3, s4\n mul r0, r0, c10.x\n mad r0, r1, c10.y, r0\n mad r0, r2.x, c10.z, r0\n mad r0, r4, c10.z, r0\n mad r0, r5, c10.y, r0\n"
        "mul r0, r0, c0\n mov oC0, r0\n mul oC1, r0.zyxw, v1\n");
    auto* ps_junta = shader<IDirect3DPixelShader9>(
        "ps_3_0\n dcl_texcoord v0\n dcl_2d s0\n dcl_2d s1\n def c10, 0.3, 0.7, 0, 0\n texld r0, v0, s0\n texld r1, v0, s1\n mul r0, r0, c10.x\n mad oC0, r1, c10.y, r0\n");
    const D3DVERTEXELEMENT9 e[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0},
                                   {0, 20, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0}, D3DDECL_END()};
    const D3DVERTEXELEMENT9 ei[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0},
                                    {1, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_TEXCOORD, 1}, D3DDECL_END()};
    IDirect3DVertexDeclaration9 *formato, *formato_inst;
    OK(d->CreateVertexDeclaration(e, &formato));
    OK(d->CreateVertexDeclaration(ei, &formato_inst));

    // ---- buffers
    constexpr UINT kDinamicos = 256;  // vértices; o jogo escreve em fila e dá a volta no meio do quadro
    IDirect3DVertexBuffer9 *parado, *fila, *instancias;
    IDirect3DIndexBuffer9 *indices, *indices_fila;
    OK(d->CreateVertexBuffer(8 * sizeof(V), D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &parado, nullptr));
    V* v;
    OK(parado->Lock(0, 0, reinterpret_cast<void**>(&v), 0));
    for (int i = 0; i < 8; ++i) {
        v[i] = {i & 1 ? 1.f : -1.f, i & 2 ? 1.f : -1.f, i & 4 ? 1.f : -1.f, static_cast<float>(i & 1), static_cast<float>(i >> 1 & 1), 0xFF000000u | 0x1F3F7Fu * static_cast<DWORD>(i)};
    }
    OK(parado->Unlock());
    OK(d->CreateIndexBuffer(36 * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &indices, nullptr));
    WORD* w;
    OK(indices->Lock(0, 0, reinterpret_cast<void**>(&w), 0));
    const WORD lados[36] = {0, 1, 2, 2, 1, 3, 4, 6, 5, 5, 6, 7, 0, 4, 1, 1, 4, 5, 2, 3, 6, 6, 3, 7, 0, 2, 4, 4, 2, 6, 1, 5, 3, 3, 5, 7};
    std::memcpy(w, lados, sizeof lados);
    OK(indices->Unlock());
    OK(d->CreateVertexBuffer(kDinamicos * sizeof(V), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &fila, nullptr));
    OK(d->CreateIndexBuffer(6 * 2, D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &indices_fila, nullptr));
    OK(d->CreateVertexBuffer(20 * 12, D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &instancias, nullptr));
    float* f;
    OK(instancias->Lock(0, 0, reinterpret_cast<void**>(&f), 0));
    for (int i = 0; i < 20; ++i) f[i * 3] = -0.9f + 0.09f * static_cast<float>(i), f[i * 3 + 1] = 0.85f, f[i * 3 + 2] = 0.1f;
    OK(instancias->Unlock());

    const auto amostrar = [&](DWORD i, D3DTEXTUREFILTERTYPE q) {
        d->SetSamplerState(i, D3DSAMP_MINFILTER, q);
        d->SetSamplerState(i, D3DSAMP_MAGFILTER, q);
        d->SetSamplerState(i, D3DSAMP_MIPFILTER, q);
    };
    const auto camera = [&](float a, float x, float y, float escala) {
        const float c = std::cos(a) * escala, s = std::sin(a) * escala;
        const float m[16] = {c, 0, s, x, s * 0.4f, c, 0, y, s * 0.3f, 0, 0.2f, 0.5f, 0, 0, 0, 1};
        d->SetVertexShaderConstantF(0, m, 4);
    };
    const V cheia[4] = {{-1, 1, 0.5f, 0, 0, ~0u}, {1, 1, 0.5f, 1, 0, ~0u}, {-1, -1, 0.5f, 0, 1, ~0u}, {1, -1, 0.5f, 1, 1, ~0u}};

    // Como o texto do FusionFix: um bloco de estado muda os ajustes sem passar pelo device, e outro devolve.
    IDirect3DStateBlock9 *do_texto, *de_antes;
    OK(d->BeginStateBlock());
    d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE2X);
    d->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    d->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    d->SetTexture(0, cinza);
    d->SetFVF(kFvf);
    const D3DVIEWPORT9 canto_do_texto = {40, 40, 200, 100, 0, 1};
    d->SetViewport(&canto_do_texto);
    OK(d->EndStateBlock(&do_texto));
    OK(d->CreateStateBlock(D3DSBT_ALL, &de_antes));

    // F7 abre o menu, F6 sete vezes desce até GRAVAR QUADRO, F5 grava.
    std::vector<BYTE> roteiro = {VK_F7, VK_F6, VK_F6, VK_F6, VK_F6, VK_F6, VK_F6, VK_F6, VK_F5};
    if (sem_gravar) roteiro.clear();
    UINT fila_em = 0;
    for (int quadro = 0; quadro < 80; ++quadro) {
        const float t = static_cast<float>(quadro) * 0.07f;
        const size_t passo = static_cast<size_t>(quadro) / 4;
        if (passo >= 2 && passo - 2 < roteiro.size() && quadro % 4 == 0) tecla(roteiro[passo - 2]);
        if (passo >= 2 && passo - 2 < roteiro.size() && quadro % 4 == 2) solta(roteiro[passo - 2]);
        MSG m;
        while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageA(&m);

        OK(d->BeginScene());
        // Sombra: só um canto do alvo é limpo, então o resto vem do quadro anterior.
        d->SetRenderTarget(0, s_sombra);
        d->SetRenderTarget(1, nullptr);
        d->SetDepthStencilSurface(z_sombra);
        const D3DRECT canto = {0, 0, 200, 200};
        if (quadro) d->Clear(1, &canto, D3DCLEAR_TARGET, 0xFF000000, 1, 0);
        else d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFFFFFFFF, 1, 0);
        d->Clear(0, nullptr, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0);
        d->SetVertexDeclaration(formato);
        d->SetVertexShader(vs);
        d->SetPixelShader(ps_z);
        d->SetRenderState(D3DRS_ZENABLE, TRUE);
        d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        const BOOL desloca = TRUE, nao = FALSE;
        const float longe[4] = {0.2f, 0.1f, 0, 0};
        d->SetVertexShaderConstantB(0, &desloca, 1);
        d->SetVertexShaderConstantF(4, longe, 1);
        d->SetStreamSource(0, parado, 0, sizeof(V));
        d->SetIndices(indices);
        for (int i = 0; i < 6; ++i) {
            camera(t + static_cast<float>(i), static_cast<float>(i) * 0.25f - 0.6f, 0, 0.15f);
            d->SetRenderState(D3DRS_ZENABLE, TRUE);  // repetido à toa, como o jogo faz
            d->SetStreamSource(0, parado, 0, sizeof(V));
            OK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 8, 0, 12));
        }
        // Cena: dois alvos.
        d->SetRenderTarget(0, s_cor);
        d->SetRenderTarget(1, s_extra);
        d->SetDepthStencilSurface(z);
        d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF405060, 1, 0);
        d->SetPixelShader(ps_cor);
        d->SetTexture(0, dxt1);
        d->SetTexture(1, dxt5);
        d->SetTexture(2, cinza);
        d->SetTexture(3, cubo);
        d->SetTexture(4, volume);
        for (DWORD i = 0; i < 5; ++i) amostrar(i, i < 2 ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        const float tom[4] = {1.2f, 1.1f, 1, 1};
        d->SetPixelShaderConstantF(0, tom, 1);
        d->SetVertexShaderConstantB(0, &nao, 1);
        for (int i = 0; i < 12; ++i) {
            camera(t * 1.3f + static_cast<float>(i), static_cast<float>(i % 4) * 0.45f - 0.7f, static_cast<float>(i / 4) * 0.5f - 0.5f, 0.2f);
            OK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 8, 0, 12));
        }
        // O buffer em fila: cada desenho escreve o seu pedaço, e a fila dá a volta com desenhos já feitos.
        d->SetVertexShaderConstantF(0, std::vector<float>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}.data(), 4);
        d->SetIndices(indices_fila);
        d->SetStreamSource(0, fila, 0, sizeof(V));
        for (int i = 0; i < 100; ++i) {
            const bool volta = fila_em + 4 > kDinamicos;
            if (volta) fila_em = 0;
            OK(fila->Lock(fila_em * sizeof(V), 4 * sizeof(V), reinterpret_cast<void**>(&v), volta ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE));
            const float x = static_cast<float>(i % 25) * 0.075f - 0.93f + 0.02f * std::sin(t), y = -0.95f + static_cast<float>(i / 25) * 0.08f;
            for (int k = 0; k < 4; ++k) {
                v[k] = {x + (k & 1 ? 0.06f : 0), y + (k & 2 ? 0.06f : 0), 0.1f, static_cast<float>(k & 1), static_cast<float>(k >> 1), 0xFF000000u + 0x050301u * static_cast<DWORD>(i + quadro)};
            }
            OK(fila->Unlock());
            if (i % 50 == 0) {
                OK(indices_fila->Lock(0, 0, reinterpret_cast<void**>(&w), D3DLOCK_DISCARD));
                const WORD a[6] = {0, 1, 2, 2, 1, 3}, b[6] = {0, 1, 2, 0, 2, 3};  // na segunda metade, outra forma
                std::memcpy(w, i ? b : a, sizeof a);
                OK(indices_fila->Unlock());
            }
            OK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, static_cast<INT>(fila_em), 0, 4, 0, 2));
            fila_em += 4;
        }
        // Instâncias.
        d->SetVertexDeclaration(formato_inst);
        d->SetVertexShader(vs_inst);
        d->SetStreamSource(0, parado, 0, sizeof(V));
        d->SetStreamSourceFreq(0, D3DSTREAMSOURCE_INDEXEDDATA | 20u);
        d->SetStreamSource(1, instancias, 0, 12);
        d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1u);
        d->SetIndices(indices);
        OK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, 8, 0, 12));
        d->SetStreamSourceFreq(0, 1);
        d->SetStreamSourceFreq(1, 1);
        d->SetStreamSource(1, nullptr, 0, 0);
        // História: mistura por cima do que ficou do quadro anterior, sem limpar.
        d->SetRenderTarget(1, nullptr);
        d->SetRenderTarget(0, s_historia);
        d->SetDepthStencilSurface(nullptr);
        d->SetRenderState(D3DRS_ZENABLE, FALSE);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_BLENDFACTOR);
        d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVBLENDFACTOR);
        d->SetRenderState(D3DRS_BLENDFACTOR, 0x40404040);
        d->SetVertexDeclaration(formato);
        d->SetVertexShader(vs);
        d->SetPixelShader(ps_junta);
        d->SetTexture(0, cor);
        d->SetTexture(1, extra);
        amostrar(1, D3DTEXF_POINT);
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, cheia, sizeof(V)));
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        // Na tela: história e sombra, e um canto recortado com o desenho indexado sem buffer.
        d->SetRenderTarget(0, tela);
        d->SetTexture(0, sombra);
        amostrar(0, D3DTEXF_POINT);
        d->SetTexture(1, historia);
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, cheia, sizeof(V)));
        const RECT recorte = {500, 20, 620, 100};
        d->SetScissorRect(&recorte);
        d->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
        d->SetTexture(0, dxt5);
        const WORD tres[3] = {0, 1, 2};
        OK(d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 3, 1, tres, D3DFMT_INDEX16, cheia, sizeof(V)));
        d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        // Do jeito antigo, sem shader.
        d->SetVertexShader(nullptr);
        d->SetPixelShader(nullptr);
        d->SetFVF(kFvf);
        d->SetTexture(0, nullptr);
        d->SetTexture(1, nullptr);
        D3DMATRIX id = {};
        id._11 = id._22 = id._33 = id._44 = 1;
        id._41 = 0.1f * std::sin(t);
        d->SetTransform(D3DTS_WORLD, &id);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        struct {
            float x, y, z;
            DWORD cor;
            float u, v;
        } antigo[3] = {{0, 0, 0.5f, 0xFFFF8000, 0, 0}, {0.1f, 0, 0.5f, 0xFF00FF80, 0, 0}, {0, 0.1f, 0.5f, 0xFF8000FF, 0, 0}};
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, antigo, sizeof antigo[0]));
        OK(de_antes->Capture());
        OK(do_texto->Apply());
        d->SetTransform(D3DTS_WORLD, &id);
        antigo[1].x = antigo[2].y = 1.5f;
        antigo[1].u = antigo[2].v = 1;
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, antigo, sizeof antigo[0]));
        OK(de_antes->Apply());
        for (auto& p : antigo) p.x -= 0.4f;
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, antigo, sizeof antigo[0]));
        OK(d->EndScene());
        const RECT de = {0, 0, 200, 200}, para = {20, 360, 120, 460};
        OK(d->StretchRect(s_cor, &de, tela, &para, D3DTEXF_LINEAR));
        const HRESULT hr = d->Present(nullptr, nullptr, nullptr, nullptr);
        EXIGE(SUCCEEDED(hr));
    }
    // A história acumula todos os quadros: se gravar mexesse em algo, ela sairia diferente.
    IDirect3DSurface9* folha;
    D3DLOCKED_RECT r;
    OK(d->CreateOffscreenPlainSurface(kL, kA, D3DFMT_A16B16G16R16F, D3DPOOL_SYSTEMMEM, &folha, nullptr));
    OK(d->GetRenderTargetData(s_historia, folha));
    OK(folha->LockRect(&r, nullptr, D3DLOCK_READONLY));
    DWORD conta = 2166136261u;
    for (UINT y = 0; y < kA; ++y) {
        for (UINT x = 0; x < kL * 8; ++x) conta = (conta ^ static_cast<BYTE*>(r.pBits)[y * static_cast<UINT>(r.Pitch) + x]) * 16777619u;
    }
    std::printf("jogo: ok, historia %08lx\n", conta);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
}
