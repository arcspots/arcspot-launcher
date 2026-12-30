// O que o jogo cria e segura: texturas, superfícies, buffers, shaders, formatos de vértice e perguntas, com as
// mesmas regras do Direct3D 9, por cima do motor ao vivo.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <utility>

#include "../vivo.h"

namespace arc {

class Dispositivo;

void anotar(const std::string& linha);           // no arcspot\motor.log
void anotar(const std::vector<std::string>& linhas);  // todas de uma vez
HRESULT falta(const char* o_que);                // anota uma vez, e devolve D3DERR_INVALIDCALL
void notar(const char* o_que);                   // anota uma vez algo que não é uma falta, mas ajuda a entender o jogo

// A tranca do device. Com uma thread só é quase de graça; a mesma thread pode entrar de novo. Quem carrega o mapa
// em outra thread não fica para trás: quem sai dá a vez a quem está esperando há mais tempo.
class Trinco {
public:
    Trinco() : aviso_(CreateEventW(nullptr, FALSE, FALSE, nullptr)) {}
    Trinco(const Trinco&) = delete;
    Trinco& operator=(const Trinco&) = delete;
    ~Trinco() { CloseHandle(aviso_); }
    void entrar() {
        const DWORD eu = GetCurrentThreadId();
        if (dono_.load(std::memory_order_relaxed) == eu) {
            ++vezes_;
            return;
        }
        for (unsigned n = 0; n < 2000 && dar_a_vez_.load(std::memory_order_relaxed); ++n) YieldProcessor();
        bool entrou = tentar(eu);
        for (unsigned n = 0; n < 200 && !entrou; ++n) {
            YieldProcessor();
            entrou = tentar(eu);
        }
        if (!entrou) {
            esperando_.fetch_add(1);
            while (!tentar(eu)) WaitForSingleObject(aviso_, 1);
            esperando_.fetch_sub(1);
            dar_a_vez_.store(false, std::memory_order_relaxed);
        }
        vezes_ = 1;
    }
    void sair() {
        if (--vezes_) return;
        const bool alguem = esperando_.load(std::memory_order_relaxed) != 0;
        if (alguem) dar_a_vez_.store(true, std::memory_order_relaxed);
        dono_.store(0, std::memory_order_release);
        if (alguem) SetEvent(aviso_);
    }

private:
    bool tentar(DWORD eu) {
        DWORD ninguem = 0;
        return dono_.load(std::memory_order_relaxed) == 0 && dono_.compare_exchange_strong(ninguem, eu, std::memory_order_acquire, std::memory_order_relaxed);
    }
    std::atomic<DWORD> dono_{0};
    std::atomic<unsigned> esperando_{0};
    std::atomic<bool> dar_a_vez_{false};
    unsigned vezes_ = 0;
    const HANDLE aviso_;
};
struct Dentro {
    Trinco& t;
    explicit Dentro(Trinco& qual) : t(qual) { t.entrar(); }
    explicit Dentro(Dispositivo* d);
    Dentro(const Dentro&) = delete;
    Dentro& operator=(const Dentro&) = delete;
    ~Dentro() { t.sair(); }
};

// As contagens de um objeto: as do jogo, e as nossas, de quando ele está ligado no device.
class Filho {
public:
    explicit Filho(Dispositivo* d, bool do_jogo = true);  // falso: outro objeto conta por este
    Filho(const Filho&) = delete;
    Filho& operator=(const Filho&) = delete;
    virtual ~Filho() = default;
    ULONG mais();
    ULONG menos();
    void prender() { ++presos_; }  // com a tranca do device
    void soltar() {
        if (--presos_ == 0 && n_ == 0) delete this;
    }
    uint32_t presos() const { return presos_; }
    Dispositivo* device() const { return d_; }

protected:
    Dispositivo* const d_;

private:
    std::atomic<ULONG> n_;
    uint32_t presos_ = 0;
};

// As funções que todo recurso tem, quase todas sem uso em jogos.
#define ARC_IUNKNOWN(...)                                                                    \
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID qual, void** saida) override {           \
        if (!saida) return E_POINTER;                                                        \
        for (const IID* i : {&IID_IUnknown, __VA_ARGS__}) {                                  \
            if (qual != *i) continue;                                                        \
            *saida = this;                                                                   \
            AddRef();                                                                        \
            return S_OK;                                                                     \
        }                                                                                    \
        *saida = nullptr;                                                                    \
        return E_NOINTERFACE;                                                                \
    }
#define ARC_CONTAGEM                                                                         \
    ULONG STDMETHODCALLTYPE AddRef() override { return mais(); }                             \
    ULONG STDMETHODCALLTYPE Release() override { return menos(); }
#define ARC_RECURSO(tipo)                                                                    \
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(device(), saida); } \
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID qual, const void* p, DWORD n, DWORD jeito) override { return particular_.por(qual, p, n, jeito); } \
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID qual, void* p, DWORD* n) override { return particular_.pegar(qual, p, n); } \
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID qual) override { return particular_.tirar(qual); } \
    DWORD STDMETHODCALLTYPE SetPriority(DWORD p) override { return std::exchange(prioridade_, p); } \
    DWORD STDMETHODCALLTYPE GetPriority() override { return prioridade_; }                   \
    void STDMETHODCALLTYPE PreLoad() override {}                                             \
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return tipo; }                    \
    Particular particular_;                                                                  \
    DWORD prioridade_ = 0;

HRESULT entregar_device(Dispositivo* d, IDirect3DDevice9** saida);

// Dados que o jogo, ou um mod, pendura num recurso.
class Particular {
public:
    HRESULT por(REFGUID qual, const void* p, DWORD n, DWORD jeito);
    HRESULT pegar(REFGUID qual, void* p, DWORD* n) const;
    HRESULT tirar(REFGUID qual);
    Particular() = default;
    Particular(const Particular&) = delete;
    Particular& operator=(const Particular&) = delete;
    ~Particular();

private:
    struct Dado {
        GUID qual;
        std::vector<uint8_t> bytes;
        IUnknown* objeto;
    };
    std::vector<Dado> dados_;
};

// ---------------------------------------------------------------- imagens

struct Caixinha {  // um pedaço de uma imagem, em pontos
    uint32_t x0, y0, z0, x1, y1, z1;
};

// O que está por trás de texturas e superfícies: onde os pontos moram, e como o jogo mexe neles.
class Corpo {
public:
    Corpo(Vivo& vivo, const Recurso& r, bool so_na_memoria);
    Corpo(const Corpo&) = delete;
    Corpo& operator=(const Corpo&) = delete;
    ~Corpo();

    Vivo& vivo;
    const Recurso r;
    uint32_t id = 0;            // no motor; zero nas que só moram na memória
    uint32_t ligados = 0;       // em quantos lugares do device está ligada
    uint64_t usada = 0;         // a última fatia que pode ter lido
    bool pode_travar = true;

    struct Parte {
        std::vector<uint8_t> copia;  // na memória: sempre, ou depois que o jogo quis ler ou mexer num pedaço
        bool cheia = false, mudou = false, travada = false, so_ler = false;
        Caixinha onde = {};
        Vivo::Recado recado;
    };
    std::vector<Parte> partes;  // por face, e dentro dela por nível

    bool na_memoria() const { return !id; }
    uint32_t largura(uint32_t nivel) const { return no_nivel(r.largura, nivel); }
    uint32_t altura(uint32_t nivel) const { return no_nivel(r.classe == kCubo ? r.largura : r.altura, nivel); }
    uint32_t fatias(uint32_t nivel) const { return r.classe == kVolume ? no_nivel(r.fatias, nivel) : 1; }
    uint32_t por_linha(uint32_t nivel) const { return bytes_por_linha(r.formato, largura(nivel)); }
    uint32_t por_fatia(uint32_t nivel) const { return por_linha(nivel) * linhas(r.formato, altura(nivel)); }
    Caixinha inteira(uint32_t nivel) const { return {0, 0, 0, largura(nivel), altura(nivel), fatias(nivel)}; }
    bool cabe(uint32_t nivel, Caixinha& c) const;  // e arredonda para blocos inteiros
    Superficie superficie(uint32_t parte) const { return {id, parte / r.niveis, parte % r.niveis}; }

    HRESULT travar(uint32_t parte, const Caixinha* pedido, DWORD jeito, void** p, INT* linha, INT* fatia);
    HRESULT destravar(uint32_t parte);
    // Copia pontos de uma imagem na memória para esta, que está na placa.
    void receber(uint32_t parte, const Corpo& de, uint32_t parte_dela, const Caixinha& onde, uint32_t x, uint32_t y);
    // Traz da placa para a cópia da parte. Falso se não deu.
    bool baixar(uint32_t parte, std::vector<uint8_t>& para);
    void usar() { usada = vivo.aberta; }

private:
    bool no_meio() const { return ligados || usada == vivo.aberta; }
    size_t posicao(uint32_t nivel, const Caixinha& c) const;
    void mandar(uint32_t parte, const Caixinha& onde, const uint8_t* de, uint32_t linha, uint32_t fatia);
    VkBufferImageCopy regiao(uint32_t parte, const Caixinha& onde) const;
    void mudou_na_placa(uint32_t parte);
};

class Superf final : public IDirect3DSurface9, public Filho {
public:
    // Sozinha, com o próprio corpo; ou uma parte de uma textura, que é quem conta as referências.
    Superf(Dispositivo* d, const Recurso& r, bool so_na_memoria);
    Superf(Dispositivo* d, Corpo& da_textura, uint32_t parte, IDirect3DBaseTexture9* textura, Filho* dona);
    ~Superf() override;

    Corpo& corpo;
    const uint32_t parte;
    Filho* const dona;  // a textura, se houver
    void ligar() { (dona ? dona : this)->prender(), ++corpo.ligados, corpo.usar(); }
    void desligar() { --corpo.ligados, corpo.usar(), (dona ? dona : this)->soltar(); }
    uint32_t nivel() const { return parte % corpo.r.niveis; }

    ARC_IUNKNOWN(&IID_IDirect3DResource9, &IID_IDirect3DSurface9)
    ULONG STDMETHODCALLTYPE AddRef() override { return textura_ ? textura_->AddRef() : mais(); }
    ULONG STDMETHODCALLTYPE Release() override { return textura_ ? textura_->Release() : menos(); }
    ARC_RECURSO(D3DRTYPE_SURFACE)
    HRESULT STDMETHODCALLTYPE GetContainer(REFIID qual, void** saida) override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC* d) override;
    HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito) override;
    HRESULT STDMETHODCALLTYPE UnlockRect() override;
    HRESULT STDMETHODCALLTYPE GetDC(HDC*) override { return falta("GetDC numa superficie"); }
    HRESULT STDMETHODCALLTYPE ReleaseDC(HDC) override { return D3DERR_INVALIDCALL; }

private:
    std::unique_ptr<Corpo> meu_;
    IDirect3DBaseTexture9* const textura_;
};

// O que as três formas de textura têm igual.
template <class I>
class Tex : public I, public Filho {
public:
    Tex(Dispositivo* d, const Recurso& r, bool so_na_memoria);
    Corpo corpo;
    void ligar() { prender(), ++corpo.ligados, corpo.usar(); }
    void desligar() { --corpo.ligados, corpo.usar(), soltar(); }

    ULONG STDMETHODCALLTYPE AddRef() override { return mais(); }
    ULONG STDMETHODCALLTYPE Release() override { return menos(); }
    DWORD STDMETHODCALLTYPE SetLOD(DWORD n) override { return std::exchange(lod_, n); }
    DWORD STDMETHODCALLTYPE GetLOD() override { return lod_; }
    DWORD STDMETHODCALLTYPE GetLevelCount() override { return corpo.r.uso & D3DUSAGE_AUTOGENMIPMAP ? 1 : corpo.r.niveis; }
    HRESULT STDMETHODCALLTYPE SetAutoGenFilterType(D3DTEXTUREFILTERTYPE) override { return D3D_OK; }
    D3DTEXTUREFILTERTYPE STDMETHODCALLTYPE GetAutoGenFilterType() override { return D3DTEXF_LINEAR; }
    void STDMETHODCALLTYPE GenerateMipSubLevels() override;

protected:
    HRESULT descrever(UINT nivel, D3DSURFACE_DESC* d);
    HRESULT pegar_superficie(uint32_t parte, IDirect3DSurface9** saida);
    HRESULT travar(uint32_t parte, D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito);
    HRESULT destravar(uint32_t parte);
    std::vector<std::unique_ptr<Superf>> superficies_;
    DWORD lod_ = 0;
};

class Plana final : public Tex<IDirect3DTexture9> {
public:
    using Tex::Tex;
    ARC_IUNKNOWN(&IID_IDirect3DResource9, &IID_IDirect3DBaseTexture9, &IID_IDirect3DTexture9)
    ARC_RECURSO(D3DRTYPE_TEXTURE)
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT n, D3DSURFACE_DESC* d) override { return descrever(n, d); }
    HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT n, IDirect3DSurface9** s) override { return n < GetLevelCount() ? pegar_superficie(n, s) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE LockRect(UINT n, D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito) override { return n < corpo.r.niveis ? travar(n, t, onde, jeito) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE UnlockRect(UINT n) override { return n < corpo.r.niveis ? destravar(n) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE AddDirtyRect(const RECT*) override { return corpo.partes[0].mudou = true, D3D_OK; }
};

class Cubo final : public Tex<IDirect3DCubeTexture9> {
public:
    using Tex::Tex;
    ARC_IUNKNOWN(&IID_IDirect3DResource9, &IID_IDirect3DBaseTexture9, &IID_IDirect3DCubeTexture9)
    ARC_RECURSO(D3DRTYPE_CUBETEXTURE)
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT n, D3DSURFACE_DESC* d) override { return descrever(n, d); }
    HRESULT STDMETHODCALLTYPE GetCubeMapSurface(D3DCUBEMAP_FACES f, UINT n, IDirect3DSurface9** s) override { return vale(f, n) ? pegar_superficie(qual(f, n), s) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE LockRect(D3DCUBEMAP_FACES f, UINT n, D3DLOCKED_RECT* t, const RECT* onde, DWORD jeito) override { return vale(f, n) ? travar(qual(f, n), t, onde, jeito) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE UnlockRect(D3DCUBEMAP_FACES f, UINT n) override { return vale(f, n) ? destravar(qual(f, n)) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE AddDirtyRect(D3DCUBEMAP_FACES f, const RECT*) override { return vale(f, 0) ? corpo.partes[qual(f, 0)].mudou = true, D3D_OK : D3DERR_INVALIDCALL; }

private:
    bool vale(D3DCUBEMAP_FACES f, UINT n) const { return static_cast<uint32_t>(f) < 6 && n < corpo.r.niveis; }
    uint32_t qual(D3DCUBEMAP_FACES f, UINT n) const { return static_cast<uint32_t>(f) * corpo.r.niveis + n; }
};

class Volume final : public Tex<IDirect3DVolumeTexture9> {
public:
    using Tex::Tex;
    ARC_IUNKNOWN(&IID_IDirect3DResource9, &IID_IDirect3DBaseTexture9, &IID_IDirect3DVolumeTexture9)
    ARC_RECURSO(D3DRTYPE_VOLUMETEXTURE)
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT n, D3DVOLUME_DESC* d) override;
    HRESULT STDMETHODCALLTYPE GetVolumeLevel(UINT, IDirect3DVolume9**) override { return falta("GetVolumeLevel"); }
    HRESULT STDMETHODCALLTYPE LockBox(UINT n, D3DLOCKED_BOX* t, const D3DBOX* onde, DWORD jeito) override;
    HRESULT STDMETHODCALLTYPE UnlockBox(UINT n) override { return n < corpo.r.niveis ? destravar(n) : D3DERR_INVALIDCALL; }
    HRESULT STDMETHODCALLTYPE AddDirtyBox(const D3DBOX*) override { return corpo.partes[0].mudou = true, D3D_OK; }
};

// O corpo de uma textura, seja qual for a forma.
Corpo* corpo_de(IDirect3DBaseTexture9* t);
void ligar_textura(IDirect3DBaseTexture9* t, bool sim);

// ---------------------------------------------------------------- vértices e índices

class Bytes {
public:
    Bytes(Dispositivo* d, UINT tamanho, DWORD uso, bool indices, bool de_32, D3DPOOL lugar);
    Bytes(const Bytes&) = delete;
    Bytes& operator=(const Bytes&) = delete;
    ~Bytes();

    const UINT tamanho;
    uint32_t ligados = 0;
    uint32_t lugar() const { return pedaco_.lugar; }  // onde mora agora, nos números do motor
    void ligou() { tocado_ = true, usada_ = vivo_.aberta; }
    void usar() { usada_ = vivo_.aberta; }
    HRESULT travar(UINT de, UINT n, void** p, DWORD jeito);
    HRESULT destravar();
    void mandar_aberto();

private:
    struct Trava {
        UINT de, n;
        Vivo::Recado recado;
    };
    bool no_meio() const { return ligados || usada_ == vivo_.aberta; }
    bool trazer_copia();
    void trocar_de_pedaco(bool com_o_conteudo);
    void mandar(const Trava& t);

    Dispositivo* const d_;
    Vivo& vivo_;
    const bool indices_, de_32_;
    const bool direto_;         // o jogo escreve na própria memória que a placa lê
    const bool na_placa_;       // D3DPOOL_DEFAULT: só aí o DISCARD e o NOOVERWRITE valem
    bool tocado_ = false;       // já foi ligado desde que está neste pedaço
    uint64_t usada_ = 0;
    Vivo::Pedaco pedaco_;
    std::vector<uint8_t> copia_;
    bool so_para_ler_ = false;  // a cópia foi trazida da placa e ninguém escreveu nela
    std::vector<std::pair<UINT, UINT>> escritos_;  // de onde até onde já há conteúdo
    std::vector<Trava> travas_;  // o jogo pode abrir vários pedaços ao mesmo tempo
    uint32_t abertas_ = 0;       // o Unlock não diz qual pedaço fechou: só com todos fechados dá para mandar
};

template <class I, class Desc, D3DRESOURCETYPE kTipo>
class Buf final : public I, public Filho {
public:
    Buf(Dispositivo* d, const Desc& desc, bool de_32)
        : Filho(d), bytes(d, desc.Size, desc.Usage, kTipo == D3DRTYPE_INDEXBUFFER, de_32, desc.Pool), desc_(desc) {}
    Bytes bytes;
    void ligar() { prender(), ++bytes.ligados, bytes.ligou(); }
    void desligar() { --bytes.ligados, bytes.usar(), soltar(); }

    ARC_IUNKNOWN(&IID_IDirect3DResource9, kTipo == D3DRTYPE_INDEXBUFFER ? &IID_IDirect3DIndexBuffer9 : &IID_IDirect3DVertexBuffer9)
    ARC_CONTAGEM
    ARC_RECURSO(kTipo)
    HRESULT STDMETHODCALLTYPE Lock(UINT de, UINT n, void** p, DWORD jeito) override {
        const Dentro t(device());
        return bytes.travar(de, n, p, jeito);
    }
    HRESULT STDMETHODCALLTYPE Unlock() override {
        const Dentro t(device());
        return bytes.destravar();
    }
    HRESULT STDMETHODCALLTYPE GetDesc(Desc* d) override { return d ? *d = desc_, D3D_OK : D3DERR_INVALIDCALL; }

private:
    const Desc desc_;
};
using Vertices = Buf<IDirect3DVertexBuffer9, D3DVERTEXBUFFER_DESC, D3DRTYPE_VERTEXBUFFER>;
using Indices = Buf<IDirect3DIndexBuffer9, D3DINDEXBUFFER_DESC, D3DRTYPE_INDEXBUFFER>;

// ---------------------------------------------------------------- shaders e formatos

template <class I, const IID& kQual>
class Codigo final : public I, public Filho {
public:
    Codigo(Dispositivo* d, uint32_t no_motor, std::vector<DWORD> codigo) : Filho(d), id(no_motor), codigo_(std::move(codigo)) {}
    const uint32_t id;
    void ligar() { prender(); }
    void desligar() { soltar(); }
    ARC_IUNKNOWN(&kQual)
    ARC_CONTAGEM
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(device(), saida); }
    HRESULT STDMETHODCALLTYPE GetFunction(void* p, UINT* n) override {
        if (!n) return D3DERR_INVALIDCALL;
        const UINT meu = static_cast<UINT>(codigo_.size() * 4);
        if (p && *n < meu) return D3DERR_INVALIDCALL;
        *n = meu;
        if (p) std::memcpy(p, codigo_.data(), meu);
        return D3D_OK;
    }

private:
    const std::vector<DWORD> codigo_;
};
using ShaderV = Codigo<IDirect3DVertexShader9, IID_IDirect3DVertexShader9>;
using ShaderP = Codigo<IDirect3DPixelShader9, IID_IDirect3DPixelShader9>;

class FormatoV final : public IDirect3DVertexDeclaration9, public Filho {
public:
    FormatoV(Dispositivo* d, uint32_t no_motor, std::vector<D3DVERTEXELEMENT9> e) : Filho(d), id(no_motor), elementos_(std::move(e)) {}
    const uint32_t id;
    void ligar() { prender(); }
    void desligar() { soltar(); }
    ARC_IUNKNOWN(&IID_IDirect3DVertexDeclaration9)
    ARC_CONTAGEM
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(device(), saida); }
    HRESULT STDMETHODCALLTYPE GetDeclaration(D3DVERTEXELEMENT9* e, UINT* n) override {
        if (!n) return D3DERR_INVALIDCALL;
        *n = static_cast<UINT>(elementos_.size());
        if (e) std::copy(elementos_.begin(), elementos_.end(), e);
        return D3D_OK;
    }

private:
    const std::vector<D3DVERTEXELEMENT9> elementos_;
};

// ---------------------------------------------------------------- perguntas

class Pergunta final : public IDirect3DQuery9, public Filho {
public:
    Pergunta(Dispositivo* d, D3DQUERYTYPE tipo) : Filho(d), tipo_(tipo) {}
    ~Pergunta() override;
    ARC_IUNKNOWN(&IID_IDirect3DQuery9)
    ARC_CONTAGEM
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice9** saida) override { return entregar_device(device(), saida); }
    D3DQUERYTYPE STDMETHODCALLTYPE GetType() override { return tipo_; }
    DWORD STDMETHODCALLTYPE GetDataSize() override;
    HRESULT STDMETHODCALLTYPE Issue(DWORD jeito) override;
    HRESULT STDMETHODCALLTYPE GetData(void* p, DWORD n, DWORD jeito) override;
    static bool existe(D3DQUERYTYPE t);

private:
    void largar();
    const D3DQUERYTYPE tipo_;
    enum { kParada, kAberta, kFechada, kRespondida } como_ = kParada;
    uint64_t fatia_ = 0;    // onde a pergunta terminou
    uint32_t qual_ = 0;     // a contagem ou a hora, no motor
    uint64_t valor_ = 0;
};

}  // namespace arc
