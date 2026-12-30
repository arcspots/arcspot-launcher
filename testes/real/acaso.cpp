// Um jogo sorteado: milhares de desenhos, com buffers, texturas, alvos e números que nascem, mudam e somem o tempo
// todo, dentro do que o Direct3D 9 permite. O mesmo sorteio roda com o DXVK e com o motor próprio, e cada quadro
// tem que sair igual. As imagens só são lidas no fim: ler antes faria o motor esperar, e esconderia uma corrida.
//   acaso.exe [primeira semente] [quantas] [quantos desenhos, para achar o primeiro diferente: guarda acaso.bin]
#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#define OK(c)                                                                                  \
    do {                                                                                       \
        const HRESULT hr_ = (c);                                                               \
        if (FAILED(hr_)) {                                                                     \
            std::printf("FALHOU %s:%d: %s: %08lx\n", __FILE__, __LINE__, #c, static_cast<DWORD>(hr_)); \
            std::exit(1);                                                                      \
        }                                                                                      \
    } while (0)

namespace {

constexpr UINT kLado = 256, kQuadros = 10, kDesenhos = 1500, kVertices = 192, kIndices = 192, kOssos = 48;
// Nem um ponto da tela, nem um da textura, cai bem na divisa: 33/128 nunca dá conta inteira.
constexpr float kLonge = 33.f / 128;
IDirect3DDevice9* d;
thread_local unsigned long long g_sorte;  // quem carrega em outra thread sorteia por conta própria
UINT g_ate;

UINT sorte(UINT n) {  // de 0 a n - 1, igual em todo lugar
    g_sorte = g_sorte * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<UINT>((g_sorte >> 33) % n);
}
bool uma_em(UINT n) { return sorte(n) == 0; }
// Longe das divisas de 16: um arredondamento não muda a conta.
DWORD uma_cor() { return 0xFF080808u | sorte(16) << 20 | sorte(16) << 12 | sorte(16) << 4; }

struct V {
    float x, y, z;
    BYTE osso[4];
    DWORD cor;
    float u, v;
};

// ---------------------------------------------------------------- shaders, escritos à mão

enum : DWORD { R = 0, IN_ = 1, C = 2, A = 3, OUT_ = 6, INT_ = 7, COR = 8, SAMP = 10 };
DWORD reg(DWORD t, DWORD n) { return 0x80000000u | (t & 7) << 28 | (t & 0x18) << 8 | n; }
DWORD para(DWORD t, DWORD n, DWORD mascara = 15) { return reg(t, n) | mascara << 16; }
DWORD de(DWORD t, DWORD n, DWORD troca = 0xE4) { return reg(t, n) | troca << 16; }
DWORD real(float f) {
    DWORD u;
    std::memcpy(&u, &f, 4);
    return u;
}
struct Codigo {
    std::vector<DWORD> c;
    Codigo& por(DWORD op, std::vector<DWORD> a = {}) {
        c.push_back(op | static_cast<DWORD>(a.size()) << 24);
        c.insert(c.end(), a.begin(), a.end());
        return *this;
    }
    Codigo& dcl(DWORD uso, DWORD numero, DWORD r) { return por(31, {0x80000000u | numero << 16 | uso, r}); }
    const DWORD* fim() { return c.push_back(0xFFFF), c.data(); }
};
IDirect3DVertexShader9* dos_vertices(bool com_ossos) {
    Codigo c{{0xFFFE0300}};
    c.dcl(0, 0, para(IN_, 0)).dcl(2, 0, para(IN_, 1)).dcl(10, 0, para(IN_, 2)).dcl(5, 0, para(IN_, 3));
    c.dcl(0, 0, para(OUT_, 0)).dcl(10, 0, para(OUT_, 1)).dcl(5, 0, para(OUT_, 2, 3));
    // Cada osso é uma escala e um deslocamento: x * c.xy + c.zw.
    if (com_ossos) {
        c.por(46, {para(A, 0, 1), de(IN_, 1)});
        c.por(1, {para(R, 0), de(C, 8) | 1u << 13, de(A, 0, 0)});
    } else {
        c.por(1, {para(R, 0), de(C, 1)});
    }
    c.por(4, {para(R, 1, 3), de(IN_, 0), de(R, 0), de(R, 0, 0xEE)});
    c.por(4, {para(OUT_, 0, 3), de(R, 1), de(C, 0), de(C, 0, 0xEE)});
    c.por(1, {para(OUT_, 0, 12), de(IN_, 0, 0xA4 | 0xC0)});  // z e w: o w da entrada é 1
    c.por(1, {para(OUT_, 1), de(IN_, 2)}).por(1, {para(OUT_, 2, 3), de(IN_, 3)});
    IDirect3DVertexShader9* s;
    OK(d->CreateVertexShader(c.fim(), &s));
    return s;
}
// A textura vezes c0 mais a cor vezes c1. Um deles anda numa repetição até passar de c2, e sai dela pelo meio.
IDirect3DPixelShader9* dos_pontos(int jeito) {
    Codigo c{{0xFFFF0300}};
    c.por(48, {para(INT_, 0), 16, 0, 0, 0}).por(81, {para(C, 5), real(0), real(1), real(0.0625f), real(0)});
    c.dcl(10, 0, para(IN_, 0)).dcl(5, 0, para(IN_, 1, 3)).por(31, {0x90000000u, para(SAMP, 0)});
    c.por(66, {para(R, 0), de(IN_, 1), de(SAMP, 0)});
    c.por(5, {para(R, 0), de(R, 0), de(C, 0)}).por(4, {para(R, 0), de(IN_, 0), de(C, 1), de(R, 0)});
    if (jeito) {
        c.por(1, {para(R, 1), de(C, 5, 0)});
        c.por(38, {de(INT_, 0)});
        if (jeito == 1) c.por(45 | 1u << 16, {de(R, 1, 0), de(C, 2, 0)});                             // breakc_gt
        else c.por(41 | 3u << 16, {de(R, 1, 0), de(C, 2, 0)}).por(44).por(43);                        // if_ge, break
        c.por(2, {para(R, 1), de(R, 1), de(C, 5, 0x55)});
        c.por(39);
        c.por(4, {para(R, 0, 1), de(R, 1), de(C, 5, 0xAA), de(C, 5, 0)});
        c.por(2, {para(R, 0, 1), de(R, 0), de(C, 2, 0x55)});
    }
    c.por(1, {para(COR, 0), de(R, 0)});
    IDirect3DPixelShader9* s;
    OK(d->CreatePixelShader(c.fim(), &s));
    return s;
}

// ---------------------------------------------------------------- o que muda

struct Buffer {
    IDirect3DVertexBuffer9* v = nullptr;
    IDirect3DIndexBuffer9* i = nullptr;
    DWORD uso = 0;
    D3DPOOL lugar = D3DPOOL_DEFAULT;
    HRESULT travar(UINT de_, UINT n, void** p, DWORD jeito) { return v ? v->Lock(de_, n, p, jeito) : i->Lock(de_, n, p, jeito); }
    HRESULT destravar() { return v ? v->Unlock() : i->Unlock(); }
};
void encher(void* p, bool indices, UINT quantos) {
    if (indices) {
        for (UINT k = 0; k < quantos; k += 3) {  // triângulos inteiros: um bem fino cairia na divisa de um ponto
            const UINT t = sorte(kVertices / 3) * 3;
            for (UINT q = 0; q < 3; ++q) static_cast<WORD*>(p)[k + q] = static_cast<WORD>(t + q);
        }
        return;
    }
    auto* v = static_cast<V*>(p);
    for (UINT k = 0; k < quantos; k += 3) {
        const float x = static_cast<float>(sorte(224)) + kLonge, y = static_cast<float>(sorte(224)) + kLonge, l = static_cast<float>(8 + sorte(40));
        const DWORD cor = uma_cor();
        const BYTE osso = static_cast<BYTE>(sorte(kOssos));
        for (UINT q = 0; q < 3; ++q) v[k + q] = {x + (q == 1 ? l : 0), y + (q == 2 ? l : 0), 0.5f, {osso, 0, 0, 0}, cor, q == 1 ? 1.f : 0.f, q == 2 ? 1.f : 0.f};
    }
}
void escrever(Buffer& b, bool tudo) {
    const bool indices = b.i != nullptr;
    const UINT todos = indices ? kIndices : kVertices, cada = indices ? 2 : sizeof(V);
    void* p;
    if (tudo || uma_em(3)) {
        const DWORD jeito = b.uso & D3DUSAGE_DYNAMIC ? (sorte(4) ? D3DLOCK_DISCARD : 0) : 0;
        OK(b.travar(0, 0, &p, jeito));
        encher(p, indices, todos);
        OK(b.destravar());
        return;
    }
    // Um pedaço, ou dois abertos ao mesmo tempo.
    const UINT a = sorte(todos / 6) * 3, n = (1 + sorte(todos / 6)) * 3;
    OK(b.travar(a * cada, n * cada, &p, 0));
    if (uma_em(4)) {  // um pedaço dentro do que já está aberto: a memória é a mesma
        const UINT dentro = n / 6 * 3, resto = n - dentro;
        void* p2;
        OK(b.travar((a + dentro) * cada, resto * cada, &p2, 0));
        encher(p2, indices, resto);
        OK(b.destravar());
        if (dentro) encher(p, indices, dentro);
    } else if (uma_em(2)) {
        const UINT a2 = todos / 2 + sorte(todos / 12) * 3, n2 = (1 + sorte(todos / 12)) * 3;
        void* p2;
        OK(b.travar(a2 * cada, n2 * cada, &p2, 0));
        // A ordem de escrever não diz qual foi solta: só vale depois que as duas foram.
        const bool ao_contrario = uma_em(2);
        encher(ao_contrario ? p : p2, indices, ao_contrario ? n : n2);
        OK(b.destravar());
        encher(ao_contrario ? p2 : p, indices, ao_contrario ? n2 : n);
    } else {
        encher(p, indices, n);
    }
    OK(b.destravar());
}
void nascer(Buffer& b, bool indices) {
    if (b.v) b.v->Release();
    if (b.i) b.i->Release();
    b = {};
    const struct {
        DWORD uso;
        D3DPOOL lugar;
    } jeitos[] = {{0, D3DPOOL_MANAGED}, {0, D3DPOOL_DEFAULT}, {D3DUSAGE_WRITEONLY, D3DPOOL_DEFAULT}, {D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DPOOL_DEFAULT}, {D3DUSAGE_DYNAMIC, D3DPOOL_DEFAULT}};
    const auto j = jeitos[sorte(5)];
    b.uso = j.uso;
    b.lugar = j.lugar;
    if (indices) OK(d->CreateIndexBuffer(kIndices * 2, j.uso, D3DFMT_INDEX16, j.lugar, &b.i, nullptr));
    else OK(d->CreateVertexBuffer(kVertices * sizeof(V), j.uso, 0, j.lugar, &b.v, nullptr));
    escrever(b, true);
}

struct Textura {
    IDirect3DTexture9* t = nullptr;
    IDirect3DTexture9* cima = nullptr;  // a da memória, para as que só moram na placa
    bool alvo = false, dinamica = false;
    UINT lado = 0;
};
void pintar(IDirect3DTexture9* t, UINT lado, bool tudo, DWORD jeito) {
    RECT r = {0, 0, static_cast<LONG>(lado), static_cast<LONG>(lado)};
    if (!tudo) r.left = static_cast<LONG>(sorte(lado / 2)), r.top = static_cast<LONG>(sorte(lado / 2)), r.right = r.left + static_cast<LONG>(lado / 2), r.bottom = r.top + static_cast<LONG>(lado / 2);
    D3DLOCKED_RECT q;
    OK(t->LockRect(0, &q, tudo ? nullptr : &r, jeito));
    const DWORD cor = uma_cor(), outra = uma_cor();
    for (LONG y = 0; y < r.bottom - r.top; ++y) {
        for (LONG x = 0; x < r.right - r.left; ++x) reinterpret_cast<DWORD*>(static_cast<BYTE*>(q.pBits) + y * q.Pitch)[x] = (x ^ y) & 2 ? cor : outra;
    }
    OK(t->UnlockRect(0));
}
void mudar(Textura& t, bool tudo) {
    if (t.alvo) return;
    if (t.cima) {
        pintar(t.cima, t.lado, tudo, 0);
        OK(d->UpdateTexture(t.cima, t.t));
    } else {
        pintar(t.t, t.lado, tudo, tudo && t.dinamica ? D3DLOCK_DISCARD : 0);
    }
}
void nascer(Textura& t, bool alvo) {
    if (t.t) t.t->Release();
    if (t.cima) t.cima->Release();
    t = {};
    t.alvo = alvo;
    t.lado = alvo ? 64 : 8u << sorte(3);
    const UINT como = alvo ? 3 : sorte(3);
    t.dinamica = como == 1;
    const DWORD uso = alvo ? D3DUSAGE_RENDERTARGET : como == 1 ? D3DUSAGE_DYNAMIC : 0;
    OK(d->CreateTexture(t.lado, t.lado, 1, uso, D3DFMT_A8R8G8B8, como ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED, &t.t, nullptr));
    if (como == 2) OK(d->CreateTexture(t.lado, t.lado, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &t.cima, nullptr));
    mudar(t, true);
    if (!alvo) return;
    IDirect3DSurface9* s;
    OK(t.t->GetSurfaceLevel(0, &s));
    OK(d->ColorFill(s, nullptr, uma_cor()));
    s->Release();
}

void ossos(IDirect3DDevice9* onde, UINT primeiro, UINT n) {
    float m[kOssos][4];
    for (UINT i = 0; i < n; ++i) {
        m[i][0] = uma_em(8) ? 0.5f : 1.f, m[i][1] = 1;
        m[i][2] = static_cast<float>(sorte(33)) - 16, m[i][3] = static_cast<float>(sorte(33)) - 16;
    }
    OK(onde->SetVertexShaderConstantF(primeiro, m[0], n));
}

void rodar(unsigned semente) {
    g_sorte = semente * 7919ull + 1;
    constexpr UINT kBuffers = 24, kTexturas = 24, kAlvos = 4;
    Buffer vertices[kBuffers], indices[kBuffers];
    Textura texturas[kTexturas];
    for (Buffer& b : vertices) nascer(b, false);
    for (Buffer& b : indices) nascer(b, true);
    for (UINT i = 0; i < kTexturas; ++i) nascer(texturas[i], i < kAlvos);
    IDirect3DVertexShader9* vs[] = {dos_vertices(false), dos_vertices(true)};
    IDirect3DPixelShader9* ps[] = {dos_pontos(0), dos_pontos(1), dos_pontos(2)};
    const D3DVERTEXELEMENT9 e[] = {{0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0}, {0, 12, D3DDECLTYPE_UBYTE4, 0, D3DDECLUSAGE_BLENDINDICES, 0},
                                   {0, 16, D3DDECLTYPE_D3DCOLOR, 0, D3DDECLUSAGE_COLOR, 0}, {0, 20, D3DDECLTYPE_FLOAT2, 0, D3DDECLUSAGE_TEXCOORD, 0}, D3DDECL_END()};
    IDirect3DVertexDeclaration9* formato;
    OK(d->CreateVertexDeclaration(e, &formato));
    IDirect3DVertexBuffer9* fila;  // como as partículas: escreve adiante, e recomeça num buffer novo
    constexpr UINT kFila = 900;
    UINT na_fila = kFila;
    V* fila_aberta = nullptr;  // às vezes o jogo desenha com a fila ainda aberta, escrevendo mais adiante
    OK(d->CreateVertexBuffer(kFila * sizeof(V), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &fila, nullptr));
    IDirect3DSurface9 *tela, *guardado[kQuadros], *lida;
    OK(d->CreateRenderTarget(kLado, kLado, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &tela, nullptr));
    OK(d->CreateOffscreenPlainSurface(kLado, kLado, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &lida, nullptr));
    for (auto*& g : guardado) OK(d->CreateRenderTarget(kLado, kLado, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &g, nullptr));

    d->SetDepthStencilSurface(nullptr);
    d->SetRenderState(D3DRS_ZENABLE, FALSE);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    OK(d->SetVertexDeclaration(formato));
    ossos(d, 8, kOssos);
    const float inteiro[] = {1, 1, 0, 0};
    float um[] = {1, 1, 1, 1}, nada[] = {0, 0, 0, 0};
    OK(d->SetVertexShaderConstantF(1, inteiro, 1));

    for (UINT quadro = 0; quadro < kQuadros; ++quadro) {
        // O pedaço do mapa que vem aí, carregado em outra thread enquanto este quadro é desenhado.
        Buffer que_vem[6];
        Textura que_vem_t[4];
        std::thread carga([&] {
            g_sorte = semente * 31ull + quadro * 1009ull + 5;
            for (int vez = 0; vez < 8; ++vez) {
                for (Buffer& b : que_vem) nascer(b, &b >= que_vem + 3);
                for (Textura& t : que_vem_t) nascer(t, false);
                for (Buffer& b : que_vem) escrever(b, false);
            }
        });
        IDirect3DStateBlock9* bloco = nullptr;
        UINT alvo_agora = kAlvos;
        const auto trocar_alvo = [&](UINT qual) {
            IDirect3DSurface9* s = tela;
            const float l = qual < kAlvos ? 64.f : static_cast<float>(kLado);
            if (qual < kAlvos) OK(texturas[qual].t->GetSurfaceLevel(0, &s));
            d->SetTexture(0, nullptr);
            OK(d->SetRenderTarget(0, s));
            if (qual < kAlvos) s->Release();
            const float escala[] = {2 / l, -2 / l, -1, 1};
            OK(d->SetVertexShaderConstantF(0, escala, 1));
            alvo_agora = qual;
        };
        trocar_alvo(kAlvos);
        OK(d->Clear(0, nullptr, D3DCLEAR_TARGET, uma_cor(), 1, 0));
        for (UINT n = 0; n < kDesenhos && (!g_ate || quadro * kDesenhos + n < g_ate); ++n) {
            // Entre um desenho e outro, o jogo mexe em alguma coisa.
            switch (sorte(24)) {
                case 0: escrever(vertices[sorte(kBuffers)], false); break;
                case 1: escrever(indices[sorte(kBuffers)], false); break;
                case 2: mudar(texturas[sorte(kTexturas)], uma_em(2)); break;
                case 3: if (uma_em(4)) nascer(vertices[sorte(kBuffers)], false); break;
                case 4: if (uma_em(4)) nascer(indices[sorte(kBuffers)], true); break;
                case 5: if (uma_em(4)) nascer(texturas[kAlvos + sorte(kTexturas - kAlvos)], false); break;
                case 6: if (uma_em(8)) trocar_alvo(uma_em(2) ? kAlvos : sorte(kAlvos)); break;
                case 7: {
                    const UINT a = sorte(kOssos);
                    ossos(d, 8 + a, 1 + sorte(kOssos - a));
                    break;
                }
                case 8: {
                    const RECT r = {static_cast<LONG>(sorte(20)), static_cast<LONG>(sorte(20)), static_cast<LONG>(40 + sorte(200)), static_cast<LONG>(40 + sorte(200))};
                    d->SetScissorRect(&r);
                    d->SetRenderState(D3DRS_SCISSORTESTENABLE, uma_em(4) && alvo_agora == kAlvos);
                    break;
                }
                case 9:  // de uma textura comum para um alvo
                    if (uma_em(4)) {
                        const Textura& x = texturas[sorte(kTexturas)];
                        IDirect3DSurface9* s;
                        D3DSURFACE_DESC desc;
                        OK(x.t->GetSurfaceLevel(0, &s));
                        OK(s->GetDesc(&desc));
                        const LONG a = static_cast<LONG>(sorte(180)), b = static_cast<LONG>(sorte(180)), l = static_cast<LONG>(x.lado);
                        const RECT la = {a, b, a + l, b + l};
                        if (desc.Pool == D3DPOOL_DEFAULT) OK(d->StretchRect(s, nullptr, tela, &la, D3DTEXF_NONE));
                        s->Release();
                    }
                    break;
                case 10:
                    if (bloco) bloco->Apply(), bloco->Release(), bloco = nullptr, trocar_alvo(alvo_agora);
                    else if (uma_em(4)) OK(d->CreateStateBlock(D3DSBT_ALL, &bloco));
                    break;
                default: break;
            }
            const bool com_ossos = uma_em(2);
            if (com_ossos && uma_em(3)) ossos(d, 8, kOssos);
            const UINT qual_ps = uma_em(4) ? 1 + sorte(2) : 0;
            OK(d->SetVertexShader(vs[com_ossos]));
            OK(d->SetPixelShader(ps[qual_ps]));
            UINT t = sorte(kTexturas);
            if (t == alvo_agora) t = kAlvos;
            OK(d->SetTexture(0, texturas[t].t));
            const bool pinta_textura = uma_em(2);
            OK(d->SetPixelShaderConstantF(0, pinta_textura ? um : nada, 1));
            OK(d->SetPixelShaderConstantF(1, pinta_textura ? nada : um, 1));
            const float ate[] = {static_cast<float>(sorte(14)) + 0.5f, 0.03125f, 0, 0};
            OK(d->SetPixelShaderConstantF(2, ate, 1));
            if (uma_em(5)) {
                V v[3];
                encher(v, false, 3);
                OK(d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, v, sizeof(V)));
            } else if (uma_em(4)) {
                const bool volta = na_fila + 6 > kFila;
                if (volta) na_fila = 0;
                if (fila_aberta && (volta || uma_em(6))) fila->Unlock(), fila_aberta = nullptr;
                const DWORD jeito = volta ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE;
                void* p;
                if (!fila_aberta && uma_em(4)) OK(fila->Lock(0, 0, reinterpret_cast<void**>(&fila_aberta), jeito));
                if (fila_aberta) {
                    encher(fila_aberta + na_fila, false, 6);
                } else {
                    OK(fila->Lock(na_fila * sizeof(V), 6 * sizeof(V), &p, jeito));
                    encher(p, false, 6);
                    OK(fila->Unlock());
                }
                if (uma_em(3)) {  // quem grava o quadro lê o que vai ser desenhado, esteja a fila aberta ou não
                    OK(fila->Lock(na_fila * sizeof(V), 6 * sizeof(V), &p, D3DLOCK_READONLY));
                    if (fila_aberta && std::memcmp(p, fila_aberta + na_fila, 6 * sizeof(V)) != 0) std::printf("LEU OUTRA COISA\n");
                    OK(fila->Unlock());
                }
                OK(d->SetStreamSource(0, fila, 0, sizeof(V)));
                OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, na_fila, 2));
                na_fila += 6;
            } else {
                const UINT comeco = sorte(8) * 3;
                OK(d->SetStreamSource(0, vertices[sorte(kBuffers)].v, comeco * sizeof(V), sizeof(V)));
                if (uma_em(2)) {
                    OK(d->DrawPrimitive(D3DPT_TRIANGLELIST, sorte(40) * 3, 1 + sorte(3)));
                } else {
                    // O começo, em vértices, vai de menos: os índices chegam até o último vértice.
                    OK(d->SetIndices(indices[sorte(kBuffers)].i));
                    OK(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, -static_cast<INT>(comeco), 0, kVertices, sorte(56) * 3, 1 + sorte(6)));
                }
            }
        }
        if (fila_aberta && uma_em(2)) fila->Unlock(), fila_aberta = nullptr;
        carga.join();
        for (UINT i = 0; i < 6; ++i) std::swap(que_vem[i], (i < 3 ? vertices : indices)[sorte(kBuffers)]);
        for (Textura& t : que_vem_t) std::swap(t, texturas[kAlvos + sorte(kTexturas - kAlvos)]);
        for (Buffer& b : que_vem) b.v ? b.v->Release() : b.i->Release();  // alguns ainda ligados
        for (Textura& t : que_vem_t) t.t->Release(), t.cima ? t.cima->Release() : 0;
        if (bloco) bloco->Release();
        d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        OK(d->StretchRect(tela, nullptr, guardado[quadro], nullptr, D3DTEXF_NONE));
        OK(d->Present(nullptr, nullptr, nullptr, nullptr));
    }
    std::printf("semente %u:", semente);
    for (IDirect3DSurface9* g : guardado) {
        OK(d->GetRenderTargetData(g, lida));
        D3DLOCKED_RECT r;
        OK(lida->LockRect(&r, nullptr, D3DLOCK_READONLY));
        DWORD conta = 2166136261u;
        for (UINT y = 0; y < kLado; ++y) {
            for (UINT x = 0; x < kLado; ++x) conta = (conta ^ (reinterpret_cast<DWORD*>(static_cast<BYTE*>(r.pBits) + y * static_cast<UINT>(r.Pitch))[x] & 0xF0F0F0)) * 16777619u;
        }
        if (FILE* f = g_ate && g == guardado[(g_ate - 1) / kDesenhos] ? std::fopen("acaso.bin", "wb") : nullptr) {
            for (UINT y = 0; y < kLado; ++y) std::fwrite(static_cast<BYTE*>(r.pBits) + y * static_cast<UINT>(r.Pitch), 4, kLado, f);
            std::fclose(f);
        }
        OK(lida->UnlockRect());
        g->Release();
        std::printf(" %08lx", conta);
    }
    std::printf("\n");
    d->SetTexture(0, nullptr);
    d->SetStreamSource(0, nullptr, 0, 0);
    d->SetIndices(nullptr);
    d->SetVertexShader(nullptr);
    d->SetPixelShader(nullptr);
    d->SetVertexDeclaration(nullptr);
    IDirect3DSurface9* fundo;
    OK(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &fundo));
    d->SetRenderTarget(0, fundo);
    fundo->Release();
    for (Buffer& b : vertices) b.v->Release();
    for (Buffer& b : indices) b.i->Release();
    for (Textura& t : texturas) t.t->Release(), t.cima ? t.cima->Release() : 0;
    for (auto* s : vs) s->Release();
    for (auto* s : ps) s->Release();
    formato->Release();
    if (fila_aberta) fila->Unlock();
    fila->Release();
    tela->Release();
    lida->Release();
}

}  // namespace

int main(int n, char** a) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION);
    HWND janela = CreateWindowA("STATIC", "acaso", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, nullptr, nullptr, nullptr, nullptr);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = 320;
    pp.BackBufferHeight = 240;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.Windowed = TRUE;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    OK(d3d->CreateDevice(0, D3DDEVTYPE_HAL, janela, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &d));
    const unsigned primeira = n > 1 ? static_cast<unsigned>(std::atoi(a[1])) : 1, quantas = n > 2 ? static_cast<unsigned>(std::atoi(a[2])) : 4;
    g_ate = n > 3 ? static_cast<UINT>(std::atoi(a[3])) : 0;
    for (unsigned s = primeira; s < primeira + quantas; ++s) rodar(s);
    std::printf("fim\n");
}
