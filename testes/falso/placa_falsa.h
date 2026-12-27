// Uma placa de vídeo de mentira. Ela confere o que um Direct3D de verdade exigiria, conta tudo o
// que a camada faz e sabe dizer se os ajustes do jogo voltaram exatamente como estavam.
#pragma once
#include <d3d9.h>

#include <map>
#include <string>
#include <set>
#include <tuple>
#include <vector>

#include "comum.h"
#include "hlsl_em_cpp.h"

// Referências que a camada pediu e ainda não devolveu, e objetos dela que vivem na placa.
inline int g_emprestados = 0;
inline int g_na_placa = 0;
// As folhas do painel: moram na memória comum, então podem passar de um quadro para o outro e
// até pelo Reset, como no Direct3D 9 de verdade.
inline int g_folhas = 0, g_folhas_criadas = 0, g_folhas_escritas = 0;

// Um objeto do jogo ou da placa, com contagem de referências.
template <class Base>
struct Contado : Base {
    int refs = 1;
    HRESULT QueryInterface(REFIID, void**) override { return -1; }
    unsigned long AddRef() override { ++g_emprestados; return ++refs; }
    unsigned long Release() override { --g_emprestados; return --refs; }
};

// Um objeto criado pela camada: some quando a última referência é solta.
template <class Base>
struct DaCamada : Base {
    int refs = 1;
    DaCamada() { ++g_na_placa; }
    virtual ~DaCamada() { --g_na_placa; }
    HRESULT QueryInterface(REFIID, void**) override { return -1; }
    unsigned long AddRef() override { return ++refs; }
    unsigned long Release() override {
        const int r = --refs;
        EXIGE(r >= 0);
        if (r == 0) delete this;
        return r;
    }
};

struct Pontos {
    UINT largura = 0, altura = 0;
    D3DFORMAT formato = D3DFMT_X8R8G8B8;
    std::vector<uint32_t> px;
    void ajustar(UINT l, UINT a, UINT sobra = 0) { largura = l; altura = a; px.assign((l + sobra) * a, 0xFF102030); }
};
inline HRESULT descrever(const Pontos& p, D3DSURFACE_DESC* d) {
    *d = {};
    d->Width = p.largura;
    d->Height = p.altura;
    d->Format = p.formato;
    return D3D_OK;
}

// O quadro pronto e os outros alvos, que são do jogo.
struct SuperficieDoJogo : Contado<IDirect3DSurface9>, Pontos {
    DWORD uso = 1;  // D3DUSAGE_RENDERTARGET
    HRESULT GetDesc(D3DSURFACE_DESC* d) override {
        descrever(*this, d);
        d->Usage = uso;
        return D3D_OK;
    }
    HRESULT LockRect(D3DLOCKED_RECT*, const RECT*, DWORD) override { EXIGE(!"a camada nao pode travar o que e do jogo"); return -1; }
    HRESULT UnlockRect() override { return -1; }
};

struct TexturaDoJogo : Contado<IDirect3DTexture9> {
    HRESULT GetSurfaceLevel(UINT, IDirect3DSurface9**) override { return D3DERR_NOTAVAILABLE; }
};

// O mapa onde o jogo desenha a cidade para o reflexo da água, e um shader que diz o que lê.
struct MapaDoJogo : TexturaDoJogo {
    struct FaceDoMapa : SuperficieDoJogo {
        MapaDoJogo* dona = nullptr;
        HRESULT GetContainer(REFIID, void** saida) override {
            dona->AddRef();
            *saida = static_cast<IDirect3DBaseTexture9*>(dona);
            return D3D_OK;
        }
    } face;
    MapaDoJogo() {
        face.dona = this;
        face.ajustar(640, 256);
        face.formato = D3DFMT_A16B16G16R16F;
    }
};
struct ShaderDoJogo : Contado<IDirect3DPixelShader9> {
    std::vector<uint32_t> codigo;
    HRESULT GetFunction(void* saida, UINT* bytes) override {
        if (saida) memcpy(saida, codigo.data(), codigo.size() * 4);
        *bytes = static_cast<UINT>(codigo.size() * 4);
        return D3D_OK;
    }
};

// O que um desenho de sombra usa: uma malha, o formato dela e um shader de vértices.
struct MalhaDoJogo : Contado<IDirect3DVertexBuffer9> {
    std::vector<float> v;
    DWORD uso = 8;  // D3DUSAGE_WRITEONLY
    int leituras = 0;
    bool travada = false;
    HRESULT GetDesc(D3DVERTEXBUFFER_DESC* d) override {
        *d = {};
        d->Usage = uso;
        d->Size = static_cast<UINT>(v.size() * 4);
        return D3D_OK;
    }
    HRESULT Lock(UINT de, UINT bytes, void** p, DWORD como) override {
        EXIGE(!travada && como == D3DLOCK_READONLY && de + bytes <= v.size() * 4);
        travada = true;
        ++leituras;
        *p = reinterpret_cast<char*>(v.data()) + de;
        return D3D_OK;
    }
    HRESULT Unlock() override { EXIGE(travada); travada = false; return D3D_OK; }
};
struct FormatoDoJogo : Contado<IDirect3DVertexDeclaration9> {
    std::vector<D3DVERTEXELEMENT9> partes;
    HRESULT GetDeclaration(D3DVERTEXELEMENT9* e, UINT* n) override {
        *n = static_cast<UINT>(partes.size());
        if (e) std::copy(partes.begin(), partes.end(), e);
        return D3D_OK;
    }
};
struct ShaderDeVertices : Contado<IDirect3DVertexShader9> {
    std::vector<uint32_t> codigo;
    HRESULT GetFunction(void* saida, UINT* bytes) override {
        if (saida) memcpy(saida, codigo.data(), codigo.size() * 4);
        *bytes = static_cast<UINT>(codigo.size() * 4);
        return D3D_OK;
    }
};

// A folha onde a camada pinta o painel antes de copiar. Mora na memória comum, não na placa.
struct Folha : DaCamada<IDirect3DSurface9>, Pontos {
    static constexpr UINT kSobra = 3;  // a placa pode guardar linhas mais largas que a imagem
    bool travada = false;
    Folha() { --g_na_placa; ++g_folhas; ++g_folhas_criadas; }
    ~Folha() override { EXIGE(!travada); ++g_na_placa; --g_folhas; }
    HRESULT GetDesc(D3DSURFACE_DESC* d) override { return descrever(*this, d); }
    HRESULT LockRect(D3DLOCKED_RECT* r, const RECT*, DWORD) override {
        EXIGE(!travada);
        travada = true;
        ++g_folhas_escritas;
        *r = {static_cast<int>((largura + kSobra) * 4), px.data()};
        return D3D_OK;
    }
    HRESULT UnlockRect() override { travada = false; return D3D_OK; }
};

// A cópia do quadro, que os efeitos leem. A face é parte da textura: vive enquanto ela viver.
struct Textura;
struct Face : IDirect3DSurface9 {
    Textura* dona = nullptr;
    HRESULT QueryInterface(REFIID, void**) override { return -1; }
    unsigned long AddRef() override;
    unsigned long Release() override;
    HRESULT GetDesc(D3DSURFACE_DESC* d) override;
    HRESULT LockRect(D3DLOCKED_RECT*, const RECT*, DWORD) override { return D3DERR_INVALIDCALL; }
    HRESULT UnlockRect() override { return D3DERR_INVALIDCALL; }
};
struct Textura : DaCamada<IDirect3DTexture9>, Pontos {
    Face face;
    Textura() { face.dona = this; }
    HRESULT GetSurfaceLevel(UINT nivel, IDirect3DSurface9** s) override {
        EXIGE(nivel == 0);
        AddRef();
        *s = &face;
        return D3D_OK;
    }
};
inline unsigned long Face::AddRef() { return dona->AddRef(); }
inline unsigned long Face::Release() { return dona->Release(); }
inline HRESULT Face::GetDesc(D3DSURFACE_DESC* d) { return descrever(*dona, d); }

// O relógio da placa. A resposta só chega dois quadros depois, como na vida real.
struct Placa;
struct Pergunta : DaCamada<IDirect3DQuery9> {
    Placa& placa;
    D3DQUERYTYPE tipo;
    UINT64 valor = 0;
    int pronta_no_quadro = 1 << 30;
    bool aberta = false;
    Pergunta(Placa& p, D3DQUERYTYPE t) : placa(p), tipo(t) {}
    HRESULT Issue(DWORD o_que) override;
    HRESULT GetData(void* saida, DWORD n, DWORD opcoes) override;
};

// Tudo que o jogo ajustou na placa. O teste compara antes e depois.
struct Ajuste {
    std::map<unsigned, DWORD> estados, amostragem;
    IDirect3DSurface9* alvos[4] = {};
    IDirect3DSurface9* profundidade = nullptr;
    IDirect3DBaseTexture9* textura = nullptr;
    IDirect3DVertexShader9* vs = nullptr;
    IDirect3DPixelShader9* ps = nullptr;
    IDirect3DVertexDeclaration9* formato = nullptr;
    DWORD fvf = 0;
    IDirect3DVertexBuffer9* vertices = nullptr;
    UINT inicio = 48, passo = 32, frequencia = 5;
    DWORD vista = 77;
    LONG recorte = 33;

    auto tudo() const {
        return std::tie(estados, amostragem, alvos[0], alvos[1], alvos[2], alvos[3], profundidade, textura, vs, ps, formato, fvf,
                        vertices, inicio, passo, frequencia, vista, recorte);
    }
    bool operator==(const Ajuste& o) const { return tudo() == o.tudo(); }
};

struct Placa;
struct Troca : IDirect3DSwapChain9 {  // a swap chain
    Placa& placa;
    int refs = 1;
    explicit Troca(Placa& p) : placa(p) {}
    HRESULT QueryInterface(REFIID, void**) override { return -1; }
    unsigned long AddRef() override { return ++refs; }
    unsigned long Release() override { return --refs; }
    HRESULT Present(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) override;
    HRESULT GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** s) override;
    HRESULT GetDevice(IDirect3DDevice9** d) override;
    HRESULT GetDisplayMode(D3DDISPLAYMODE* m) override;
    HRESULT GetPresentParameters(D3DPRESENT_PARAMETERS* p) override;
};

// Um shader nosso. A marca (a segunda palavra do código) diz qual é.
constexpr DWORD kMarcaDoAmpliar = 0x00504D0Au;
template <class T>
struct ShaderFalso : DaCamada<T> {
    DWORD marca = 0;
};

struct Placa : IDirect3DDevice9Ex {
    // ---- o que o teste escolhe
    bool tem_ex = false;         // responde ao pedido da versão Ex
    bool como_dxvk = false;      // o Present chama a swap chain por dentro
    HRESULT situacao = D3D_OK;   // resposta do TestCooperativeLevel
    HRESULT resposta = D3D_OK;   // resposta do Present
    double espera_ms = 4;        // quanto o Present demora
    double efeito_ms = 0.8;      // quanto a placa diz que os efeitos custaram
    bool nega_copia = false, nega_textura = false, nega_relogio = false, nega_leitura = false;
    bool calcular = false;       // executar de verdade a conta dos efeitos, ponto a ponto
    double custo_do_desenho_ms = 0;  // quanto um DrawIndexedPrimitive do jogo demora
    UINT nega_textura_de_largura = 0;  // recusa só texturas desta largura
    UINT recusa_reset_de_largura = 0;  // recusa o Reset para esta largura

    // ---- o que o teste confere
    int refs = 1, entregues = 0, copias = 0, desenhos = 0, mudancas = 0;
    int ampliacoes = 0, ampliacoes_simples = 0;  // pela curva, e pelo StretchRect
    D3DPRESENT_PARAMETERS ultimo_reset = {};
    bool cena_aberta = false;
    Ajuste ajuste;
    Troca troca{*this};
    SuperficieDoJogo tela, alvo, outro_alvo, profundidade;
    SuperficieDoJogo sombra;  // um alvo do jogo de outro tamanho e formato, para as etapas
    TexturaDoJogo textura;
    std::map<DWORD, IDirect3DBaseTexture9*> outras_texturas;  // ligadas pelo jogo nos outros lugares
    MapaDoJogo mapa;
    ShaderDoJogo ps_da_agua, ps_seco;
    UINT64 pontos_da_agua = 0;   // o que a placa responde
    int consultas_abertas = 0, vistos = 0;  // desenhos dentro de uma pergunta de pontos
    Contado<IDirect3DVertexShader9> vs;
    Contado<IDirect3DPixelShader9> ps;
    Contado<IDirect3DVertexDeclaration9> formato;
    Contado<IDirect3DVertexBuffer9> vertices;
    float ultimos_ajustes[4] = {};

    Placa(UINT largura, UINT altura) {
        for (auto* s : {&tela, &alvo, &outro_alvo, &profundidade}) s->ajustar(largura, altura);
        profundidade.uso = 2;
        sombra.ajustar(1024, 1024);
        sombra.formato = D3DFMT_R32F;
        for (unsigned i = 1; i <= 210; ++i) ajuste.estados[i] = 1000 + i;  // valores que a camada nunca usaria
        for (unsigned i = 1; i <= 13; ++i) ajuste.amostragem[i] = 500 + i;
        ajuste.alvos[0] = &alvo;
        ajuste.alvos[1] = &outro_alvo;
        ajuste.profundidade = &profundidade;
        ajuste.textura = &textura;
        ajuste.vs = &vs;
        ajuste.ps = &ps;
        ajuste.formato = &formato;
        ajuste.vertices = &vertices;
    }

    // Nada do jogo ficou com referência a mais ou a menos.
    bool referencias_em_dia() const {
        return g_emprestados == 0 && tela.refs == 1 && alvo.refs == 1 && outro_alvo.refs == 1 && profundidade.refs == 1 &&
               textura.refs == 1 && vs.refs == 1 && ps.refs == 1 && formato.refs == 1 && vertices.refs == 1 &&
               mapa.refs == 1 && mapa.face.refs == 1 && ps_da_agua.refs == 1 && ps_seco.refs == 1;
    }

    // ---- IUnknown e quadro
    HRESULT QueryInterface(REFIID qual, void** saida) override {
        *saida = nullptr;
        if (!tem_ex || qual.a != 0xb18b10ce) return static_cast<HRESULT>(0x80004002);
        AddRef();
        *saida = static_cast<IDirect3DDevice9Ex*>(this);
        return D3D_OK;
    }
    unsigned long AddRef() override { return ++refs; }
    unsigned long Release() override { return --refs; }
    HRESULT TestCooperativeLevel() override { return situacao; }
    HRESULT GetSwapChain(UINT, IDirect3DSwapChain9** s) override { troca.AddRef(); *s = &troca; return D3D_OK; }
    HRESULT GetBackBuffer(UINT, UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** s) override { tela.AddRef(); *s = &tela; return D3D_OK; }
    HRESULT GetDisplayMode(UINT, D3DDISPLAYMODE* m) override {
        *m = {tela.largura, tela.altura, 60, D3DFMT_X8R8G8B8};
        return D3D_OK;
    }
    HRESULT Reset(D3DPRESENT_PARAMETERS* p) override {
        ultimo_reset = *p;
        // O Direct3D recusa se sobrar qualquer coisa nossa na placa.
        if (g_na_placa != 0 || g_emprestados != 0) return D3DERR_INVALIDCALL;
        if (recusa_reset_de_largura && p->BackBufferWidth == recusa_reset_de_largura) return D3DERR_INVALIDCALL;
        for (auto* s : {&tela, &alvo, &outro_alvo, &profundidade}) s->ajustar(p->BackBufferWidth, p->BackBufferHeight);
        ajuste.alvos[0] = &tela;  // como o Direct3D: o alvo volta a ser a tela
        return D3D_OK;
    }
    HRESULT entregar() {
        EXIGE(!cena_aberta);
        ++entregues;
        g_falso.relogio_ms += espera_ms;
        return resposta;
    }
    HRESULT Present(const RECT*, const RECT*, HWND, const RGNDATA*) override {
        return como_dxvk ? static_cast<IDirect3DSwapChain9&>(troca).Present(nullptr, nullptr, nullptr, nullptr, 0) : entregar();
    }
    HRESULT PresentEx(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) override { return entregar(); }
    HRESULT BeginScene() override {
        if (cena_aberta) return D3DERR_INVALIDCALL;
        cena_aberta = true;
        return D3D_OK;
    }
    HRESULT EndScene() override {
        if (!cena_aberta) return D3DERR_INVALIDCALL;
        cena_aberta = false;
        return D3D_OK;
    }

    // ---- criar
    HRESULT GetRenderTargetData(IDirect3DSurface9* de, IDirect3DSurface9* para) override {
        auto* face = dynamic_cast<Face*>(de);  // a tela de mentira da escala é uma textura
        auto* o = face ? static_cast<Pontos*>(face->dona) : dynamic_cast<Pontos*>(de);
        auto* f = dynamic_cast<Folha*>(para);
        EXIGE(o && f && o->largura == f->largura && o->altura == f->altura);
        for (UINT y = 0; y < o->altura; ++y) memcpy(&f->px[y * (f->largura + Folha::kSobra)], &o->px[y * o->largura], o->largura * 4);
        return D3D_OK;
    }
    HRESULT CreateOffscreenPlainSurface(UINT l, UINT a, D3DFORMAT f, D3DPOOL onde, IDirect3DSurface9** s, HANDLE* h) override {
        EXIGE(l && a && onde == D3DPOOL_SYSTEMMEM && !h);
        auto* folha = new Folha;
        folha->ajustar(l, a, Folha::kSobra);
        folha->formato = f;
        *s = folha;
        return D3D_OK;
    }
    HRESULT CreateTexture(UINT l, UINT a, UINT niveis, DWORD uso, D3DFORMAT f, D3DPOOL onde, IDirect3DTexture9** t, HANDLE* h) override {
        EXIGE(niveis == 1 && uso == D3DUSAGE_RENDERTARGET && onde == D3DPOOL_DEFAULT && !h);
        *t = nullptr;
        if (nega_textura || (nega_textura_de_largura && l == nega_textura_de_largura)) return D3DERR_INVALIDCALL;
        auto* nova = new Textura;
        nova->ajustar(l, a);
        nova->formato = f;
        *t = nova;
        return D3D_OK;
    }
    template <class T>
    HRESULT criar_shader(const DWORD* codigo, DWORD versao, T** s) {
        EXIGE(reinterpret_cast<uintptr_t>(codigo) % 4 == 0 && codigo[0] == versao);  // alinhado, e do modelo 3
        auto* novo = new ShaderFalso<T>;
        novo->marca = codigo[1];
        *s = novo;
        return D3D_OK;
    }
    HRESULT CreateVertexShader(const DWORD* c, IDirect3DVertexShader9** s) override { return criar_shader(c, 0xFFFE0300, s); }
    HRESULT CreatePixelShader(const DWORD* c, IDirect3DPixelShader9** s) override { return criar_shader(c, 0xFFFF0300, s); }
    HRESULT CreateVertexDeclaration(const D3DVERTEXELEMENT9* e, IDirect3DVertexDeclaration9** s) override {
        for (int i = 0; i < 3; ++i) {
            EXIGE(e[i].Stream == 0 && e[i].Offset == 16 * i && e[i].Type == D3DDECLTYPE_FLOAT4);
            EXIGE(e[i].Usage == (i ? D3DDECLUSAGE_TEXCOORD : D3DDECLUSAGE_POSITION) && e[i].UsageIndex == (i == 2));
        }
        EXIGE(e[3].Stream == 0xFF);
        *s = new DaCamada<IDirect3DVertexDeclaration9>;
        return D3D_OK;
    }
    HRESULT CreateQuery(D3DQUERYTYPE tipo, IDirect3DQuery9** p) override {
        *p = nullptr;
        if (nega_relogio) return D3DERR_NOTAVAILABLE;
        *p = new Pergunta(*this, tipo);
        return D3D_OK;
    }

    // ---- copiar
    HRESULT UpdateSurface(IDirect3DSurface9* de, const RECT* r, IDirect3DSurface9* para, const POINT* onde) override {
        const Folha& f = *static_cast<Folha*>(de);
        EXIGE(!r && para == &tela && !f.travada);
        if (nega_copia || f.formato != tela.formato) return D3DERR_INVALIDCALL;
        EXIGE(onde->x >= 0 && onde->y >= 0 && onde->x + f.largura <= tela.largura && onde->y + f.altura <= tela.altura);
        for (UINT y = 0; y < f.altura; ++y) {
            memcpy(&tela.px[(onde->y + y) * tela.largura + onde->x], &f.px[y * (f.largura + Folha::kSobra)], f.largura * 4);
        }
        ++copias;
        return D3D_OK;
    }
    HRESULT StretchRect(IDirect3DSurface9* de, const RECT* a, IDirect3DSurface9* para, const RECT* b, D3DTEXTUREFILTERTYPE filtro) override {
        if (de == &mapa.face) return anotar("StretchRect");  // do jogo
        if (para == &tela) {
            // A ampliação simples da escala: do quadro do jogo para a tela, sem a curva.
            const Textura& f = *static_cast<Face*>(de)->dona;
            EXIGE(!a && !b && filtro == D3DTEXF_LINEAR && f.largura < tela.largura);
            for (UINT y = 0; y < tela.altura; ++y) {
                for (UINT x = 0; x < tela.largura; ++x) {
                    tela.px[y * tela.largura + x] = f.px[(y * f.altura / tela.altura) * f.largura + x * f.largura / tela.largura];
                }
            }
            ++ampliacoes_simples;
            return D3D_OK;
        }
        Textura& t = *static_cast<Face*>(para)->dona;
        EXIGE(de == &tela && !a && !b && filtro == D3DTEXF_NONE);
        EXIGE(t.largura == tela.largura && t.altura == tela.altura && t.formato == tela.formato);
        t.px = tela.px;
        return D3D_OK;
    }

    // ---- ajustes: cada Set conta como mudança, cada Get empresta uma referência
    template <class T>
    static HRESULT emprestar(T* t, T** saida) {
        if (t) t->AddRef();
        *saida = t;
        return D3D_OK;
    }
    template <class T, class U>
    HRESULT mudar(T& onde, U valor) {
        ++mudancas;
        onde = valor;
        return D3D_OK;
    }
    HRESULT SetRenderTarget(DWORD i, IDirect3DSurface9* s) override {
        if (i == 0 && !s) return D3DERR_INVALIDCALL;
        if (i == 0) ajuste.vista = ajuste.recorte = 1;  // trocar o alvo mexe nos dois
        return mudar(ajuste.alvos[i], s);
    }
    HRESULT GetRenderTarget(DWORD i, IDirect3DSurface9** s) override {
        emprestar(ajuste.alvos[i], s);
        return *s ? D3D_OK : D3DERR_INVALIDCALL;
    }
    HRESULT SetDepthStencilSurface(IDirect3DSurface9* s) override { return mudar(ajuste.profundidade, s); }
    HRESULT GetDepthStencilSurface(IDirect3DSurface9** s) override { return emprestar(ajuste.profundidade, s); }
    HRESULT SetViewport(const D3DVIEWPORT9* v) override { return mudar(ajuste.vista, v->X); }
    HRESULT GetViewport(D3DVIEWPORT9* v) override { *v = {ajuste.vista, 0, 1024, 1024, 0, 1}; return D3D_OK; }
    HRESULT SetScissorRect(const RECT* r) override { return mudar(ajuste.recorte, r->left); }
    HRESULT GetScissorRect(RECT* r) override { r->left = ajuste.recorte; return D3D_OK; }
    HRESULT SetRenderState(D3DRENDERSTATETYPE q, DWORD v) override { return mudar(ajuste.estados[q], v); }
    HRESULT GetRenderState(D3DRENDERSTATETYPE q, DWORD* v) override {
        if (nega_leitura) return D3DERR_INVALIDCALL;
        *v = ajuste.estados.at(q);
        return D3D_OK;
    }
    HRESULT SetSamplerState(DWORD i, D3DSAMPLERSTATETYPE q, DWORD v) override { EXIGE(i == 0); return mudar(ajuste.amostragem[q], v); }
    HRESULT GetSamplerState(DWORD i, D3DSAMPLERSTATETYPE q, DWORD* v) override { if (i || !ajuste.amostragem.count(q)) return D3DERR_INVALIDCALL; *v = ajuste.amostragem.at(q); return D3D_OK; }
    HRESULT SetTexture(DWORD i, IDirect3DBaseTexture9* t) override { if (i) { EXIGE(!t || t == &mapa); outras_texturas[i] = t; return D3D_OK; } return mudar(ajuste.textura, t); }
    HRESULT GetTexture(DWORD i, IDirect3DBaseTexture9** t) override { if (i) return emprestar(outras_texturas[i], t); return emprestar(ajuste.textura, t); }
    HRESULT SetVertexShader(IDirect3DVertexShader9* s) override { return mudar(ajuste.vs, s); }
    HRESULT GetVertexShader(IDirect3DVertexShader9** s) override { return emprestar(ajuste.vs, s); }
    HRESULT SetPixelShader(IDirect3DPixelShader9* s) override { return mudar(ajuste.ps, s); }
    HRESULT GetPixelShader(IDirect3DPixelShader9** s) override { return emprestar(ajuste.ps, s); }
    HRESULT SetFVF(DWORD f) override { ajuste.formato = nullptr; return mudar(ajuste.fvf, f); }
    HRESULT GetFVF(DWORD* f) override { *f = ajuste.fvf; return D3D_OK; }
    HRESULT SetVertexDeclaration(IDirect3DVertexDeclaration9* f) override { ajuste.fvf = 0; return mudar(ajuste.formato, f); }
    HRESULT GetVertexDeclaration(IDirect3DVertexDeclaration9** f) override { return emprestar(ajuste.formato, f); }
    HRESULT SetStreamSource(UINT i, IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) override {
        EXIGE(i == 0);
        ajuste.inicio = inicio;
        ajuste.passo = passo;
        return mudar(ajuste.vertices, b);
    }
    HRESULT GetStreamSource(UINT i, IDirect3DVertexBuffer9** b, UINT* inicio, UINT* passo) override {
        if (i) return D3DERR_INVALIDCALL;
        *inicio = ajuste.inicio;
        *passo = ajuste.passo;
        return emprestar(ajuste.vertices, b);
    }
    HRESULT SetStreamSourceFreq(UINT i, UINT f) override { EXIGE(i == 0); return mudar(ajuste.frequencia, f); }
    HRESULT GetStreamSourceFreq(UINT i, UINT* f) override { if (i) return D3DERR_INVALIDCALL; *f = ajuste.frequencia; return D3D_OK; }

    // ---- o que o jogo chama e a camada não usa: só conta
    std::map<std::string, int> do_jogo;
    IDirect3DVertexBuffer9* proximo_buffer = nullptr;  // o que o CreateVertexBuffer entrega
    HRESULT anotar(const char* nome, double ms = 0) {
        ++do_jogo[nome];
        g_falso.relogio_ms += ms;
        return D3D_OK;
    }
    HRESULT DrawPrimitive(D3DPRIMITIVETYPE, UINT, UINT) override { return anotar("DrawPrimitive"); }
    HRESULT DrawIndexedPrimitive(D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT) override {
        vistos += consultas_abertas;
        return anotar("DrawIndexedPrimitive", custo_do_desenho_ms);
    }
    HRESULT DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT) override {
        return anotar("DrawIndexedPrimitiveUP");
    }
    HRESULT SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE, DWORD) override { return anotar("SetTextureStageState"); }
    float constantes[256][4] = {};
    HRESULT SetVertexShaderConstantF(UINT de, const float* v, UINT n) override {
        if (v) memcpy(constantes[de], v, n * 16);
        return anotar("SetVertexShaderConstantF");
    }
    HRESULT GetVertexShaderConstantF(UINT de, float* v, UINT n) override { memcpy(v, constantes[de], n * 16); return D3D_OK; }
    HRESULT BeginStateBlock() override { return anotar("BeginStateBlock"); }
    HRESULT SetVertexShaderConstantI(UINT, const int*, UINT) override { return anotar("SetVertexShaderConstantI"); }
    HRESULT SetVertexShaderConstantB(UINT, const BOOL*, UINT) override { return anotar("SetVertexShaderConstantB"); }
    HRESULT SetPixelShaderConstantF(UINT, const float*, UINT) override { return anotar("SetPixelShaderConstantF"); }
    HRESULT SetPixelShaderConstantI(UINT, const int*, UINT) override { return anotar("SetPixelShaderConstantI"); }
    HRESULT SetPixelShaderConstantB(UINT, const BOOL*, UINT) override { return anotar("SetPixelShaderConstantB"); }
    HRESULT SetIndices(IDirect3DIndexBuffer9*) override { return anotar("SetIndices"); }
    HRESULT SetTransform(D3DTRANSFORMSTATETYPE, const D3DMATRIX*) override { return anotar("SetTransform"); }
    HRESULT Clear(DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD) override { return anotar("Clear"); }
    HRESULT UpdateTexture(IDirect3DBaseTexture9*, IDirect3DBaseTexture9*) override { return anotar("UpdateTexture"); }
    HRESULT CreateCubeTexture(UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9** t, HANDLE*) override {
        if (t) *t = nullptr;
        return anotar("CreateCubeTexture", 2);
    }
    HRESULT CreateVertexBuffer(UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9** b, HANDLE*) override {
        if (b) *b = proximo_buffer;
        return anotar("CreateVertexBuffer", 2);  // carregar demora: é o que outras threads do jogo fazem
    }
    HRESULT CreateIndexBuffer(UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9** b, HANDLE*) override {
        if (b) *b = nullptr;
        return anotar("CreateIndexBuffer", 2);
    }

    // ---- desenhar
    HRESULT DrawPrimitiveUP(D3DPRIMITIVETYPE tipo, UINT n, const void* dados, UINT passo) override {
        EXIGE(cena_aberta && tipo == D3DPT_TRIANGLELIST && n == 1 && passo == 48);
        // A placa tem que estar pronta: só a tela como alvo, e nada que corte ou misture o desenho.
        EXIGE(ajuste.alvos[0] == &tela && !ajuste.alvos[1] && !ajuste.alvos[2] && !ajuste.alvos[3] && !ajuste.profundidade);
        EXIGE(ajuste.vs && ajuste.vs != &vs && ajuste.ps && ajuste.ps != &ps && ajuste.formato && ajuste.formato != &formato);
        EXIGE(ajuste.frequencia == 1 && ajuste.vista == 1);
        for (auto [qual, valor] : std::initializer_list<std::pair<unsigned, DWORD>>{
                 {D3DRS_ZENABLE, 0}, {D3DRS_ZWRITEENABLE, 0}, {D3DRS_ALPHATESTENABLE, 0}, {D3DRS_ALPHABLENDENABLE, 0},
                 {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_FILLMODE, D3DFILL_SOLID}, {D3DRS_STENCILENABLE, 0}, {D3DRS_FOGENABLE, 0},
                 {D3DRS_SCISSORTESTENABLE, 0}, {D3DRS_CLIPPLANEENABLE, 0}, {D3DRS_SRGBWRITEENABLE, 0}, {D3DRS_COLORWRITEENABLE, 7}}) {
            EXIGE(ajuste.estados[qual] == valor);
        }
        auto* shader = dynamic_cast<ShaderFalso<IDirect3DPixelShader9>*>(ajuste.ps);
        EXIGE(shader);
        const bool ampliar = shader->marca == kMarcaDoAmpliar;
        // Ampliar lê misturando os pontos vizinhos; os efeitos sozinhos leem ponto a ponto.
        const DWORD filtro = ampliar ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        EXIGE(ajuste.amostragem[D3DSAMP_ADDRESSU] == D3DTADDRESS_CLAMP && ajuste.amostragem[D3DSAMP_ADDRESSV] == D3DTADDRESS_CLAMP);
        EXIGE(ajuste.amostragem[D3DSAMP_MINFILTER] == filtro && ajuste.amostragem[D3DSAMP_MAGFILTER] == filtro);
        auto* t = dynamic_cast<Textura*>(ajuste.textura);
        EXIGE(t && "tem que ler da copia, e nao da tela");
        EXIGE(ampliar == (t->largura != tela.largura || t->altura != tela.altura));
        const float* v = static_cast<const float*>(dados);
        memcpy(ultimos_ajustes, v + 8, sizeof ultimos_ajustes);
        if (calcular) ampliar ? executar_ampliado(*t, v) : executar(*t, v);
        if (ampliar) ++ampliacoes;
        ajuste.vertices = nullptr;  // é o que o DrawPrimitiveUP de verdade faz
        ajuste.inicio = ajuste.passo = 0;
        ++desenhos;
        return D3D_OK;
    }

private:
    static hlsl::float3 cor_de(uint32_t p) {
        return hlsl::float3(static_cast<float>(p >> 16 & 0xFF) / 255, static_cast<float>(p >> 8 & 0xFF) / 255,
                            static_cast<float>(p & 0xFF) / 255);
    }
    static uint32_t byte(float c) { return static_cast<uint32_t>(std::lround(std::fmin(std::fmax(c, 0.f), 1.f) * 255)); }

    // A escala: faz o papel da placa no pixels_ampliados do efeitos.hlsl, com a leitura suave de verdade
    // (mistura dos 4 pontos em volta, presa nas bordas).
    void executar_ampliado(const Textura& t, const float* v) {
        const float l = static_cast<float>(tela.largura), a = static_cast<float>(tela.altura);
        const float tl = static_cast<float>(t.largura), ta = static_cast<float>(t.altura);
        EXIGE(perto(v[6], 1 / tl, 1e-7) && perto(v[7], 1 / ta, 1e-7));  // o tamanho de um ponto do quadro do jogo
        const auto ponto = [&](int x, int y) {
            x = std::min(std::max(x, 0), static_cast<int>(t.largura) - 1);
            y = std::min(std::max(y, 0), static_cast<int>(t.altura) - 1);
            return cor_de(t.px[static_cast<size_t>(y) * t.largura + x]);
        };
        const auto ler = [&](float u, float w) {
            const float x = u * tl - 0.5f, y = w * ta - 0.5f;
            const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
            const float fx = x - static_cast<float>(x0), fy = y - static_cast<float>(y0);
            return hlsl::lerp(hlsl::lerp(ponto(x0, y0), ponto(x0 + 1, y0), fx), hlsl::lerp(ponto(x0, y0 + 1), ponto(x0 + 1, y0 + 1), fx), fy);
        };
        const auto em_tela_x = [&](int i) { return (v[i * 12] + 1) * l / 2; };
        const auto em_tela_y = [&](int i) { return (1 - v[i * 12 + 1]) * a / 2; };
        const float du = (v[12 + 4] - v[4]) / (em_tela_x(1) - em_tela_x(0)), dv = (v[24 + 5] - v[5]) / (em_tela_y(2) - em_tela_y(0));
        for (int y = 0; y < static_cast<int>(tela.altura); ++y) {
            for (int x = 0; x < static_cast<int>(tela.largura); ++x) {
                const float uu = v[4] + (static_cast<float>(x) - em_tela_x(0)) * du, ww = v[5] + (static_cast<float>(y) - em_tela_y(0)) * dv;
                // O centro do ponto (x, y) da tela lê (x + 0,5) / largura: o mesmo lugar da imagem.
                EXIGE(perto(uu * l, x + 0.5, 0.01) && perto(ww * a, y + 0.5, 0.01));
                // Catmull-Rom com 9 leituras suaves, como no efeitos.hlsl.
                const float px = uu * tl - 0.5f, py = ww * ta - 0.5f;
                const float bx = std::floor(px), by = std::floor(py), fx = px - bx, fy = py - by;
                const float w0[2] = {hlsl::peso_cr0(fx), hlsl::peso_cr0(fy)}, w1[2] = {hlsl::peso_cr1(fx), hlsl::peso_cr1(fy)};
                const float w2[2] = {hlsl::peso_cr2(fx), hlsl::peso_cr2(fy)}, w3[2] = {hlsl::peso_cr3(fx), hlsl::peso_cr3(fy)};
                const float w12[2] = {w1[0] + w2[0], w1[1] + w2[1]};
                const float xs[3] = {(bx - 0.5f) / tl, (bx + 0.5f + w2[0] / w12[0]) / tl, (bx + 2.5f) / tl};
                const float ys[3] = {(by - 0.5f) / ta, (by + 0.5f + w2[1] / w12[1]) / ta, (by + 2.5f) / ta};
                const float wx[3] = {w0[0], w12[0], w3[0]}, wy[3] = {w0[1], w12[1], w3[1]};
                hlsl::float3 soma(0, 0, 0);
                for (int j = 0; j < 3; ++j) {
                    for (int i = 0; i < 3; ++i) soma = soma + ler(xs[i], ys[j]) * (wx[i] * wy[j]);
                }
                const hlsl::float3 centro = hlsl::saturate(soma);
                const hlsl::float3 cor = hlsl::colorir(hlsl::realcar(centro, ler(uu, ww - v[7]), ler(uu, ww + v[7]), ler(uu - v[6], ww),
                                                                     ler(uu + v[6], ww), v[8]),
                                                       v[9], v[10], v[11]);
                uint32_t& p = tela.px[static_cast<size_t>(y) * tela.largura + x];
                p = (p & 0xFF000000) | byte(cor.r) << 16 | byte(cor.g) << 8 | byte(cor.b);
            }
        }
    }

    // Faz o papel da placa: anda pelos pontos, acha onde cada um lê e roda a conta do efeitos.hlsl.
    void executar(const Textura& t, const float* v) {
        const float l = static_cast<float>(tela.largura), a = static_cast<float>(tela.altura);
        const auto em_tela_x = [&](int i) { return (v[i * 12] + 1) * l / 2; };
        const auto em_tela_y = [&](int i) { return (1 - v[i * 12 + 1]) * a / 2; };
        // Triângulo retângulo: do canto 0 ao 1 só anda x, do 0 ao 2 só anda y.
        const float du = (v[12 + 4] - v[4]) / (em_tela_x(1) - em_tela_x(0)), dv = (v[24 + 5] - v[5]) / (em_tela_y(2) - em_tela_y(0));
        for (int y = 0; y < static_cast<int>(tela.altura); ++y) {
            for (int x = 0; x < static_cast<int>(tela.largura); ++x) {
                // No Direct3D 9 o centro do ponto (x, y) é exatamente (x, y).
                const float u = v[4] + (static_cast<float>(x) - em_tela_x(0)) * du, w = v[5] + (static_cast<float>(y) - em_tela_y(0)) * dv;
                EXIGE(perto(u * l, x + 0.5, 0.01) && perto(w * a, y + 0.5, 0.01));  // lê o próprio ponto, sem borrar
                const auto ler = [&](float uu, float ww) {
                    const int lx = std::min(std::max(static_cast<int>(std::floor(uu * l)), 0), static_cast<int>(l) - 1);
                    const int ly = std::min(std::max(static_cast<int>(std::floor(ww * a)), 0), static_cast<int>(a) - 1);
                    const uint32_t p = t.px[static_cast<size_t>(ly) * t.largura + lx];
                    return hlsl::float3(static_cast<float>(p >> 16 & 0xFF) / 255, static_cast<float>(p >> 8 & 0xFF) / 255, static_cast<float>(p & 0xFF) / 255);
                };
                const hlsl::float3 cor = hlsl::colorir(
                    hlsl::realcar(ler(u, w), ler(u, w - v[7]), ler(u, w + v[7]), ler(u - v[6], w), ler(u + v[6], w), v[8]), v[9], v[10], v[11]);
                const auto byte = [](float c) { return static_cast<uint32_t>(std::lround(c * 255)); };
                uint32_t& p = tela.px[static_cast<size_t>(y) * tela.largura + x];
                p = (p & 0xFF000000) | byte(cor.r) << 16 | byte(cor.g) << 8 | byte(cor.b);
            }
        }
    }
};

inline HRESULT Troca::Present(const RECT*, const RECT*, HWND, const RGNDATA*, DWORD) { return placa.entregar(); }
inline HRESULT Troca::GetBackBuffer(UINT, D3DBACKBUFFER_TYPE, IDirect3DSurface9** s) { return placa.GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, s); }
inline HRESULT Troca::GetDevice(IDirect3DDevice9** d) { placa.AddRef(); *d = &placa; return D3D_OK; }
inline HRESULT Troca::GetDisplayMode(D3DDISPLAYMODE* m) { return placa.GetDisplayMode(0, m); }
inline HRESULT Troca::GetPresentParameters(D3DPRESENT_PARAMETERS* p) {
    *p = {};
    p->BackBufferWidth = placa.tela.largura;
    p->BackBufferHeight = placa.tela.altura;
    return D3D_OK;
}

inline HRESULT Pergunta::Issue(DWORD o_que) {
    EXIGE(o_que == D3DISSUE_END || tipo == D3DQUERYTYPE_TIMESTAMPDISJOINT || tipo == D3DQUERYTYPE_OCCLUSION);
    if (tipo == D3DQUERYTYPE_OCCLUSION) placa.consultas_abertas += o_que == D3DISSUE_BEGIN ? 1 : -1;
    if (o_que == D3DISSUE_BEGIN) {
        EXIGE(!aberta);
        aberta = true;
        return D3D_OK;
    }
    aberta = false;
    // 1 GHz. Depois de desenhar, o relógio está `efeito_ms` na frente.
    valor = tipo == D3DQUERYTYPE_TIMESTAMPFREQ ? 1000000000ull
            : tipo == D3DQUERYTYPE_TIMESTAMP   ? static_cast<UINT64>((g_falso.relogio_ms + placa.desenhos * placa.efeito_ms) * 1e6)
                                               : 0;
    if (tipo == D3DQUERYTYPE_OCCLUSION) valor = placa.pontos_da_agua;
    pronta_no_quadro = placa.entregues + 2;
    return S_OK;
}
inline HRESULT Pergunta::GetData(void* saida, DWORD n, DWORD opcoes) {
    EXIGE(opcoes == 0 && !aberta && "perguntar nunca pode forcar a placa");
    if (placa.entregues < pronta_no_quadro) return S_FALSE;
    memcpy(saida, &valor, n);
    return S_OK;
}

// O Direct3D, que cria as placas.
struct Direct3DFalso : IDirect3D9Ex {
    UINT largura = 1920, altura = 1080;  // a tela, quando o jogo não diz o tamanho
    D3DDISPLAYMODE area_de_trabalho = {1920, 1080, 60, D3DFMT_X8R8G8B8};
    UINT recusa_largura = 0;  // recusa criar uma placa com esta largura
    D3DPRESENT_PARAMETERS ultimo_pp = {};
    bool nega = false, como_dxvk = false;
    Placa* ultima = nullptr;
    Placa* (*fabrica)(UINT, UINT) = nullptr;  // para o teste trocar a placa por outra
    void (*ao_criar)(IDirect3DDevice9*) = nullptr;  // outro programa, que vigia toda placa nova
    HRESULT QueryInterface(REFIID, void**) override { return -1; }
    unsigned long AddRef() override { return 1; }
    unsigned long Release() override { return 1; }
    HRESULT GetAdapterDisplayMode(UINT, D3DDISPLAYMODE* m) override {
        *m = area_de_trabalho;
        return D3D_OK;
    }
    HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS* p, IDirect3DDevice9** d) override {
        ultimo_pp = *p;
        if (nega || (recusa_largura && p->BackBufferWidth == recusa_largura)) return D3DERR_INVALIDCALL;
        // Sem tamanho, como em janela: o da janela.
        if (p->BackBufferWidth == 0 || p->BackBufferHeight == 0) {
            p->BackBufferWidth = largura;
            p->BackBufferHeight = altura;
        }
        const UINT l = p->BackBufferWidth, a = p->BackBufferHeight;
        ultima = fabrica ? fabrica(l, a) : new Placa(l, a);
        ultima->como_dxvk = como_dxvk;
        *d = ultima;
        if (ao_criar) ao_criar(*d);
        return D3D_OK;
    }
    HRESULT CreateDeviceEx(UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS*, D3DDISPLAYMODEEX*, IDirect3DDevice9Ex** d) override {
        *d = ultima = new Placa(largura, altura);
        return D3D_OK;
    }
};
inline Direct3DFalso g_d3d;
