#include "repetir.h"

#include <algorithm>
#include <cmath>

namespace arc {

using namespace quadro_gravado;

namespace {

#define POSICAO(nome) static_cast<uint32_t>(posicao_de(#nome))

std::string texto(const char* molde, unsigned a, unsigned b = 0, unsigned c = 0) {
    char t[200];
    std::snprintf(t, sizeof t, molde, a, b, c);
    return t;
}

double agora_ms() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * 1000 / static_cast<double>(f.QuadPart);
}

template <class T>
void soltar(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

bool e_alvo(const Recurso& r) { return (r.uso & D3DUSAGE_RENDERTARGET) || r.classe == kAlvo || r.classe == kTela; }
bool e_profundidade(const Recurso& r) { return (r.uso & D3DUSAGE_DEPTHSTENCIL) || r.classe == kProfundidade; }

}  // namespace

Imagem32 abrir_pontos(uint32_t largura, uint32_t altura, uint32_t formato, const uint8_t* p, size_t passo) {
    Imagem32 i;
    const bool oito = formato == D3DFMT_A8R8G8B8 || formato == D3DFMT_X8R8G8B8;
    const bool dez = formato == D3DFMT_A2R10G10B10, dez_invertido = formato == D3DFMT_A2B10G10R10, cinco = formato == D3DFMT_R5G6B5;
    const bool invertido = formato == D3DFMT_A8B8G8R8 || formato == D3DFMT_X8B8G8R8;
    const bool real = formato == D3DFMT_R32F, meio = formato == D3DFMT_A16B16G16R16F;
    if (!oito && !dez && !dez_invertido && !cinco && !invertido && !real && !meio) return i;
    i.largura = largura;
    i.altura = altura;
    i.px.resize(static_cast<size_t>(largura) * altura * 4);
    // Um float de 16 bits, só o bastante para mostrar na tela.
    const auto de_meio = [](uint16_t h) {
        const int e = h >> 10 & 31;
        const float m = static_cast<float>(h & 1023) / 1024;
        const float v = e == 0 ? m / 16384 : std::ldexp(1 + m, e - 15);
        return h & 0x8000 || e == 31 ? 0.f : v;
    };
    const auto byte = [](float v) { return static_cast<uint8_t>(std::lround(std::min(std::max(v, 0.f), 1.f) * 255)); };
    for (uint32_t y = 0; y < altura; ++y) {
        const uint8_t* l = p + y * passo;
        uint8_t* s = i.px.data() + static_cast<size_t>(y) * largura * 4;
        for (uint32_t x = 0; x < largura; ++x, s += 4) {
            if (meio) {
                for (int c = 0; c < 3; ++c) s[2 - c] = byte(de_meio(ler_em<uint16_t>(l, static_cast<size_t>(x) * 8 + static_cast<size_t>(c) * 2)));
            } else if (real) {
                s[0] = s[1] = s[2] = byte(ler_em<float>(l, static_cast<size_t>(x) * 4));
            } else if (cinco) {
                const uint16_t v = ler_em<uint16_t>(l, static_cast<size_t>(x) * 2);
                s[0] = static_cast<uint8_t>((v & 31) * 255 / 31);
                s[1] = static_cast<uint8_t>((v >> 5 & 63) * 255 / 63);
                s[2] = static_cast<uint8_t>((v >> 11) * 255 / 31);
            } else {
                const uint32_t v = ler_em<uint32_t>(l, static_cast<size_t>(x) * 4);
                if (oito || invertido) {
                    for (int c = 0; c < 3; ++c) s[oito ? c : 2 - c] = static_cast<uint8_t>(v >> (c * 8));
                } else {
                    for (int c = 0; c < 3; ++c) s[dez ? c : 2 - c] = static_cast<uint8_t>(v >> (c * 10 + 2));
                }
            }
            s[3] = 255;
        }
    }
    return i;
}

void Repetidor::problema(const std::string& t) {
    if (std::find(problemas_.begin(), problemas_.end(), t) == problemas_.end()) problemas_.push_back(t);
}

Repetidor::~Repetidor() {
    for (IDirect3DQuery9** q : {&acabou_, &inicio_, &fim_, &frequencia_, &disjunto_}) soltar(*q);
    soltar(enchendo_);
    for (Antes& a : antes_) soltar(a.folha);
    for (auto& v : versoes_) soltar(v.second);
    for (Objeto& o : objetos_) {
        for (IDirect3DSurface9*& s : o.partes) soltar(s);
        soltar(o.p);
    }
    soltar(tela_);
    soltar(d_);
    soltar(d3d_);
    if (janela_) DestroyWindow(janela_);
}

std::string Repetidor::abrir(const std::wstring& dll) {
    // Com o caminho inteiro, as DLLs ao lado dela também são achadas.
    dll_ = LoadLibraryExW(dll.c_str(), nullptr, dll.find(L'\\') == std::wstring::npos ? 0 : LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!dll_) return "nao deu para abrir a DLL do Direct3D";
    using Criar = IDirect3D9*(WINAPI*)(UINT);
    const auto criar = reinterpret_cast<Criar>(reinterpret_cast<void*>(GetProcAddress(dll_, "Direct3DCreate9")));
    d3d_ = criar ? criar(D3D_SDK_VERSION) : nullptr;
    if (!d3d_) return "essa DLL nao abriu o Direct3D 9";
    D3DADAPTER_IDENTIFIER9 id = {};
    if (SUCCEEDED(d3d_->GetAdapterIdentifier(0, 0, &id))) placa_ = id.Description;
    return "";
}

std::string Repetidor::criar_device(const Recurso& tela) {
    janela_ = CreateWindowExW(0, L"STATIC", L"ARCSPOT Repetir", WS_POPUP, 0, 0, 64, 64, nullptr, nullptr, nullptr, nullptr);
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = tela.largura;
    pp.BackBufferHeight = tela.altura;
    pp.BackBufferFormat = static_cast<D3DFORMAT>(tela.formato);
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = janela_;
    pp.Windowed = TRUE;
    pp.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
    HRESULT hr = d3d_->CreateDevice(0, D3DDEVTYPE_HAL, janela_, D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE, &pp, &d_);
    if (FAILED(hr) || !d_) return texto("o Direct3D nao criou a placa: %#x", static_cast<unsigned>(hr));
    if (FAILED(d_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &tela_))) return "sem a tela da placa";
    if (FAILED(d_->CreateQuery(D3DQUERYTYPE_EVENT, &acabou_))) return "a placa nao avisa quando termina";
    if (FAILED(d_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &inicio_)) || FAILED(d_->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &fim_)) ||
        FAILED(d_->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &frequencia_)) ||
        FAILED(d_->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &disjunto_))) {
        soltar(inicio_);
    }
    return "";
}

std::string Repetidor::carregar(const std::wstring& arquivo) {
    std::FILE* f = _wfopen(arquivo.c_str(), L"rb");
    if (!f) return "nao achei o quadro gravado";
    std::string erro;
    Receptor quem;
    // A tela é sempre o primeiro recurso; é ela que diz com que tamanho abrir a placa.
    quem.recurso = [&](const Recurso& r, const uint8_t* extra, size_t n) {
        if (!erro.empty()) return;
        if (!d_) erro = r.classe == kTela ? criar_device(r) : "o quadro nao comeca pela tela";
        if (erro.empty()) criar(r, extra, n);
    };
    quem.conteudo = [&](const Conteudo& c, const uint8_t* p) {
        if (erro.empty()) encher(c, p);
    };
    const std::string leu = ler_gravacao(f, g_, quem);
    std::fclose(f);
    if (erro.empty()) erro = leu;
    if (erro.empty() && !d_) erro = "o quadro esta vazio";
    if (!erro.empty()) return erro;
    terminar_textura();
    criar_versoes();
    return "";
}

// ---------------------------------------------------------------- criar os recursos

void Repetidor::criar(const Recurso& r, const uint8_t* extra, size_t n) {
    objetos_.emplace_back();
    Objeto& o = objetos_.back();
    const auto formato = static_cast<D3DFORMAT>(r.formato);
    const auto amostras = static_cast<D3DMULTISAMPLE_TYPE>(r.amostras);
    // O que o jogo reescreve fica parado aqui, então nada precisa ser dinâmico.
    const DWORD uso = r.uso & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL | D3DUSAGE_AUTOGENMIPMAP);
    const UINT niveis = r.uso & D3DUSAGE_AUTOGENMIPMAP ? 0 : r.niveis;
    HRESULT hr = E_FAIL;
    switch (r.classe) {
        case kTextura: {
            IDirect3DTexture9* t = nullptr;
            hr = d_->CreateTexture(r.largura, r.altura, niveis, uso, formato, D3DPOOL_DEFAULT, &t, nullptr);
            o.p = t;
            for (UINT i = 0; SUCCEEDED(hr) && i < r.niveis; ++i) {
                IDirect3DSurface9* s = nullptr;
                t->GetSurfaceLevel(i, &s);
                o.partes.push_back(s);
            }
            break;
        }
        case kCubo: {
            IDirect3DCubeTexture9* t = nullptr;
            hr = d_->CreateCubeTexture(r.largura, niveis, uso, formato, D3DPOOL_DEFAULT, &t, nullptr);
            o.p = t;
            for (UINT i = 0; SUCCEEDED(hr) && i < 6 * r.niveis; ++i) {
                IDirect3DSurface9* s = nullptr;
                t->GetCubeMapSurface(static_cast<D3DCUBEMAP_FACES>(i / r.niveis), i % r.niveis, &s);
                o.partes.push_back(s);
            }
            break;
        }
        case kVolume: {
            IDirect3DVolumeTexture9* t = nullptr;
            hr = d_->CreateVolumeTexture(r.largura, r.altura, r.fatias, r.niveis, 0, formato, D3DPOOL_DEFAULT, &t, nullptr);
            o.p = t;
            break;
        }
        case kVertices: case kIndices: {
            if (!r.largura) return;
            if (r.classe == kVertices) {
                IDirect3DVertexBuffer9* b = nullptr;
                hr = d_->CreateVertexBuffer(r.largura, D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &b, nullptr);
                o.p = b;
            } else {
                IDirect3DIndexBuffer9* b = nullptr;
                hr = d_->CreateIndexBuffer(r.largura, D3DUSAGE_WRITEONLY, formato, D3DPOOL_DEFAULT, &b, nullptr);
                o.p = b;
            }
            break;
        }
        case kAlvo: case kProfundidade: case kFolha: case kTela: {
            IDirect3DSurface9* s = nullptr;
            if (r.classe == kTela && objetos_.size() == 1) {
                s = tela_;
                s->AddRef();
                hr = D3D_OK;
            } else if (r.classe == kProfundidade) {
                hr = d_->CreateDepthStencilSurface(r.largura, r.altura, formato, amostras, r.qualidade, FALSE, &s, nullptr);
            } else if (r.classe == kFolha) {
                hr = d_->CreateOffscreenPlainSurface(r.largura, r.altura, formato, D3DPOOL_DEFAULT, &s, nullptr);
            } else {
                hr = d_->CreateRenderTarget(r.largura, r.altura, formato, amostras, r.qualidade, FALSE, &s, nullptr);
            }
            o.p = s;
            if (s) {
                s->AddRef();
                o.partes.push_back(s);
            }
            break;
        }
        case kFormatoDeVertice: {
            std::vector<D3DVERTEXELEMENT9> e(n / sizeof(D3DVERTEXELEMENT9));
            if (!e.empty()) std::memcpy(e.data(), extra, e.size() * sizeof e[0]);
            // Sem o marcador do fim, o Direct3D leria além da lista.
            if (e.empty() || e.back().Stream != 0xFF) break;
            IDirect3DVertexDeclaration9* f = nullptr;
            hr = d_->CreateVertexDeclaration(e.data(), &f);
            o.p = f;
            break;
        }
        case kShaderV: case kShaderP: {
            std::vector<DWORD> c(n / 4);
            if (!c.empty()) std::memcpy(c.data(), extra, c.size() * 4);
            if (c.size() < 2 || c.back() != 0x0000FFFF) break;  // o marcador do fim
            if (r.classe == kShaderV) {
                IDirect3DVertexShader9* s = nullptr;
                hr = d_->CreateVertexShader(c.data(), &s);
                o.p = s;
            } else {
                IDirect3DPixelShader9* s = nullptr;
                hr = d_->CreatePixelShader(c.data(), &s);
                o.p = s;
            }
            break;
        }
        default: break;
    }
    if (FAILED(hr)) problema(texto("a placa nao criou um recurso do tipo %u, formato %u, uso %#x", r.classe, r.formato, r.uso));
}

void Repetidor::encher(const Conteudo& c, const uint8_t* p) {
    const Recurso& r = *g_.recurso(c.id);
    Objeto& o = objetos_[c.id - 1];
    if (!o.p) return;
    memoria_ += static_cast<size_t>(c.linhas) * c.por_linha;
    const auto copiar = [&](void* para, int passo) {
        for (uint32_t y = 0; y < c.linhas; ++y) {
            std::memcpy(static_cast<uint8_t*>(para) + static_cast<size_t>(y) * static_cast<size_t>(passo), p + static_cast<size_t>(y) * c.por_linha, c.por_linha);
        }
    };
    if (r.classe == kVertices || r.classe == kIndices) {
        void* m = nullptr;
        const HRESULT hr = r.classe == kVertices ? static_cast<IDirect3DVertexBuffer9*>(o.p)->Lock(0, 0, &m, 0)
                                                 : static_cast<IDirect3DIndexBuffer9*>(o.p)->Lock(0, 0, &m, 0);
        if (FAILED(hr) || !m) return problema("um buffer nao aceitou o conteudo");
        std::memcpy(m, p, r.largura);
        r.classe == kVertices ? static_cast<IDirect3DVertexBuffer9*>(o.p)->Unlock() : static_cast<IDirect3DIndexBuffer9*>(o.p)->Unlock();
        return;
    }
    if (e_profundidade(r)) return;
    const UINT largura = no_nivel(r.largura, c.nivel), altura = no_nivel(r.altura, c.nivel);
    D3DLOCKED_RECT t = {};
    const size_t parte = static_cast<size_t>(c.face) * r.niveis + c.nivel;
    if (e_alvo(r) || r.classe == kFolha) {
        // O quadro escreve por cima destes, então a cópia fica guardada para cada repetição.
        IDirect3DSurface9* folha = nullptr;
        if (parte >= o.partes.size() || !o.partes[parte] ||
            FAILED(d_->CreateOffscreenPlainSurface(largura, altura, static_cast<D3DFORMAT>(r.formato), D3DPOOL_SYSTEMMEM, &folha, nullptr)) ||
            FAILED(folha->LockRect(&t, nullptr, 0))) {
            soltar(folha);
            return problema("o conteudo de um alvo nao pode ser reposto");
        }
        copiar(t.pBits, t.Pitch);
        folha->UnlockRect();
        antes_.push_back({folha, o.partes[parte]});
        return;
    }
    // Uma textura comum: enche uma na memória e manda de uma vez, quando todos os níveis chegaram.
    if (enchendo_id_ != c.id) {
        terminar_textura();
        const auto formato = static_cast<D3DFORMAT>(r.formato);
        HRESULT hr = E_FAIL;
        if (r.classe == kTextura) {
            IDirect3DTexture9* n = nullptr;
            hr = d_->CreateTexture(r.largura, r.altura, r.niveis, 0, formato, D3DPOOL_SYSTEMMEM, &n, nullptr);
            enchendo_ = n;
        } else if (r.classe == kCubo) {
            IDirect3DCubeTexture9* n = nullptr;
            hr = d_->CreateCubeTexture(r.largura, r.niveis, 0, formato, D3DPOOL_SYSTEMMEM, &n, nullptr);
            enchendo_ = n;
        } else {
            IDirect3DVolumeTexture9* n = nullptr;
            hr = d_->CreateVolumeTexture(r.largura, r.altura, r.fatias, r.niveis, 0, formato, D3DPOOL_SYSTEMMEM, &n, nullptr);
            enchendo_ = n;
        }
        if (FAILED(hr)) return problema("faltou memoria para uma textura");
        enchendo_id_ = c.id;
    }
    if (r.classe == kVolume) {
        auto* v = static_cast<IDirect3DVolumeTexture9*>(enchendo_);
        D3DLOCKED_BOX b = {};
        if (FAILED(v->LockBox(c.nivel, &b, nullptr, 0))) return problema("uma textura nao aceitou o conteudo");
        if (c.face < no_nivel(r.fatias, c.nivel)) copiar(static_cast<uint8_t*>(b.pBits) + static_cast<size_t>(c.face) * static_cast<size_t>(b.SlicePitch), b.RowPitch);
        v->UnlockBox(c.nivel);
        return;
    }
    auto* plana = static_cast<IDirect3DTexture9*>(enchendo_);
    auto* cubo = static_cast<IDirect3DCubeTexture9*>(enchendo_);
    const auto face = static_cast<D3DCUBEMAP_FACES>(c.face);
    if (FAILED(r.classe == kCubo ? cubo->LockRect(face, c.nivel, &t, nullptr, 0) : plana->LockRect(c.nivel, &t, nullptr, 0))) {
        return problema("uma textura nao aceitou o conteudo");
    }
    copiar(t.pBits, t.Pitch);
    r.classe == kCubo ? cubo->UnlockRect(face, c.nivel) : plana->UnlockRect(c.nivel);
}

void Repetidor::terminar_textura() {
    if (enchendo_ && FAILED(d_->UpdateTexture(enchendo_, como<IDirect3DBaseTexture9>(enchendo_id_)))) problema("uma textura nao foi para a placa");
    soltar(enchendo_);
    enchendo_id_ = 0;
}

void Repetidor::criar_versoes() {
    for (Versao& v : g_.versoes) {
        const Recurso& r = *g_.recurso(v.original);
        IUnknown* alvo = v.id == v.original ? objetos_[v.id - 1].p : nullptr;
        void* m = nullptr;
        HRESULT hr = D3D_OK;
        if (r.classe == kVertices) {
            auto* b = static_cast<IDirect3DVertexBuffer9*>(alvo);
            if (!b) {
                hr = d_->CreateVertexBuffer(static_cast<UINT>(v.bytes.size()), D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &b, nullptr);
                versoes_[v.id] = b;
            }
            if (SUCCEEDED(hr) && SUCCEEDED(hr = b->Lock(0, 0, &m, 0))) {
                std::memcpy(m, v.bytes.data(), v.bytes.size());
                b->Unlock();
            }
        } else {
            auto* b = static_cast<IDirect3DIndexBuffer9*>(alvo);
            if (!b) {
                hr = d_->CreateIndexBuffer(static_cast<UINT>(v.bytes.size()), D3DUSAGE_WRITEONLY, static_cast<D3DFORMAT>(r.formato), D3DPOOL_DEFAULT, &b, nullptr);
                versoes_[v.id] = b;
            }
            if (SUCCEEDED(hr) && SUCCEEDED(hr = b->Lock(0, 0, &m, 0))) {
                std::memcpy(m, v.bytes.data(), v.bytes.size());
                b->Unlock();
            }
        }
        if (FAILED(hr)) problema("faltou memoria para as versoes de um buffer");
        memoria_ += v.bytes.size();
        std::vector<uint8_t>().swap(v.bytes);
    }
}

// ---------------------------------------------------------------- repetir

IUnknown* Repetidor::objeto(uint32_t id) const {
    if (id && id <= objetos_.size()) return objetos_[id - 1].p;
    const auto v = id > kPrimeiraVersao ? versoes_.find(id) : versoes_.end();
    return v == versoes_.end() ? nullptr : v->second;
}

IDirect3DSurface9* Repetidor::superficie(const uint8_t* p) const {
    const auto s = ler_em<Superficie>(p);
    if (!s.id) return nullptr;
    const Recurso& r = g_.recursos[s.id - 1];
    const auto& partes = objetos_[s.id - 1].partes;
    const size_t i = static_cast<size_t>(s.face) * std::max(1u, r.niveis) + s.nivel;
    return i < partes.size() ? partes[i] : nullptr;
}

void Repetidor::executar(const std::vector<Pedido>& lista, bool sem_repetidos, uint32_t ate, const std::vector<uint8_t>* pular) {
    IDirect3DDevice9* const d = d_;
    uint32_t desenhos = 0;
    const auto retangulo = [](const uint8_t* p) { return ler_em<uint32_t>(p) ? reinterpret_cast<const RECT*>(p + 4) : nullptr; };
    for (const Pedido& q : lista) {
        if (sem_repetidos && q.repetido) continue;
        if (pular && (*pular)[static_cast<size_t>(&q - lista.data())]) continue;
        const uint8_t* const p = g_.numeros.data() + q.inicio;  // alinhado em 4 bytes
        const auto* const u = reinterpret_cast<const DWORD*>(p);
        switch (q.tipo) {
            case POSICAO(SetRenderTarget): d->SetRenderTarget(u[0], superficie(p + 4)); break;
            case POSICAO(SetDepthStencilSurface): d->SetDepthStencilSurface(superficie(p)); break;
            case POSICAO(BeginScene): d->BeginScene(); break;
            case POSICAO(EndScene): d->EndScene(); break;
            case POSICAO(Clear):
                d->Clear(u[0], u[0] ? reinterpret_cast<const D3DRECT*>(p + 20) : nullptr, u[1], u[2], ler_em<float>(p, 12), u[4]);
                break;
            case POSICAO(SetTransform): d->SetTransform(static_cast<D3DTRANSFORMSTATETYPE>(u[0]), reinterpret_cast<const D3DMATRIX*>(p + 4)); break;
            case POSICAO(SetViewport): d->SetViewport(reinterpret_cast<const D3DVIEWPORT9*>(p)); break;
            case POSICAO(SetMaterial): d->SetMaterial(reinterpret_cast<const D3DMATERIAL9*>(p)); break;
            case POSICAO(SetClipPlane): d->SetClipPlane(u[0], reinterpret_cast<const float*>(p + 4)); break;
            case POSICAO(SetScissorRect): d->SetScissorRect(reinterpret_cast<const RECT*>(p)); break;
            case POSICAO(SetRenderState): d->SetRenderState(static_cast<D3DRENDERSTATETYPE>(u[0]), u[1]); break;
            case POSICAO(SetTextureStageState): d->SetTextureStageState(u[0], static_cast<D3DTEXTURESTAGESTATETYPE>(u[1]), u[2]); break;
            case POSICAO(SetSamplerState): d->SetSamplerState(u[0], static_cast<D3DSAMPLERSTATETYPE>(u[1]), u[2]); break;
            case POSICAO(SetTexture): d->SetTexture(u[0], como<IDirect3DBaseTexture9>(u[1])); break;
            case POSICAO(SetVertexDeclaration): d->SetVertexDeclaration(como<IDirect3DVertexDeclaration9>(u[0])); break;
            case POSICAO(SetFVF): d->SetFVF(u[0]); break;
            case POSICAO(SetVertexShader): d->SetVertexShader(como<IDirect3DVertexShader9>(u[0])); break;
            case POSICAO(SetPixelShader): d->SetPixelShader(como<IDirect3DPixelShader9>(u[0])); break;
            case POSICAO(SetVertexShaderConstantF): d->SetVertexShaderConstantF(u[0], reinterpret_cast<const float*>(p + 8), u[1]); break;
            case POSICAO(SetVertexShaderConstantI): d->SetVertexShaderConstantI(u[0], reinterpret_cast<const int*>(p + 8), u[1]); break;
            case POSICAO(SetVertexShaderConstantB): d->SetVertexShaderConstantB(u[0], reinterpret_cast<const BOOL*>(p + 8), u[1]); break;
            case POSICAO(SetPixelShaderConstantF): d->SetPixelShaderConstantF(u[0], reinterpret_cast<const float*>(p + 8), u[1]); break;
            case POSICAO(SetPixelShaderConstantI): d->SetPixelShaderConstantI(u[0], reinterpret_cast<const int*>(p + 8), u[1]); break;
            case POSICAO(SetPixelShaderConstantB): d->SetPixelShaderConstantB(u[0], reinterpret_cast<const BOOL*>(p + 8), u[1]); break;
            case POSICAO(SetStreamSource): d->SetStreamSource(u[0], como<IDirect3DVertexBuffer9>(u[1]), u[2], u[3]); break;
            case POSICAO(SetStreamSourceFreq): d->SetStreamSourceFreq(u[0], u[1]); break;
            case POSICAO(SetIndices): d->SetIndices(como<IDirect3DIndexBuffer9>(u[0])); break;
            case POSICAO(DrawPrimitive): d->DrawPrimitive(static_cast<D3DPRIMITIVETYPE>(u[0]), u[1], u[2]); break;
            case POSICAO(DrawIndexedPrimitive):
                d->DrawIndexedPrimitive(static_cast<D3DPRIMITIVETYPE>(u[0]), ler_em<INT>(p, 4), u[2], u[3], u[4], u[5]);
                break;
            case POSICAO(DrawPrimitiveUP): d->DrawPrimitiveUP(static_cast<D3DPRIMITIVETYPE>(u[0]), u[1], p + 12, u[2]); break;
            case POSICAO(DrawIndexedPrimitiveUP):
                d->DrawIndexedPrimitiveUP(static_cast<D3DPRIMITIVETYPE>(u[0]), u[1], u[2], u[3], p + 28, static_cast<D3DFORMAT>(u[4]),
                                          p + 28 + ((u[6] + 3) & ~3ul), u[5]);
                break;
            case POSICAO(StretchRect):
                d->StretchRect(superficie(p), retangulo(p + 12), superficie(p + 32), retangulo(p + 44), static_cast<D3DTEXTUREFILTERTYPE>(u[16]));
                break;
            case POSICAO(ColorFill): d->ColorFill(superficie(p), retangulo(p + 12), u[8]); break;
            default: break;
        }
        if (ate && e_um_desenho(q.tipo) && ++desenhos >= ate) {
            d->EndScene();  // parou no meio; se a cena já estava fechada, não faz nada
            return;
        }
    }
}

void Repetidor::esperar(IDirect3DQuery9* q, void* resposta, DWORD tamanho) {
    const double limite = agora_ms() + 20000;
    while (q->GetData(resposta, tamanho, D3DGETDATA_FLUSH) == S_FALSE && agora_ms() < limite) Sleep(0);
}

Tempo Repetidor::repetir(bool sem_repetidos, uint32_t ate, const std::vector<uint8_t>* pular) {
    // O mesmo ponto de partida, fora da conta: os alvos e os ajustes de quando o quadro começou.
    for (const Antes& a : antes_) d_->UpdateSurface(a.folha, nullptr, a.alvo, nullptr);
    executar(g_.ajustes, false, 0, nullptr);
    acabou_->Issue(D3DISSUE_END);
    BOOL feito = FALSE;
    esperar(acabou_, &feito, sizeof feito);

    Tempo t;
    if (inicio_) {
        disjunto_->Issue(D3DISSUE_BEGIN);
        inicio_->Issue(D3DISSUE_END);
    }
    const double comecou = agora_ms();
    executar(g_.quadro, sem_repetidos, ate, pular);
    t.cpu_ms = agora_ms() - comecou;
    if (inicio_) {
        fim_->Issue(D3DISSUE_END);
        frequencia_->Issue(D3DISSUE_END);
        disjunto_->Issue(D3DISSUE_END);
    }
    acabou_->Issue(D3DISSUE_END);
    esperar(acabou_, &feito, sizeof feito);
    t.total_ms = agora_ms() - comecou;
    if (inicio_) {
        UINT64 a = 0, b = 0, f = 0;
        BOOL ruim = TRUE;
        esperar(inicio_, &a, sizeof a);
        esperar(fim_, &b, sizeof b);
        esperar(frequencia_, &f, sizeof f);
        esperar(disjunto_, &ruim, sizeof ruim);
        if (!ruim && f && b >= a) t.placa_ms = static_cast<double>(b - a) * 1000 / static_cast<double>(f);
    }
    return t;
}

Imagem32 Repetidor::imagem(bool do_alvo_atual) {
    IDirect3DSurface9* s = nullptr;
    if (do_alvo_atual) {
        if (FAILED(d_->GetRenderTarget(0, &s))) return {};
    } else {
        s = tela_;
        s->AddRef();
    }
    Imagem32 i;
    D3DSURFACE_DESC desc = {};
    D3DLOCKED_RECT t = {};
    IDirect3DSurface9* folha = nullptr;
    if (SUCCEEDED(s->GetDesc(&desc)) &&
        SUCCEEDED(d_->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &folha, nullptr)) &&
        SUCCEEDED(d_->GetRenderTargetData(s, folha)) && SUCCEEDED(folha->LockRect(&t, nullptr, D3DLOCK_READONLY))) {
        i = abrir_pontos(desc.Width, desc.Height, static_cast<uint32_t>(desc.Format), static_cast<const uint8_t*>(t.pBits), static_cast<size_t>(t.Pitch));
        folha->UnlockRect();
    }
    soltar(folha);
    soltar(s);
    return i;
}

}  // namespace arc
