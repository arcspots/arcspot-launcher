// O que um jogo ao vivo faz e um quadro gravado não mostra: buffers e texturas que mudam no meio do quadro,
// leituras de volta, perguntas, Reset, várias threads e objetos soltos ainda em uso. Escreve um texto só de
// números; o mesmo programa roda com o DXVK e com o motor próprio, e os dois textos têm que ser iguais.
#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#define EXIGE(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c); \
            std::exit(1);                                              \
        }                                                              \
    } while (0)
#define OK(c) EXIGE(SUCCEEDED(c))

namespace {

constexpr UINT kL = 256;
IDirect3D9* d3d;
IDirect3DDevice9* d;
IDirect3DSurface9 *alvo, *folha;
bool g_guardar;  // as imagens também, para olhar uma diferença

struct V {
    float x, y, z, w;
    DWORD cor;
    float u, v;
};
constexpr DWORD kFvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;

void quadrado(V* v, float x, float y, float lado, DWORD cor, float z = 0.5f) {
    for (int i = 0; i < 6; ++i) {
        const int c[6] = {0, 1, 2, 2, 1, 3};
        const float a = static_cast<float>(c[i] & 1), b = static_cast<float>(c[i] >> 1);
        v[i] = {x + a * lado - 0.5f, y + b * lado - 0.5f, z, 1, cor, a, b};
    }
}
void ajustar() {
    d->SetRenderTarget(0, alvo);
    d->SetFVF(kFvf);
    d->SetRenderState(D3DRS_ZENABLE, FALSE);
    d->SetRenderState(D3DRS_LIGHTING, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
}
void so_cor() {
    d->SetTexture(0, nullptr);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG2);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG2);
}
void so_textura(IDirect3DBaseTexture9* t) {
    d->SetTexture(0, t);
    d->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    d->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
}
void um_quadrado(float x, float y, float lado, DWORD cor = ~0u) {
    V v[6];
    quadrado(v, x, y, lado, cor);
    OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(V)));
}
DWORD conta_da(IDirect3DSurface9* s, UINT l, UINT a) {
    D3DLOCKED_RECT r;
    OK(s->LockRect(&r, nullptr, D3DLOCK_READONLY));
    DWORD c = 2166136261u;
    for (UINT y = 0; y < a; ++y) {
        for (UINT x = 0; x < l; ++x) c = (c ^ (reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * static_cast<UINT>(r.Pitch))[x] & 0xFFFFFF)) * 16777619u;
    }
    OK(s->UnlockRect());
    return c;
}
// A imagem do alvo, num número, e alguns pontos dela.
void mostrar(const char* nome, std::vector<POINT> pontos = {}) {
    OK(d->GetRenderTargetData(alvo, folha));
    std::printf("%s: %08lx", nome, conta_da(folha, kL, kL));
    D3DLOCKED_RECT r;
    OK(folha->LockRect(&r, nullptr, D3DLOCK_READONLY));
    for (const POINT p : pontos) std::printf(" %06lx", reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + p.y * r.Pitch)[p.x] & 0xFFFFFF);
    if (FILE* f = g_guardar ? std::fopen((std::string(nome) + ".bin").c_str(), "wb") : nullptr) {
        for (UINT y = 0; y < kL; ++y) std::fwrite(static_cast<BYTE*>(r.pBits) + y * static_cast<UINT>(r.Pitch), 4, kL, f);
        std::fclose(f);
    }
    OK(folha->UnlockRect());
    std::printf("\n");
}
void limpar(DWORD cor = 0) { OK(d->Clear(0, nullptr, D3DCLEAR_TARGET, cor, 1, 0)); }

// Cada trava, com cada promessa, no meio do quadro: o desenho anterior tem que ver o valor antigo.
void buffers() {
    const struct {
        DWORD uso;
        D3DPOOL lugar;
        DWORD jeito;
    } casos[] = {{0, D3DPOOL_DEFAULT, 0}, {0, D3DPOOL_MANAGED, 0}, {D3DUSAGE_WRITEONLY, D3DPOOL_DEFAULT, 0}, {D3DUSAGE_DYNAMIC, D3DPOOL_DEFAULT, 0},
                 {D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DPOOL_DEFAULT, D3DLOCK_DISCARD}, {0, D3DPOOL_SYSTEMMEM, 0}};
    int n = 0;
    for (const auto& c : casos) {
        IDirect3DVertexBuffer9* b;
        OK(d->CreateVertexBuffer(12 * sizeof(V), c.uso, 0, c.lugar, &b, nullptr));
        limpar();
        so_cor();
        d->SetFVF(kFvf);
        OK(d->SetStreamSource(0, b, 0, sizeof(V)));
        for (int i = 0; i < 40; ++i) {
            V* v;
            OK(b->Lock(0, 6 * sizeof(V), reinterpret_cast<void**>(&v), c.jeito));
            quadrado(v, static_cast<float>(i % 8 * 32), static_cast<float>(i / 8 * 32), 24, 0xFF000000u + 0x060402u * static_cast<DWORD>(i + 1));
            OK(b->Unlock());
            OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2));
            if (i == 20 && !(c.jeito & D3DLOCK_DISCARD)) {  // só um pedaço: o resto fica
                OK(b->Lock(4 * sizeof(V), sizeof(V), reinterpret_cast<void**>(&v), 0));
                v->cor = 0xFFFFFFFF;
                v->x += 4;  // senão o Vulkan simulado junta os dois triângulos num retângulo, e erra a cor
                OK(b->Unlock());
                OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2));
            }
        }
        if (!(c.uso & D3DUSAGE_WRITEONLY)) {
            V* v;
            OK(b->Lock(0, 0, reinterpret_cast<void**>(&v), D3DLOCK_READONLY));
            std::printf("lido de volta: %08lx %d\n", v[0].cor, static_cast<int>(v[0].x));
            OK(b->Unlock());
        }
        std::printf("buffer solto ainda ligado: %lu\n", b->Release());
        OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, 0, 2));
        d->SetStreamSource(0, nullptr, 0, 0);
        char nome[32];
        std::snprintf(nome, sizeof nome, "buffer %d", n++);
        mostrar(nome);
    }
}

void texturas() {
    // Mudada entre dois desenhos, inteira e em parte.
    for (const D3DPOOL lugar : {D3DPOOL_MANAGED, D3DPOOL_DEFAULT}) {
        IDirect3DTexture9* t;
        OK(d->CreateTexture(16, 16, 1, lugar == D3DPOOL_DEFAULT ? D3DUSAGE_DYNAMIC : 0, D3DFMT_A8R8G8B8, lugar, &t, nullptr));
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
        d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        limpar();
        for (int i = 0; i < 16; ++i) {
            D3DLOCKED_RECT r;
            const RECT parte = {4, i / 2, 12, i / 2 + 2};
            OK(t->LockRect(0, &r, i % 4 ? &parte : nullptr, 0));
            for (int y = 0; y < (i % 4 ? 2 : 16); ++y) {
                for (int x = 0; x < (i % 4 ? 8 : 16); ++x) reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * r.Pitch)[x] = 0xFF000000u + static_cast<DWORD>(i * 0x0F0000 + y * 0x0F00 + x * 15);
            }
            OK(t->UnlockRect(0));
            so_textura(t);
            um_quadrado(static_cast<float>(i % 4 * 64), static_cast<float>(i / 4 * 64), 48);
        }
        t->Release();  // ainda ligada
        um_quadrado(0, 240, 16);
        d->SetTexture(0, nullptr);
        mostrar(lugar == D3DPOOL_MANAGED ? "textura managed" : "textura dynamic");
    }
    // Os níveis menores feitos sozinhos.
    IDirect3DTexture9* t;
    OK(d->CreateTexture(64, 64, 0, D3DUSAGE_AUTOGENMIPMAP, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr));
    std::printf("niveis: %lu\n", t->GetLevelCount());
    D3DLOCKED_RECT r;
    OK(t->LockRect(0, &r, nullptr, 0));
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * r.Pitch)[x] = x < 32 ? 0xFFFF0000 : 0xFF0000FF;
    }
    OK(t->UnlockRect(0));
    limpar();
    so_textura(t);
    d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
    um_quadrado(0, 0, 16);
    mostrar("niveis automaticos", {{2, 2}, {13, 2}});
    d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    d->SetTexture(0, nullptr);
    t->Release();
    // Comprimida, pela memória, em pedaços.
    IDirect3DTexture9 *cima, *c;
    OK(d->CreateTexture(32, 32, 0, 0, D3DFMT_DXT1, D3DPOOL_SYSTEMMEM, &cima, nullptr));
    OK(d->CreateTexture(32, 32, 0, 0, D3DFMT_DXT1, D3DPOOL_DEFAULT, &c, nullptr));
    for (UINT n = 0; n < cima->GetLevelCount(); ++n) {
        OK(cima->LockRect(n, &r, nullptr, 0));
        const int b = std::max(1, (32 >> n) / 4);
        for (int y = 0; y < b; ++y) {
            for (int x = 0; x < b; ++x) {
                const WORD cor = static_cast<WORD>((x * 4) << 11 | (y * 8) << 5 | static_cast<int>(n) * 5), bloco[4] = {cor, cor, 0, 0};
                std::memcpy(static_cast<BYTE*>(r.pBits) + y * r.Pitch + x * 8, bloco, 8);
            }
        }
        OK(cima->UnlockRect(n));
    }
    OK(d->UpdateTexture(cima, c));
    limpar();
    so_textura(c);
    um_quadrado(0, 0, 32);
    IDirect3DSurface9 *de, *para;
    OK(cima->GetSurfaceLevel(0, &de));
    OK(c->GetSurfaceLevel(0, &para));
    const RECT onde = {0, 0, 8, 8};
    const POINT la = {16, 12};
    OK(d->UpdateSurface(de, &onde, para, &la));
    um_quadrado(64, 0, 32);
    std::printf("contas da textura e da superficie: %lu %lu\n", para->AddRef(), para->Release());
    de->Release();
    para->Release();
    cima->Release();
    c->Release();
    mostrar("comprimida");
    d->SetTexture(0, nullptr);
}

void alvos() {
    // Desenhar numa textura, ler ela, copiar com escala, pintar e travar um alvo.
    IDirect3DTexture9* t;
    IDirect3DSurface9 *s, *trava;
    OK(d->CreateTexture(64, 64, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t, nullptr));
    OK(t->GetSurfaceLevel(0, &s));
    OK(d->CreateRenderTarget(32, 32, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, TRUE, &trava, nullptr));
    limpar();
    for (int i = 0; i < 8; ++i) {
        OK(d->SetRenderTarget(0, s));
        D3DVIEWPORT9 j;
        OK(d->GetViewport(&j));
        EXIGE(j.Width == 64 && j.Height == 64);
        limpar(0xFF000010u * static_cast<DWORD>(i));
        so_cor();
        um_quadrado(8, 8, static_cast<float>(i * 6), 0xFFC08040);
        OK(d->SetRenderTarget(0, alvo));
        so_textura(t);
        um_quadrado(static_cast<float>(i % 4 * 64), static_cast<float>(i / 4 * 64), 64);
        d->SetTexture(0, nullptr);
    }
    const RECT de = {0, 0, 32, 32}, para = {128, 128, 192, 192}, pinta = {200, 200, 240, 220};
    OK(d->StretchRect(s, &de, alvo, &para, D3DTEXF_POINT));
    OK(d->ColorFill(alvo, &pinta, 0xFF112233));
    OK(d->ColorFill(trava, nullptr, 0xFF445566));
    D3DLOCKED_RECT r;
    OK(trava->LockRect(&r, nullptr, 0));
    std::printf("alvo travado: %08lx\n", *static_cast<DWORD*>(r.pBits));
    for (int x = 0; x < 32; ++x) static_cast<DWORD*>(r.pBits)[x] = 0xFFFFFF00;
    OK(trava->UnlockRect());
    OK(d->StretchRect(trava, nullptr, alvo, &de, D3DTEXF_NONE));
    mostrar("alvos", {{5, 0}, {5, 5}, {210, 210}});
    trava->Release();
    s->Release();
    std::printf("textura: %lu\n", t->Release());
}

void perguntas() {
    IDirect3DSurface9* z;
    OK(d->CreateDepthStencilSurface(kL, kL, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, TRUE, &z, nullptr));
    OK(d->SetDepthStencilSurface(z));
    d->SetRenderState(D3DRS_ZENABLE, TRUE);
    OK(d->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1, 0));
    so_cor();
    IDirect3DQuery9 *q[6], *evento;
    for (int i = 0; i < 6; ++i) {
        OK(d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &q[i]));
        OK(q[i]->Issue(D3DISSUE_BEGIN));
        V v[6];
        quadrado(v, 10, 10, static_cast<float>(10 + i * 10), 0xFF00FF00u + static_cast<DWORD>(i) * 40, 0.9f - static_cast<float>(i) * 0.1f);
        OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(V)));
        if (i == 2) {  // atravessa uma troca de alvo
            d->SetRenderTarget(0, alvo);
            quadrado(v, 100, 100, 10, ~0u, 0.95f);
            OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(V)));
        }
        if (i == 4) {  // escondido
            quadrado(v, 10, 10, 10, ~0u, 0.99f);
            OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(V)));
        }
        OK(q[i]->Issue(D3DISSUE_END));
    }
    OK(d->CreateQuery(D3DQUERYTYPE_EVENT, &evento));
    OK(evento->Issue(D3DISSUE_END));
    BOOL chegou = FALSE;
    while (evento->GetData(&chegou, sizeof chegou, D3DGETDATA_FLUSH) == S_FALSE) Sleep(0);
    std::printf("evento %d, pontos:", chegou);
    for (IDirect3DQuery9* p : q) {
        DWORD n = 0;
        while (p->GetData(&n, sizeof n, D3DGETDATA_FLUSH) == S_FALSE) Sleep(0);
        std::printf(" %lu", n);
        p->Release();
    }
    std::printf("\n");
    evento->Release();
    d->SetRenderState(D3DRS_ZENABLE, FALSE);
    d->SetDepthStencilSurface(nullptr);
    z->Release();
    mostrar("perguntas");
}

// Um quadro com milhares de desenhos, que o motor divide em fatias, com tudo mudando entre eles.
void muitos() {
    IDirect3DVertexBuffer9* fila;
    IDirect3DTexture9* t[8];
    constexpr UINT kFila = 600;
    OK(d->CreateVertexBuffer(kFila * sizeof(V), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &fila, nullptr));
    for (DWORD i = 0; i < 8; ++i) {
        OK(d->CreateTexture(4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t[i], nullptr));
        D3DLOCKED_RECT r;
        OK(t[i]->LockRect(0, &r, nullptr, 0));
        for (int k = 0; k < 16; ++k) reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + k / 4 * r.Pitch)[k % 4] = 0xFF102030u * (i + 1) + static_cast<DWORD>(k);
        OK(t[i]->UnlockRect(0));
    }
    UINT em = 0;
    for (int quadro = 0; quadro < 6; ++quadro) {
        limpar(0xFF000000u + static_cast<DWORD>(quadro));
        d->SetFVF(kFvf);
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
        d->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
        d->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
        for (int i = 0; i < 4000; ++i) {
            const bool volta = em + 6 > kFila;
            if (volta) em = 0;
            V* v;
            OK(d->SetStreamSource(0, fila, 0, sizeof(V)));
            OK(fila->Lock(em * sizeof(V), 6 * sizeof(V), reinterpret_cast<void**>(&v), volta ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE));
            quadrado(v, static_cast<float>((i * 7 + quadro) % 250), static_cast<float>(i / 16), 8, 0xFF010203);
            OK(fila->Unlock());
            if (i % 3) so_cor();
            else so_textura(t[i / 3 % 8]);
            if (i % 500 == 499) {
                D3DLOCKED_RECT r;
                OK(t[i / 500]->LockRect(0, &r, nullptr, 0));
                *static_cast<DWORD*>(r.pBits) += 0x050505;
                OK(t[i / 500]->UnlockRect(0));
            }
            OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, em, 2));
            em += 6;
        }
        d->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        if (quadro % 2) mostrar("muitos");
        OK(d->Present(nullptr, nullptr, nullptr, nullptr));
    }
    d->SetTexture(0, nullptr);
    d->SetStreamSource(0, nullptr, 0, 0);
    for (IDirect3DTexture9* x : t) x->Release();
    fila->Release();
}

// Como um jogo que carrega o mapa em outra thread enquanto desenha.
void threads() {
    std::atomic<IDirect3DTexture9*> pronta[64] = {};
    std::thread carga([&] {
        for (DWORD i = 0; i < 64; ++i) {
            IDirect3DTexture9* t;
            OK(d->CreateTexture(128, 128, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr));
            D3DLOCKED_RECT r;
            OK(t->LockRect(0, &r, nullptr, 0));
            for (int y = 0; y < 128; ++y) {
                for (int x = 0; x < 128; ++x) reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * r.Pitch)[x] = 0xFF000000u | i * 0x030201u;
            }
            OK(t->UnlockRect(0));
            pronta[i] = t;
        }
    });
    limpar();
    for (int i = 0; i < 64; ++i) {
        IDirect3DTexture9* t;
        while (!(t = pronta[i])) {
            so_cor();
            um_quadrado(200, 250, 4, 0);
            OK(d->Present(nullptr, nullptr, nullptr, nullptr));
        }
        so_textura(t);
        um_quadrado(static_cast<float>(i % 8 * 32), static_cast<float>(i / 8 * 30), 28);
        t->Release();  // solta logo depois de usar
        if (i % 10 == 0) OK(d->Present(nullptr, nullptr, nullptr, nullptr));
    }
    d->SetTexture(0, nullptr);
    carga.join();
    mostrar("threads");
}

void de_fabrica() {
    DWORD conta = 0;
    for (DWORD i = 1; i < 210; ++i) {
        DWORD v = 0xDEAD;
        d->GetRenderState(static_cast<D3DRENDERSTATETYPE>(i), &v);
        if (i == D3DRS_POINTSIZE_MAX || i == D3DRS_ZENABLE) continue;  // dependem da placa e do pedido
        if (v && v != 0xDEAD) std::printf("%lu=%lx ", i, v), ++conta;
    }
    std::printf("\n%lu ajustes; amostrador:", conta);
    for (DWORD i = 1; i < 14; ++i) {
        DWORD v = 0;
        d->GetSamplerState(1, static_cast<D3DSAMPLERSTATETYPE>(i), &v);
        std::printf(" %lx", v);
    }
    std::printf("; estagios:");
    for (DWORD s = 0; s < 2; ++s) {
        for (const D3DTEXTURESTAGESTATETYPE q : {D3DTSS_COLOROP, D3DTSS_COLORARG1, D3DTSS_COLORARG2, D3DTSS_ALPHAOP, D3DTSS_ALPHAARG1, D3DTSS_ALPHAARG2, D3DTSS_TEXCOORDINDEX,
                                                 D3DTSS_COLORARG0, D3DTSS_ALPHAARG0, D3DTSS_RESULTARG}) {
            DWORD v = 0;
            d->GetTextureStageState(s, q, &v);
            std::printf(" %lx", v);
        }
    }
    UINT f = 0;
    d->GetStreamSourceFreq(3, &f);
    std::printf("; frequencia %u\n", f);
}

void criar_alvos() {
    OK(d->CreateRenderTarget(kL, kL, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &alvo, nullptr));
    OK(d->CreateOffscreenPlainSurface(kL, kL, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &folha, nullptr));
}

}  // namespace

int main(int n, char**) {
    g_guardar = n > 1;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    EXIGE(d3d);
    HWND janela = CreateWindowA("STATIC", "vivo", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, nullptr, nullptr, nullptr, nullptr);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = 320;
    pp.BackBufferHeight = 240;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.Windowed = TRUE;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    OK(d3d->CreateDevice(0, D3DDEVTYPE_HAL, janela, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &d));
    de_fabrica();
    criar_alvos();
    ajustar();
    d->SetDepthStencilSurface(nullptr);
    buffers();
    texturas();
    alvos();
    perguntas();
    muitos();
    threads();
    // Reset para outro tamanho, com a janela junto, e tudo de novo num device que esqueceu os ajustes.
    alvo->Release();
    folha->Release();
    for (UINT i = 0; i < 3; ++i) {
        pp.BackBufferWidth = 400 + i * 40;
        pp.BackBufferHeight = 300;
        SetWindowPos(janela, nullptr, 0, 0, static_cast<int>(pp.BackBufferWidth), 300, SWP_NOZORDER);
        OK(d->Reset(&pp));
        IDirect3DSurface9 *tela, *lida;
        D3DSURFACE_DESC s;
        OK(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &tela));
        OK(tela->GetDesc(&s));
        OK(d->Clear(0, nullptr, D3DCLEAR_TARGET, 0xFF203040, 1, 0));
        d->SetFVF(kFvf);
        d->SetRenderState(D3DRS_LIGHTING, FALSE);
        d->SetRenderState(D3DRS_ZENABLE, FALSE);
        um_quadrado(100, 100, 100, 0xFFFF8000);
        OK(d->CreateOffscreenPlainSurface(s.Width, s.Height, s.Format, D3DPOOL_SYSTEMMEM, &lida, nullptr));
        OK(d->GetRenderTargetData(tela, lida));
        std::printf("depois do Reset: %ux%u %08lx\n", s.Width, s.Height, conta_da(lida, s.Width, s.Height));
        lida->Release();
        tela->Release();
        OK(d->Present(nullptr, nullptr, nullptr, nullptr));
    }
    criar_alvos();
    ajustar();
    d->SetDepthStencilSurface(nullptr);
    buffers();
    muitos();
    alvo->Release();
    folha->Release();
    std::printf("device: %lu, d3d: %lu\n", d->Release(), d3d->Release());
    std::printf("fim\n");
}
