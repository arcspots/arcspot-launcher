#include "captura.h"

#include <algorithm>
#include <cstring>

#include "arquivos.h"

namespace arc {

using namespace quadro_gravado;

std::atomic<uint32_t> g_passaram_direto[kFuncoesDoDevice];

#define POSICAO(nome) ARC_POSICAO(nome)

namespace {

constexpr GUID kTexturaBase = {0x580ca87e, 0x1d3c, 0x4d54, {0x99, 0x1d, 0xb7, 0xd3, 0xe3, 0xc2, 0x98, 0xce}};
constexpr DWORD kUsoAlvo = 1, kUsoProfundidade = 2, kUsoDinamico = 0x200;  // D3DUSAGE_*
constexpr DWORD kTexturaDeVertice = 257;                                    // D3DVERTEXTEXTURESAMPLER0

// Os D3DRENDERSTATETYPE que existem. A placa recusa ou inventa os outros.
constexpr uint8_t kEstados[] = {
    7, 8, 9, 14, 15, 16, 19, 20, 22, 23, 24, 25, 26, 27, 28, 29, 34, 35, 36, 37, 38, 48, 52, 53, 54, 55, 56, 57, 58, 59, 60,
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 139, 140, 141, 142, 143, 145, 146, 147, 148, 151, 152, 154, 155, 156,
    157, 158, 159, 160, 161, 162, 163, 165, 166, 167, 168, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182,
    183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209};
constexpr uint8_t kEstadosDeEtapa[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 22, 23, 24, 26, 27, 28, 32};
constexpr DWORD kZ = 7, kStencil = 52, kRecorte = 174;

// Pedidos que mudariam a imagem e que não gravamos. Se aparecer um, o relatório diz.
constexpr const char* kNaoGravados[] = {
    "SetLight", "LightEnable", "SetPaletteEntries", "SetCurrentTexturePalette",
    "SetSoftwareVertexProcessing", "SetNPatchMode", "ProcessVertices", "DrawRectPatch", "DrawTriPatch", "ComposeRects"};

DWORD lugar_da_textura(DWORD i) { return i < 16 ? i : kTexturaDeVertice + i - 16; }

// Mora só na placa: não dá para abrir e ler, é preciso pedir uma cópia.
bool so_na_placa(const D3DSURFACE_DESC& s) {
    return s.Pool == D3DPOOL_DEFAULT && !(s.Usage & (kUsoAlvo | kUsoProfundidade | kUsoDinamico));
}

template <class T>
void soltar_um(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

}  // namespace

// ---------------------------------------------------------------- o arquivo

bool EscritorDeQuadro::abrir(const std::wstring& caminho) {
    desistir();
    caminho_ = caminho;
    const HANDLE h = CreateFileW((caminho + L".parte").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    arquivo_ = h;
    ok_ = true;
    escritos_ = 0;
    espera_.reserve(1 << 20);
    bytes(kMarca, sizeof kMarca);
    bytes(&kFormato, sizeof kFormato);
    return true;
}

void EscritorDeQuadro::bytes(const void* p, size_t n) {
    escritos_ += n;
    if (espera_.size() + n > (1 << 20)) descarregar();
    const auto* b = static_cast<const uint8_t*>(p);
    if (n < (1 << 20)) {
        espera_.insert(espera_.end(), b, b + n);
        return;
    }
    DWORD foi = 0;
    ok_ = ok_ && arquivo_ && WriteFile(arquivo_, b, static_cast<DWORD>(n), &foi, nullptr) && foi == n;
}

void EscritorDeQuadro::bloco(uint32_t tipo, size_t tamanho) {
    const Bloco b = {tipo, static_cast<uint32_t>(tamanho)};
    bytes(&b, sizeof b);
}

void EscritorDeQuadro::descarregar() {
    DWORD foi = 0;
    if (!espera_.empty()) {
        ok_ = ok_ && arquivo_ && WriteFile(arquivo_, espera_.data(), static_cast<DWORD>(espera_.size()), &foi, nullptr) &&
              foi == espera_.size();
    }
    espera_.clear();
}

bool EscritorDeQuadro::terminar() {
    descarregar();
    if (!arquivo_ || !ok_) {
        desistir();
        return false;
    }
    CloseHandle(arquivo_);
    arquivo_ = nullptr;
    if (MoveFileExW((caminho_ + L".parte").c_str(), caminho_.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW((caminho_ + L".parte").c_str());
    return false;
}

void EscritorDeQuadro::desistir() {
    espera_.clear();
    if (!arquivo_) return;
    CloseHandle(arquivo_);
    arquivo_ = nullptr;
    DeleteFileW((caminho_ + L".parte").c_str());
}

const std::wstring& arquivo_do_quadro() {
    static const std::wstring caminho = pasta_arcspot() + L"quadro.arcq";
    return caminho;
}

// ---------------------------------------------------------------- começar e terminar

Captura& captura() {
    static Captura c;
    return c;
}

bool Captura::comecar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const std::string& textos) {
    if (gravando() || !d || !tela) return false;
    if (!escritor_.abrir(arquivo_do_quadro())) return false;
    d_ = d;
    tela_ = tela;
    tela_->AddRef();
    textos_ = textos;
    desenhos_ = 0;
    ligacoes = Ligacoes();
    avisos_.clear();
    estados_.clear();
    outras_ = 0;
    espelho_.clear();
    le_comprimidas_ = -1;
    fvf_ = por_fora_ = 0;
    conferindo_ = false;
    for (auto& v : g_passaram_direto) v = 0;
    std::fill(std::begin(texturas_), std::end(texturas_), 0u);
    std::fill(std::begin(alvos_), std::end(alvos_), Alvo{});
    profundidade_ = {};
    conferir_texturas_ = conferir_alvos_ = true;
    thread_ = GetCurrentThreadId();
    gravando_.store(true, std::memory_order_release);
    tentar([&] {
        gravar_alvos();
        gravar_ajustes();
        escritor_.bloco(kComeco, 0);
    });
    return gravando();
}

bool Captura::terminar() {
    bool ok = false;
    tentar([&] {
        gravar_imagem();
        for (const char* nome : kNaoGravados) {
            const uint32_t n = g_passaram_direto[posicao_de(nome)];
            if (n) avisos_[std::string("pedido que nao e gravado: ") + nome] += n;
        }
        if (outras_) avisos_["pedidos de outras threads, que ficaram de fora"] += outras_;
        std::string t = textos_ + formatar("desenhos=%u\najustes_por_fora=%u\n", desenhos_, por_fora_);
        for (const auto& a : avisos_) t += "aviso=" + a.first + formatar(" (%u)\n", a.second);
        escritor_.bloco(kTexto, t.size());
        escritor_.bytes(t.data(), t.size());
        escritor_.bloco(kFim, 0);
        ok = true;
    });
    if (!ok) return false;  // já foi cancelada
    bytes_ = escritor_.escritos();
    ok = escritor_.terminar();
    soltar();
    if (!ok) registrar("quadro: ERRO ao gravar o arquivo (disco cheio?)");
    if (ok && por_fora_) registrar(formatar("quadro: %u ajustes mudados por blocos de estado, gravados tambem", por_fora_));
    for (const auto& a : avisos_) registrar("quadro: " + a.first + formatar(" (%u)", a.second));
    return ok;
}

void Captura::cancelar(const char* motivo) {
    if (!gravando()) return;
    registrar(std::string("quadro: gravacao cancelada, ") + motivo);
    escritor_.desistir();
    soltar();
}

void Captura::soltar() {
    gravando_.store(false, std::memory_order_release);
    soltar_um(folha_);
    soltar_um(molde_);
    for (IUnknown* s : seguros_) s->Release();
    for (Registro& r : registros_) {
        if (r.objeto) r.objeto->Release();
    }
    seguros_.clear();
    superficies_.clear();
    ids_.clear();
    std::deque<Registro>().swap(registros_);
    soltar_um(tela_);
    d_ = nullptr;
}

bool Captura::minha() {
    if (!gravando()) return false;
    if (GetCurrentThreadId() == thread_) return true;
    outras_.fetch_add(1, std::memory_order_relaxed);
    return false;
}

void Captura::soltar_pacote(uint32_t tipo) {
    const bool novidade = lembrar(tipo);
    if (conferindo_) {
        if (!novidade) return;
        ++por_fora_;
    }
    escritor_.bloco(tipo, pacote_.tamanho());
    escritor_.bytes(pacote_.dados(), pacote_.tamanho());
}

// Guarda no espelho o ajuste que está no pacote. Falso se ele já era esse.
bool Captura::lembrar(uint32_t tipo) {
    const auto u = [&](size_t i) { return ler_em<uint32_t>(pacote_.dados(), i * 4); };
    uint64_t chave = static_cast<uint64_t>(tipo) << 32;
    std::vector<uint8_t> agora(pacote_.dados(), pacote_.dados() + pacote_.tamanho());
    switch (tipo) {
        case POSICAO(SetVertexShaderConstantF): case POSICAO(SetVertexShaderConstantI): case POSICAO(SetVertexShaderConstantB):
        case POSICAO(SetPixelShaderConstantF): case POSICAO(SetPixelShaderConstantI): case POSICAO(SetPixelShaderConstantB): {
            const bool logica = tipo == POSICAO(SetVertexShaderConstantB) || tipo == POSICAO(SetPixelShaderConstantB);
            const size_t cada = logica ? 4 : 16, de = u(0) * cada, n = u(1) * cada;
            if (logica) {  // a placa devolve só 0 ou 1
                for (size_t i = 0; i < u(1); ++i) {
                    const uint32_t v = u(2 + i) != 0;
                    std::memcpy(&agora[8 + i * 4], &v, 4);
                }
            }
            std::vector<uint8_t>& tem = espelho_[chave];
            const bool cabia = tem.size() >= de + n;
            if (!cabia) tem.resize(de + n);
            if (cabia && std::memcmp(tem.data() + de, agora.data() + 8, n) == 0) return false;
            std::memcpy(tem.data() + de, agora.data() + 8, n);
            return true;
        }
        case POSICAO(SetStreamSource):
            if (u(1) == 0) std::fill(agora.begin() + 4, agora.end(), static_cast<uint8_t>(0));  // sem buffer, o resto não importa
            [[fallthrough]];
        case POSICAO(SetClipPlane): case POSICAO(SetRenderState): case POSICAO(SetTexture): case POSICAO(SetStreamSourceFreq):
        case POSICAO(SetTransform): chave |= u(0); break;
        case POSICAO(SetSamplerState): case POSICAO(SetTextureStageState): chave |= u(0) << 8 | u(1); break;
        case POSICAO(SetVertexDeclaration): fvf_ = 0; break;
        case POSICAO(SetFVF):
            fvf_ = u(0);
            espelho_.erase(static_cast<uint64_t>(POSICAO(SetVertexDeclaration)) << 32);
            return true;
        case POSICAO(SetViewport): case POSICAO(SetScissorRect): case POSICAO(SetMaterial): case POSICAO(SetVertexShader):
        case POSICAO(SetPixelShader): case POSICAO(SetIndices): break;
        default: return true;
    }
    std::vector<uint8_t>& tem = espelho_[chave];
    if (tem == agora) return false;
    tem = std::move(agora);
    return true;
}

// Trocar o alvo principal volta a área de desenho e o recorte para o tamanho dele, sem outro pedido.
void Captura::vista_trocada() {
    D3DVIEWPORT9 vista = {};
    RECT recorte = {};
    if (SUCCEEDED(d_->GetViewport(&vista))) {
        novo_pacote().bytes(&vista, sizeof vista);
        lembrar(POSICAO(SetViewport));
    }
    if (SUCCEEDED(d_->GetScissorRect(&recorte))) {
        novo_pacote().bytes(&recorte, sizeof recorte);
        lembrar(POSICAO(SetScissorRect));
    }
}

// Um desenho com os vértices no próprio pedido solta os buffers que estavam ligados.
void Captura::buffers_soltos(bool indices_tambem) {
    ligacoes.fluxos[0].id = 0;
    novo_pacote().por(0u, 0u, 0u, 0u);
    lembrar(POSICAO(SetStreamSource));
    if (!indices_tambem) return;
    ligacoes.indices = 0;
    novo_pacote().por(0u);
    lembrar(POSICAO(SetIndices));
}

void Captura::anotar_alvo(DWORD i, const Superficie& s) {
    novo_pacote().por(i).por(s);
    soltar_pacote(POSICAO(SetRenderTarget));
}

// ---------------------------------------------------------------- os recursos

Captura::Registro* Captura::novo(void* chave, IUnknown* objeto, Recurso r, const void* extra, size_t n) {
    registros_.emplace_back();
    Registro& g = registros_.back();
    g.id = r.id = static_cast<uint32_t>(registros_.size());
    g.r = r;
    // Seguro até o fim da gravação: se o jogo soltar e criar outro, o endereço não se repete.
    objeto->AddRef();
    g.objeto = objeto;
    ids_[chave] = g.id;
    const uint32_t faces = r.classe == kCubo ? 6 : 1;
    g.gravada.assign(static_cast<size_t>(faces) * std::max(1u, r.niveis), false);
    escritor_.bloco(kRecurso, sizeof r + n);
    escritor_.bytes(&r, sizeof r);
    escritor_.bytes(extra, n);
    return &g;
}

// Uma textura na memória comum com as mesmas medidas, para receber os blocos comprimidos. Uma superfície
// solta não serve: os níveis menores que um bloco não podem ser criados sozinhos.
IDirect3DTexture9* Captura::molde(const Recurso& r) {
    if (molde_ && molde_de_.largura == r.largura && molde_de_.altura == r.altura && molde_de_.niveis == r.niveis &&
        molde_de_.formato == r.formato) {
        return molde_;
    }
    soltar_um(molde_);
    molde_de_ = r;
    if (FAILED(d_->CreateTexture(r.largura, r.altura, r.niveis, 0, static_cast<D3DFORMAT>(r.formato), D3DPOOL_SYSTEMMEM, &molde_, nullptr))) {
        molde_ = nullptr;
    }
    return molde_;
}

// O Direct3D só promete o GetRenderTargetData para alvos de desenho, mas o DXVK copia qualquer textura da
// placa, byte por byte. Em vez de adivinhar, prova uma vez por gravação, com blocos que nós escrevemos.
bool Captura::le_comprimidas() {
    if (le_comprimidas_ >= 0) return le_comprimidas_ == 1;
    le_comprimidas_ = 0;
    constexpr UINT kLado = 8, kLinhas = 2, kPorLinha = 16;  // 2x2 blocos de DXT1
    const auto criar = [&](D3DPOOL onde) {
        IDirect3DTexture9* t = nullptr;
        return SUCCEEDED(d_->CreateTexture(kLado, kLado, 1, 0, D3DFMT_DXT1, onde, &t, nullptr)) ? t : nullptr;
    };
    const auto valor = [](UINT x, UINT y) { return static_cast<uint8_t>(x * 37 + y * 91 + 13); };
    IDirect3DTexture9 *ida = criar(D3DPOOL_SYSTEMMEM), *placa = criar(D3DPOOL_DEFAULT), *volta = criar(D3DPOOL_SYSTEMMEM);
    IDirect3DSurface9 *de = nullptr, *para = nullptr;
    D3DLOCKED_RECT t = {};
    if (ida && placa && volta && SUCCEEDED(ida->LockRect(0, &t, nullptr, 0)) && t.pBits) {
        for (UINT y = 0; y < kLinhas; ++y) {
            for (UINT x = 0; x < kPorLinha; ++x) static_cast<uint8_t*>(t.pBits)[y * static_cast<size_t>(t.Pitch) + x] = valor(x, y);
        }
        ida->UnlockRect(0);
        if (SUCCEEDED(d_->UpdateTexture(ida, placa)) && SUCCEEDED(placa->GetSurfaceLevel(0, &de)) &&
            SUCCEEDED(volta->GetSurfaceLevel(0, &para)) && SUCCEEDED(d_->GetRenderTargetData(de, para)) &&
            SUCCEEDED(volta->LockRect(0, &t, nullptr, D3DLOCK_READONLY)) && t.pBits) {
            bool igual = true;
            for (UINT y = 0; y < kLinhas; ++y) {
                for (UINT x = 0; x < kPorLinha; ++x) {
                    igual = igual && static_cast<const uint8_t*>(t.pBits)[y * static_cast<size_t>(t.Pitch) + x] == valor(x, y);
                }
            }
            volta->UnlockRect(0);
            le_comprimidas_ = igual ? 1 : 0;
        }
    }
    soltar_um(de);
    soltar_um(para);
    soltar_um(ida);
    soltar_um(placa);
    soltar_um(volta);
    return le_comprimidas_ == 1;
}

uint32_t Captura::id_de(IDirect3DBaseTexture9* t) {
    if (!t) return 0;
    const auto achado = ids_.find(t);
    if (achado != ids_.end()) return achado->second;
    Recurso r = {};
    r.niveis = t->GetLevelCount();
    r.fatias = 1;
    const auto copiar = [&](const D3DSURFACE_DESC& s) {
        r.largura = s.Width;
        r.altura = s.Height;
        r.uso = s.Usage;
        r.formato = s.Format;
        r.lugar = s.Pool;
        // Uma textura comprimida que mora só na placa: se ela não devolve os blocos, sai aberta.
        if (so_na_placa(s) && comprimido(s.Format) && !le_comprimidas()) {
            r.formato = D3DFMT_A8R8G8B8;
            avisar("texturas comprimidas gravadas sem compressao");
        }
    };
    const D3DRESOURCETYPE tipo = t->GetType();
    D3DSURFACE_DESC s = {};
    if (tipo == D3DRTYPE_CUBETEXTURE) {
        r.classe = kCubo;
        if (SUCCEEDED(static_cast<IDirect3DCubeTexture9*>(t)->GetLevelDesc(0, &s))) copiar(s);
    } else if (tipo == D3DRTYPE_VOLUMETEXTURE) {
        r.classe = kVolume;
        D3DVOLUME_DESC v = {};
        if (SUCCEEDED(static_cast<IDirect3DVolumeTexture9*>(t)->GetLevelDesc(0, &v))) {
            r.largura = v.Width;
            r.altura = v.Height;
            r.fatias = v.Depth;
            r.uso = v.Usage;
            r.formato = v.Format;
            r.lugar = v.Pool;
        }
    } else {
        r.classe = kTextura;
        if (SUCCEEDED(static_cast<IDirect3DTexture9*>(t)->GetLevelDesc(0, &s))) copiar(s);
    }
    return novo(t, t, r, nullptr, 0)->id;
}

Superficie Captura::superficie(IDirect3DSurface9* s) {
    if (!s) return {};
    const auto achada = superficies_.find(s);
    if (achada != superficies_.end()) return achada->second;
    D3DSURFACE_DESC desc = {};
    s->GetDesc(&desc);
    Superficie alvo = {};
    IDirect3DBaseTexture9* dona = nullptr;
    if (s != tela_ && SUCCEEDED(s->GetContainer(kTexturaBase, reinterpret_cast<void**>(&dona))) && dona) {
        alvo.id = id_de(dona);
        const Registro& r = *achar(alvo.id);
        const uint32_t faces = r.r.classe == kCubo ? 6 : 1;
        bool achou = false;
        for (uint32_t f = 0; f < faces && !achou; ++f) {
            for (uint32_t n = 0; n < r.r.niveis && !achou; ++n) {
                IDirect3DSurface9* p = parte(*achar(alvo.id), f, n);
                achou = p == s;
                if (achou) alvo.face = f, alvo.nivel = n;
                soltar_um(p);
            }
        }
        if (!achou) avisar("superficie de textura que nao foi achada");
        dona->Release();
    } else {
        Recurso r = {};
        r.classe = s == tela_                          ? kTela
                   : desc.Usage & kUsoProfundidade     ? kProfundidade
                   : desc.Usage & kUsoAlvo             ? kAlvo
                                                       : kFolha;
        r.largura = desc.Width;
        r.altura = desc.Height;
        r.fatias = r.niveis = 1;
        r.uso = desc.Usage;
        r.formato = desc.Format;
        r.lugar = desc.Pool;
        r.amostras = static_cast<uint32_t>(desc.MultiSampleType);
        r.qualidade = desc.MultiSampleQuality;
        alvo.id = novo(s, s, r, nullptr, 0)->id;
    }
    s->AddRef();
    seguros_.push_back(s);
    superficies_[s] = alvo;
    return alvo;
}

IDirect3DSurface9* Captura::parte(Registro& r, uint32_t face, uint32_t nivel) {
    IDirect3DSurface9* s = nullptr;
    switch (r.r.classe) {
        case kTextura:
            if (FAILED(static_cast<IDirect3DTexture9*>(r.objeto)->GetSurfaceLevel(nivel, &s))) s = nullptr;
            break;
        case kCubo:
            if (FAILED(static_cast<IDirect3DCubeTexture9*>(r.objeto)->GetCubeMapSurface(static_cast<D3DCUBEMAP_FACES>(face), nivel, &s))) {
                s = nullptr;
            }
            break;
        case kAlvo: case kProfundidade: case kFolha: case kTela:
            s = static_cast<IDirect3DSurface9*>(r.objeto);
            s->AddRef();
            break;
        default: break;
    }
    return s;
}

void Captura::conteudo(uint32_t id, uint32_t face, uint32_t nivel, uint32_t quantas, uint32_t por_linha, const void* p, size_t passo) {
    const Conteudo c = {id, face, nivel, quantas, por_linha};
    escritor_.bloco(kConteudo, sizeof c + static_cast<size_t>(quantas) * por_linha);
    escritor_.bytes(&c, sizeof c);
    for (uint32_t y = 0; y < quantas; ++y) escritor_.bytes(static_cast<const uint8_t*>(p) + y * passo, por_linha);
}

// Uma superfície na memória comum, para onde a placa copia o que mora nela.
IDirect3DSurface9* Captura::folha(UINT largura, UINT altura, D3DFORMAT formato) {
    if (folha_ && folha_desc_.Width == largura && folha_desc_.Height == altura && folha_desc_.Format == formato) return folha_;
    soltar_um(folha_);
    if (FAILED(d_->CreateOffscreenPlainSurface(largura, altura, formato, D3DPOOL_SYSTEMMEM, &folha_, nullptr))) folha_ = nullptr;
    folha_desc_.Width = largura;
    folha_desc_.Height = altura;
    folha_desc_.Format = formato;
    return folha_;
}

bool Captura::gravar_pontos(Registro& r, uint32_t face, uint32_t nivel, IDirect3DSurface9* s) {
    D3DSURFACE_DESC desc = {};
    if (FAILED(s->GetDesc(&desc)) || !medida(r.r.formato).bytes || r.r.amostras) return false;
    const auto copiar = [&](IDirect3DSurface9* de) {
        D3DLOCKED_RECT t = {};
        if (!de || FAILED(de->LockRect(&t, nullptr, D3DLOCK_READONLY)) || !t.pBits) return false;
        conteudo(r.id, face, nivel, linhas(r.r.formato, desc.Height), bytes_por_linha(r.r.formato, desc.Width), t.pBits,
                 static_cast<size_t>(t.Pitch));
        de->UnlockRect();
        return true;
    };
    const auto da_placa = [&](IDirect3DSurface9* de, D3DFORMAT formato) {
        IDirect3DSurface9* f = folha(desc.Width, desc.Height, formato);
        return f && SUCCEEDED(d_->GetRenderTargetData(de, f)) && copiar(f);
    };
    if (desc.Usage & kUsoAlvo) return da_placa(s, desc.Format);
    if (!so_na_placa(desc) || r.r.classe == kFolha) return copiar(s);
    if (comprimido(r.r.formato)) {
        IDirect3DSurface9* aqui = nullptr;
        IDirect3DTexture9* m = molde(r.r);
        const bool ok = m && SUCCEEDED(m->GetSurfaceLevel(nivel, &aqui)) && SUCCEEDED(d_->GetRenderTargetData(s, aqui)) && copiar(aqui);
        soltar_um(aqui);
        return ok;
    }
    // Mora só na placa: ela mesma copia para um alvo nosso, que dá para ler.
    IDirect3DSurface9* alvo = nullptr;
    const auto formato = static_cast<D3DFORMAT>(r.r.formato);
    bool ok = SUCCEEDED(d_->CreateRenderTarget(desc.Width, desc.Height, formato, D3DMULTISAMPLE_NONE, 0, FALSE, &alvo, nullptr)) && alvo;
    ok = ok && SUCCEEDED(d_->StretchRect(s, nullptr, alvo, nullptr, D3DTEXF_NONE)) && da_placa(alvo, formato);
    soltar_um(alvo);
    return ok;
}

void Captura::gravar_parte(Registro& r, uint32_t face, uint32_t nivel) {
    const size_t i = static_cast<size_t>(face) * r.r.niveis + nivel;
    if (i >= r.gravada.size() || r.gravada[i]) return;
    r.gravada[i] = true;
    if (r.r.uso & kUsoProfundidade) return avisar("profundidade de antes do quadro, que a placa nao deixa ler");
    if (r.r.formato == quatro_letras('N', 'U', 'L', 'L')) return;  // alvo sem pontos, só para desenhar profundidade
    IDirect3DSurface9* s = parte(r, face, nivel);
    if (!s || !gravar_pontos(r, face, nivel, s)) {
        avisar(formatar("textura ou alvo que nao deu para ler: formato %u, uso %#x, lugar %u", r.r.formato, r.r.uso, r.r.lugar));
    }
    soltar_um(s);
}

void Captura::gravar_volume(Registro& r) {
    auto* t = static_cast<IDirect3DVolumeTexture9*>(r.objeto);
    for (uint32_t n = 0; n < r.r.niveis; ++n) {
        D3DLOCKED_BOX b = {};
        if (!medida(r.r.formato).bytes || FAILED(t->LockBox(n, &b, nullptr, D3DLOCK_READONLY)) || !b.pBits) {
            return avisar("textura de volume que nao deu para ler");
        }
        for (uint32_t f = 0; f < no_nivel(r.r.fatias, n); ++f) {
            conteudo(r.id, f, n, linhas(r.r.formato, no_nivel(r.r.altura, n)), bytes_por_linha(r.r.formato, no_nivel(r.r.largura, n)),
                     static_cast<const uint8_t*>(b.pBits) + static_cast<size_t>(f) * static_cast<size_t>(b.SlicePitch),
                     static_cast<size_t>(b.RowPitch));
        }
        t->UnlockBox(n);
    }
}

void Captura::gravar_textura(Registro& r) {
    if (r.toda) return;
    r.toda = true;
    if (r.r.classe == kVolume) return gravar_volume(r);
    const uint32_t faces = r.r.classe == kCubo ? 6 : 1;
    for (uint32_t f = 0; f < faces; ++f) {
        for (uint32_t n = 0; n < r.r.niveis; ++n) gravar_parte(r, f, n);
    }
}

template <class B>
uint32_t Captura::buffer(B* b, Recurso r) {
    Registro& g = *novo(b, b, r, nullptr, 0);
    void* p = nullptr;
    if (FAILED(b->Lock(0, 0, &p, D3DLOCK_READONLY)) || !p) {
        avisar("buffer que nao deu para ler");
        return g.id;
    }
    // Um buffer que o jogo reescreve no meio do quadro: guarda como está, para achar o que mudar.
    if (r.uso & kUsoDinamico) g.copia.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + r.largura);
    conteudo(g.id, 0, 0, 1, r.largura, g.copia.empty() ? p : g.copia.data(), 0);
    b->Unlock();
    return g.id;
}

uint32_t Captura::id_de(IDirect3DVertexBuffer9* b) {
    if (!b) return 0;
    const auto achado = ids_.find(b);
    if (achado != ids_.end()) return achado->second;
    D3DVERTEXBUFFER_DESC d = {};
    b->GetDesc(&d);
    Recurso r = {};
    r.classe = kVertices;
    r.largura = d.Size;
    r.uso = d.Usage;
    r.lugar = d.Pool;
    return buffer(b, r);
}

uint32_t Captura::id_de(IDirect3DIndexBuffer9* b) {
    if (!b) return 0;
    const auto achado = ids_.find(b);
    if (achado != ids_.end()) return achado->second;
    D3DINDEXBUFFER_DESC d = {};
    b->GetDesc(&d);
    Recurso r = {};
    r.classe = kIndices;
    r.largura = d.Size;
    r.uso = d.Usage;
    r.formato = d.Format;
    r.lugar = d.Pool;
    return buffer(b, r);
}

uint32_t Captura::id_de(IDirect3DVertexDeclaration9* f) {
    if (!f) return 0;
    const auto achado = ids_.find(f);
    if (achado != ids_.end()) return achado->second;
    D3DVERTEXELEMENT9 e[65] = {};
    UINT n = 65;
    if (FAILED(f->GetDeclaration(e, &n)) || n > 65) {
        avisar("formato de vertice que nao deu para ler");
        n = 0;
    }
    Recurso r = {};
    r.classe = kFormatoDeVertice;
    r.largura = n;
    return novo(f, f, r, e, n * sizeof e[0])->id;
}

namespace {
template <class S>
std::vector<uint8_t> codigo_de(S* s) {
    UINT n = 0;
    if (FAILED(s->GetFunction(nullptr, &n)) || !n) return {};
    std::vector<uint8_t> c(n);
    if (FAILED(s->GetFunction(c.data(), &n))) return {};
    return c;
}
}  // namespace

uint32_t Captura::id_de(IDirect3DVertexShader9* s) {
    if (!s) return 0;
    const auto achado = ids_.find(s);
    if (achado != ids_.end()) return achado->second;
    const std::vector<uint8_t> c = codigo_de(s);
    if (c.empty()) avisar("shader que nao deu para ler");
    Recurso r = {};
    r.classe = kShaderV;
    r.largura = static_cast<uint32_t>(c.size());
    return novo(s, s, r, c.data(), c.size())->id;
}

uint32_t Captura::id_de(IDirect3DPixelShader9* s) {
    if (!s) return 0;
    const auto achado = ids_.find(s);
    if (achado != ids_.end()) return achado->second;
    const std::vector<uint8_t> c = codigo_de(s);
    if (c.empty()) avisar("shader que nao deu para ler");
    Recurso r = {};
    r.classe = kShaderP;
    r.largura = static_cast<uint32_t>(c.size());
    return novo(s, s, r, c.data(), c.size())->id;
}

// ---------------------------------------------------------------- antes de cada desenho

void Captura::textura_trocada(DWORD lugar, uint32_t id) {
    if (lugar >= kTexturaDeVertice && lugar < kTexturaDeVertice + 4) lugar = lugar - kTexturaDeVertice + 16;
    if (lugar >= 20 || texturas_[lugar] == id) return;
    texturas_[lugar] = id;
    conferir_texturas_ = true;
}

void Captura::alvo_trocado(DWORD i, const Superficie& s) {
    if (i < 4) alvos_[i] = s;
    conferir_alvos_ = true;
}

void Captura::profundidade_trocada(const Superficie& s) {
    profundidade_ = s;
    conferir_alvos_ = true;
}

void Captura::estado(uint32_t qual, DWORD valor) {
    DWORD& tem = estados_[qual];
    if ((qual == kZ || qual == kStencil) && tem != valor) conferir_alvos_ = true;
    tem = valor;
}

void Captura::vai_usar(const Superficie& s, bool apaga_tudo) {
    Registro* r = achar(s.id);
    if (!r) return;
    const size_t i = static_cast<size_t>(s.face) * r->r.niveis + s.nivel;
    if (apaga_tudo && i < r->gravada.size()) r->gravada[i] = true;
    gravar_parte(*r, s.face, s.nivel);
}

void Captura::antes_de_desenhar() {
    conferir_ajustes();
    if (conferir_alvos_) {
        conferir_alvos_ = false;
        for (const Alvo& a : alvos_) vai_usar(a, false);
        if (estados_[kZ] || estados_[kStencil]) vai_usar(profundidade_, false);
    }
    if (conferir_texturas_) {
        conferir_texturas_ = false;
        for (uint32_t id : texturas_) {
            if (Registro* r = achar(id)) gravar_textura(*r);
        }
    }
}

void Captura::comparar_faixa(uint32_t id, uint64_t de, uint64_t ate) {
    Registro* r = achar(id);
    if (!r || r->copia.empty()) return;
    ate = std::min<uint64_t>(ate, r->copia.size());
    if (de >= ate) return;
    const auto inicio = static_cast<UINT>(de), n = static_cast<UINT>(ate - de);
    void* p = nullptr;
    const HRESULT hr = r->r.classe == kVertices ? static_cast<IDirect3DVertexBuffer9*>(r->objeto)->Lock(inicio, n, &p, D3DLOCK_READONLY)
                                                : static_cast<IDirect3DIndexBuffer9*>(r->objeto)->Lock(inicio, n, &p, D3DLOCK_READONLY);
    if (FAILED(hr) || !p) return avisar("buffer que nao deu para reler");
    // Ler direto dessa memória é lento; uma passada só, para a nossa.
    static std::vector<uint8_t> lido;
    lido.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
    if (r->r.classe == kVertices) static_cast<IDirect3DVertexBuffer9*>(r->objeto)->Unlock();
    else static_cast<IDirect3DIndexBuffer9*>(r->objeto)->Unlock();
    uint8_t* antes = r->copia.data() + inicio;
    if (std::memcmp(antes, lido.data(), n) == 0) return;
    UINT a = 0, b = n;
    while (antes[a] == lido[a]) ++a;
    while (antes[b - 1] == lido[b - 1]) --b;
    std::memcpy(antes + a, lido.data() + a, b - a);
    escritor_.bloco(kMudou, 8 + (b - a));
    const uint32_t cabeca[2] = {id, inicio + a};
    escritor_.bytes(cabeca, sizeof cabeca);
    escritor_.bytes(lido.data() + a, b - a);
}

void Captura::ler_vertices(int64_t primeiro, uint32_t quantos, bool com_indices) {
    ligacoes.vertices(primeiro, quantos, com_indices, [&](const Faixa& f) { comparar_faixa(f.id, f.de, f.ate); });
}

void Captura::ler_indices(uint32_t primeiro, uint32_t quantos) {
    const Registro* r = achar(ligacoes.indices);
    if (!r) return;
    const uint64_t cada = r->r.formato == D3DFMT_INDEX32 ? 4 : 2;
    comparar_faixa(ligacoes.indices, primeiro * cada, (static_cast<uint64_t>(primeiro) + quantos) * cada);
}

// O Clear costuma ser a primeira coisa num alvo. Se ele cobre tudo, o que havia antes não importa, e
// deixar de gravar isso poupa dezenas de megabytes.
void Captura::antes_de_limpar(DWORD quantos, DWORD o_que) {
    conferir_ajustes();
    D3DVIEWPORT9 v = {};
    d_->GetViewport(&v);
    const bool livre = quantos == 0 && !estados_[kRecorte] && v.X == 0 && v.Y == 0;
    const auto cobre = [&](const Alvo& a) {
        const Registro* r = achar(a.id);
        return r && livre && v.Width >= no_nivel(r->r.largura, a.nivel) && v.Height >= no_nivel(r->r.altura, a.nivel);
    };
    if (o_que & 1) {  // D3DCLEAR_TARGET
        for (const Alvo& a : alvos_) vai_usar(a, cobre(a));
    }
    if (o_que & 2) vai_usar(profundidade_, cobre(profundidade_));  // D3DCLEAR_ZBUFFER
}

// O jogo trocou o conteúdo de uma textura (UpdateTexture). Se ela ainda não foi usada, tudo bem: será
// lida já com o conteúdo novo.
void Captura::conteudo_trocado(void* recurso) {
    const auto achado = ids_.find(recurso);
    if (achado != ids_.end() && achar(achado->second)->toda) avisar("textura trocada no meio do quadro, depois de usada");
}

// ---------------------------------------------------------------- o começo e o fim do quadro

void Captura::gravar_alvos() {
    superficie(tela_);  // sempre a primeira
    for (DWORD i = 0; i < 4; ++i) {
        IDirect3DSurface9* s = nullptr;
        if (FAILED(d_->GetRenderTarget(i, &s))) s = nullptr;
        const Superficie a = superficie(s);
        alvo_trocado(i, a);
        if (i > 0 || s) anotar_alvo(i, a);
        soltar_um(s);
    }
    IDirect3DSurface9* z = nullptr;
    if (FAILED(d_->GetDepthStencilSurface(&z))) z = nullptr;
    profundidade_trocada(superficie(z));
    novo_pacote().por(profundidade_);
    soltar_pacote(POSICAO(SetDepthStencilSurface));
    soltar_um(z);
}

void Captura::gravar_ajustes() {
    D3DVIEWPORT9 vista = {};
    RECT recorte = {};
    if (SUCCEEDED(d_->GetViewport(&vista))) {
        novo_pacote().bytes(&vista, sizeof vista);
        soltar_pacote(POSICAO(SetViewport));
    }
    if (SUCCEEDED(d_->GetScissorRect(&recorte))) {
        novo_pacote().bytes(&recorte, sizeof recorte);
        soltar_pacote(POSICAO(SetScissorRect));
    }
    for (DWORD e : kEstados) {
        DWORD v = 0;
        if (FAILED(d_->GetRenderState(static_cast<D3DRENDERSTATETYPE>(e), &v))) continue;
        estado(e, v);
        anotar(POSICAO(SetRenderState), e, v);
    }
    for (DWORD i = 0; i < 20; ++i) {
        const DWORD lugar = lugar_da_textura(i);
        for (DWORD q = 1; q <= 13; ++q) {
            DWORD v = 0;
            if (SUCCEEDED(d_->GetSamplerState(lugar, static_cast<D3DSAMPLERSTATETYPE>(q), &v))) anotar(POSICAO(SetSamplerState), lugar, q, v);
        }
        IDirect3DBaseTexture9* t = nullptr;
        if (FAILED(d_->GetTexture(lugar, &t))) continue;
        const uint32_t id = id_de(t);
        textura_trocada(lugar, id);
        anotar(POSICAO(SetTexture), lugar, id);
        soltar_um(t);
    }
    for (DWORD i = 0; i < 8; ++i) {
        for (DWORD q : kEstadosDeEtapa) {
            DWORD v = 0;
            if (SUCCEEDED(d_->GetTextureStageState(i, static_cast<D3DTEXTURESTAGESTATETYPE>(q), &v))) {
                anotar(POSICAO(SetTextureStageState), i, q, v);
            }
        }
    }
    for (DWORD q : {2, 3, 16, 17, 18, 19, 20, 21, 22, 23, 256}) {
        D3DMATRIX m = {};
        if (FAILED(d_->GetTransform(static_cast<D3DTRANSFORMSTATETYPE>(q), &m))) continue;
        novo_pacote().por(q).bytes(&m, sizeof m);
        soltar_pacote(POSICAO(SetTransform));
    }
    D3DMATERIAL9 material = {};
    if (SUCCEEDED(d_->GetMaterial(&material))) {
        novo_pacote().bytes(&material, sizeof material);
        soltar_pacote(POSICAO(SetMaterial));
    }
    for (DWORD i = 0; i < 6; ++i) {
        float p[4] = {};
        if (FAILED(d_->GetClipPlane(i, p))) continue;
        novo_pacote().por(i).bytes(p, sizeof p);
        soltar_pacote(POSICAO(SetClipPlane));
    }

    float f[256 * 4] = {};
    int inteiros[16 * 4] = {};
    BOOL logicos[16] = {};
    const auto constantes = [&](int funcao, HRESULT hr, UINT quantas, const void* p, size_t cada) {
        if (FAILED(hr)) return avisar("constantes de shader que nao deu para ler");
        novo_pacote().por(0u, quantas).bytes(p, quantas * cada);
        soltar_pacote(static_cast<uint32_t>(funcao));
    };
    constantes(POSICAO(SetVertexShaderConstantF), d_->GetVertexShaderConstantF(0, f, 256), 256, f, 16);
    constantes(POSICAO(SetPixelShaderConstantF), d_->GetPixelShaderConstantF(0, f, 224), 224, f, 16);
    constantes(POSICAO(SetVertexShaderConstantI), d_->GetVertexShaderConstantI(0, inteiros, 16), 16, inteiros, 16);
    constantes(POSICAO(SetPixelShaderConstantI), d_->GetPixelShaderConstantI(0, inteiros, 16), 16, inteiros, 16);
    constantes(POSICAO(SetVertexShaderConstantB), d_->GetVertexShaderConstantB(0, logicos, 16), 16, logicos, 4);
    constantes(POSICAO(SetPixelShaderConstantB), d_->GetPixelShaderConstantB(0, logicos, 16), 16, logicos, 4);

    IDirect3DVertexShader9* vs = nullptr;
    if (FAILED(d_->GetVertexShader(&vs))) vs = nullptr;
    anotar(POSICAO(SetVertexShader), id_de(vs));
    soltar_um(vs);
    IDirect3DPixelShader9* ps = nullptr;
    if (FAILED(d_->GetPixelShader(&ps))) ps = nullptr;
    anotar(POSICAO(SetPixelShader), id_de(ps));
    soltar_um(ps);
    IDirect3DVertexDeclaration9* formato = nullptr;
    if (FAILED(d_->GetVertexDeclaration(&formato))) formato = nullptr;
    DWORD fvf = 0;
    if (FAILED(d_->GetFVF(&fvf))) fvf = 0;
    if (fvf_ && fvf == fvf_) {
        // Continua o do SetFVF. O Direct3D também mostra ele como um formato, mas trocar um pelo outro é à toa.
    } else if (formato) {
        anotar(POSICAO(SetVertexDeclaration), id_de(formato));
    } else if (fvf) {
        anotar(POSICAO(SetFVF), fvf);
    }
    soltar_um(formato);
    for (UINT i = 0; i < Ligacoes::kFluxos; ++i) {
        IDirect3DVertexBuffer9* b = nullptr;
        UINT inicio = 0, passo = 0, vezes = 1;
        if (FAILED(d_->GetStreamSource(i, &b, &inicio, &passo))) b = nullptr;
        if (FAILED(d_->GetStreamSourceFreq(i, &vezes))) vezes = 1;
        ligacoes.fluxos[i] = {id_de(b), inicio, passo, vezes};
        anotar(POSICAO(SetStreamSource), i, ligacoes.fluxos[i].id, inicio, passo);
        anotar(POSICAO(SetStreamSourceFreq), i, vezes);
        soltar_um(b);
    }
    IDirect3DIndexBuffer9* indices = nullptr;
    if (FAILED(d_->GetIndices(&indices))) indices = nullptr;
    ligacoes.indices = id_de(indices);
    anotar(POSICAO(SetIndices), ligacoes.indices);
    soltar_um(indices);
}

// Um bloco de estado (IDirect3DStateBlock9) muda os ajustes sem passar pelo device: é assim que o texto do
// FusionFix se desenha. Então, antes de cada desenho, tudo é lido de novo, e o que não bate com o espelho
// entra na gravação como se o jogo tivesse pedido. São centenas de leituras por desenho, mas só neste quadro.
void Captura::conferir_ajustes() {
    conferindo_ = true;
    gravar_ajustes();
    conferindo_ = false;
}

void Captura::gravar_imagem() {
    D3DSURFACE_DESC desc = {};
    D3DLOCKED_RECT t = {};
    IDirect3DSurface9* f = nullptr;
    if (SUCCEEDED(tela_->GetDesc(&desc))) f = folha(desc.Width, desc.Height, desc.Format);
    if (!f || FAILED(d_->GetRenderTargetData(tela_, f)) || FAILED(f->LockRect(&t, nullptr, D3DLOCK_READONLY)) || !t.pBits) {
        return avisar("a imagem do jogo nao deu para ler, entao nao ha com o que comparar");
    }
    const uint32_t cabeca[4] = {desc.Width, desc.Height, static_cast<uint32_t>(desc.Format), bytes_por_linha(desc.Format, desc.Width)};
    escritor_.bloco(kImagem, sizeof cabeca + static_cast<size_t>(cabeca[3]) * desc.Height);
    escritor_.bytes(cabeca, sizeof cabeca);
    for (UINT y = 0; y < desc.Height; ++y) {
        escritor_.bytes(static_cast<const uint8_t*>(t.pBits) + static_cast<size_t>(y) * static_cast<size_t>(t.Pitch), cabeca[3]);
    }
    f->UnlockRect();
}

// ---------------------------------------------------------------- as funções da tabela

namespace {

IDirect3DDevice9* dev(Capa* eu) { return dentro<IDirect3DDevice9>(eu); }

// Faz o pedido de verdade e, se ele deu certo, anota. `antes` roda primeiro: é quando se lê o que o
// pedido vai usar ou apagar.
template <class Antes, class Chamar, class Anotar>
HRESULT passar(Antes antes, Chamar chamar, Anotar anotar) {
    Captura& c = captura();
    const bool minha = c.minha();
    if (minha) c.tentar([&] { antes(c); });
    const HRESULT hr = chamar();
    if (minha && SUCCEEDED(hr)) c.tentar([&] { anotar(c); });
    return hr;
}
void nada(Captura&) {}

#define FUNCAO(nome, ...) HRESULT STDMETHODCALLTYPE g_##nome(Capa* eu, ##__VA_ARGS__)
#define POR(nome, ...) c.anotar(POSICAO(nome), __VA_ARGS__)

FUNCAO(SetRenderTarget, DWORD i, IDirect3DSurface9* s) {
    return passar(nada, [&] { return dev(eu)->SetRenderTarget(i, s); }, [&](Captura& c) {
        const Superficie a = c.superficie(s);
        c.alvo_trocado(i, a);
        c.anotar_alvo(i, a);
        if (i == 0) c.vista_trocada();
    });
}
FUNCAO(SetDepthStencilSurface, IDirect3DSurface9* s) {
    return passar(nada, [&] { return dev(eu)->SetDepthStencilSurface(s); }, [&](Captura& c) {
        const Superficie a = c.superficie(s);
        c.profundidade_trocada(a);
        c.novo_pacote().por(a);
        c.soltar_pacote(POSICAO(SetDepthStencilSurface));
    });
}
FUNCAO(BeginScene) {
    return passar(nada, [&] { return dev(eu)->BeginScene(); }, [&](Captura& c) { c.anotar(POSICAO(BeginScene)); });
}
FUNCAO(EndScene) {
    return passar(nada, [&] { return dev(eu)->EndScene(); }, [&](Captura& c) { c.anotar(POSICAO(EndScene)); });
}
FUNCAO(Clear, DWORD n, const D3DRECT* r, DWORD o_que, D3DCOLOR cor, float z, DWORD stencil) {
    return passar([&](Captura& c) { c.antes_de_limpar(r ? n : 0, o_que); },
                  [&] { return dev(eu)->Clear(n, r, o_que, cor, z, stencil); }, [&](Captura& c) {
                      const DWORD quantos = r ? n : 0;
                      c.novo_pacote().por(quantos, o_que, cor, z, stencil).bytes(r, quantos * sizeof *r);
                      c.soltar_pacote(POSICAO(Clear));
                  });
}
FUNCAO(SetTransform, D3DTRANSFORMSTATETYPE q, const D3DMATRIX* m) {
    return passar(nada, [&] { return dev(eu)->SetTransform(q, m); }, [&](Captura& c) {
        c.novo_pacote().por(q).bytes(m, sizeof *m);
        c.soltar_pacote(POSICAO(SetTransform));
    });
}
FUNCAO(SetViewport, const D3DVIEWPORT9* v) {
    return passar(nada, [&] { return dev(eu)->SetViewport(v); }, [&](Captura& c) {
        c.novo_pacote().bytes(v, sizeof *v);
        c.soltar_pacote(POSICAO(SetViewport));
    });
}
FUNCAO(SetMaterial, const D3DMATERIAL9* m) {
    return passar(nada, [&] { return dev(eu)->SetMaterial(m); }, [&](Captura& c) {
        c.novo_pacote().bytes(m, sizeof *m);
        c.soltar_pacote(POSICAO(SetMaterial));
    });
}
FUNCAO(SetClipPlane, DWORD i, const float* p) {
    return passar(nada, [&] { return dev(eu)->SetClipPlane(i, p); }, [&](Captura& c) {
        c.novo_pacote().por(i).bytes(p, 16);
        c.soltar_pacote(POSICAO(SetClipPlane));
    });
}
FUNCAO(SetScissorRect, const RECT* r) {
    return passar(nada, [&] { return dev(eu)->SetScissorRect(r); }, [&](Captura& c) {
        c.novo_pacote().bytes(r, sizeof *r);
        c.soltar_pacote(POSICAO(SetScissorRect));
    });
}
FUNCAO(SetRenderState, D3DRENDERSTATETYPE q, DWORD v) {
    return passar(nada, [&] { return dev(eu)->SetRenderState(q, v); }, [&](Captura& c) {
        c.estado(q, v);
        POR(SetRenderState, q, v);
    });
}
FUNCAO(SetTextureStageState, DWORD i, D3DTEXTURESTAGESTATETYPE q, DWORD v) {
    return passar(nada, [&] { return dev(eu)->SetTextureStageState(i, q, v); }, [&](Captura& c) { POR(SetTextureStageState, i, q, v); });
}
FUNCAO(SetSamplerState, DWORD i, D3DSAMPLERSTATETYPE q, DWORD v) {
    return passar(nada, [&] { return dev(eu)->SetSamplerState(i, q, v); }, [&](Captura& c) { POR(SetSamplerState, i, q, v); });
}
FUNCAO(SetTexture, DWORD i, IDirect3DBaseTexture9* t) {
    return passar(nada, [&] { return dev(eu)->SetTexture(i, t); }, [&](Captura& c) {
        const uint32_t id = c.id_de(t);
        c.textura_trocada(i, id);
        POR(SetTexture, i, id);
    });
}
FUNCAO(SetVertexDeclaration, IDirect3DVertexDeclaration9* f) {
    return passar(nada, [&] { return dev(eu)->SetVertexDeclaration(f); }, [&](Captura& c) { POR(SetVertexDeclaration, c.id_de(f)); });
}
FUNCAO(SetFVF, DWORD f) {
    return passar(nada, [&] { return dev(eu)->SetFVF(f); }, [&](Captura& c) { POR(SetFVF, f); });
}
FUNCAO(SetVertexShader, IDirect3DVertexShader9* s) {
    return passar(nada, [&] { return dev(eu)->SetVertexShader(s); }, [&](Captura& c) { POR(SetVertexShader, c.id_de(s)); });
}
FUNCAO(SetPixelShader, IDirect3DPixelShader9* s) {
    return passar(nada, [&] { return dev(eu)->SetPixelShader(s); }, [&](Captura& c) { POR(SetPixelShader, c.id_de(s)); });
}
#define CONSTANTES(nome, tipo, cada)                                                                      \
    FUNCAO(nome, UINT inicio, const tipo* p, UINT n) {                                                    \
        return passar(nada, [&] { return dev(eu)->nome(inicio, p, n); }, [&](Captura& c) {                \
            c.novo_pacote().por(inicio, n).bytes(p, static_cast<size_t>(n) * cada);                       \
            c.soltar_pacote(POSICAO(nome));                                                               \
        });                                                                                               \
    }
CONSTANTES(SetVertexShaderConstantF, float, 16)
CONSTANTES(SetVertexShaderConstantI, int, 16)
CONSTANTES(SetVertexShaderConstantB, BOOL, 4)
CONSTANTES(SetPixelShaderConstantF, float, 16)
CONSTANTES(SetPixelShaderConstantI, int, 16)
CONSTANTES(SetPixelShaderConstantB, BOOL, 4)

FUNCAO(SetStreamSource, UINT i, IDirect3DVertexBuffer9* b, UINT inicio, UINT passo) {
    return passar(nada, [&] { return dev(eu)->SetStreamSource(i, b, inicio, passo); }, [&](Captura& c) {
        const uint32_t id = c.id_de(b);
        if (i < Ligacoes::kFluxos) c.ligacoes.fluxos[i] = {id, inicio, passo, c.ligacoes.fluxos[i].frequencia};
        POR(SetStreamSource, i, id, inicio, passo);
    });
}
FUNCAO(SetStreamSourceFreq, UINT i, UINT v) {
    return passar(nada, [&] { return dev(eu)->SetStreamSourceFreq(i, v); }, [&](Captura& c) {
        if (i < Ligacoes::kFluxos) c.ligacoes.fluxos[i].frequencia = v;
        POR(SetStreamSourceFreq, i, v);
    });
}
FUNCAO(SetIndices, IDirect3DIndexBuffer9* b) {
    return passar(nada, [&] { return dev(eu)->SetIndices(b); }, [&](Captura& c) {
        c.ligacoes.indices = c.id_de(b);
        POR(SetIndices, c.ligacoes.indices);
    });
}
FUNCAO(DrawPrimitive, D3DPRIMITIVETYPE f, UINT primeiro, UINT n) {
    return passar([&](Captura& c) {
        c.antes_de_desenhar();
        c.ler_vertices(primeiro, quantos_indices(f, n), false);
    }, [&] { return dev(eu)->DrawPrimitive(f, primeiro, n); }, [&](Captura& c) {
        c.contar_desenho();
        POR(DrawPrimitive, f, primeiro, n);
    });
}
FUNCAO(DrawIndexedPrimitive, D3DPRIMITIVETYPE f, INT base, UINT menor, UINT vertices, UINT primeiro, UINT n) {
    return passar([&](Captura& c) {
        c.antes_de_desenhar();
        c.ler_vertices(static_cast<int64_t>(base) + menor, vertices, true);
        c.ler_indices(primeiro, quantos_indices(f, n));
    }, [&] { return dev(eu)->DrawIndexedPrimitive(f, base, menor, vertices, primeiro, n); }, [&](Captura& c) {
        c.contar_desenho();
        POR(DrawIndexedPrimitive, f, base, menor, vertices, primeiro, n);
    });
}
FUNCAO(DrawPrimitiveUP, D3DPRIMITIVETYPE f, UINT n, const void* p, UINT passo) {
    return passar([&](Captura& c) { c.antes_de_desenhar(); }, [&] { return dev(eu)->DrawPrimitiveUP(f, n, p, passo); }, [&](Captura& c) {
        c.contar_desenho();
        c.buffers_soltos(false);
        c.novo_pacote().por(f, n, passo).bytes(p, static_cast<size_t>(quantos_indices(f, n)) * passo);
        c.soltar_pacote(POSICAO(DrawPrimitiveUP));
    });
}
FUNCAO(DrawIndexedPrimitiveUP, D3DPRIMITIVETYPE f, UINT menor, UINT vertices, UINT n, const void* indices, D3DFORMAT formato,
       const void* p, UINT passo) {
    return passar([&](Captura& c) { c.antes_de_desenhar(); },
                  [&] { return dev(eu)->DrawIndexedPrimitiveUP(f, menor, vertices, n, indices, formato, p, passo); }, [&](Captura& c) {
                      c.contar_desenho();
                      c.buffers_soltos(true);
                      const uint32_t de_indices = quantos_indices(f, n) * (formato == D3DFMT_INDEX32 ? 4u : 2u);
                      const std::vector<uint8_t> cheios((de_indices + 3) & ~3u);  // os vértices começam alinhados
                      c.novo_pacote().por(f, menor, vertices, n, formato, passo, de_indices).bytes(indices, de_indices)
                          .bytes(cheios.data(), cheios.size() - de_indices).bytes(p, static_cast<size_t>(menor + vertices) * passo);
                      c.soltar_pacote(POSICAO(DrawIndexedPrimitiveUP));
                  });
}

// Um retângulo que pode faltar: {tem, esquerda, cima, direita, baixo}.
void retangulo(Pacote& p, const RECT* r) {
    const RECT vazio = {};
    p.por(r ? 1u : 0u).bytes(r ? r : &vazio, sizeof vazio);
}
FUNCAO(StretchRect, IDirect3DSurface9* de, const RECT* a, IDirect3DSurface9* para, const RECT* b, D3DTEXTUREFILTERTYPE filtro) {
    Superficie s = {}, t = {};
    return passar([&](Captura& c) {
        s = c.superficie(de);
        t = c.superficie(para);
        c.vai_usar(s, false);
        c.vai_usar(t, b == nullptr);
    }, [&] { return dev(eu)->StretchRect(de, a, para, b, filtro); }, [&](Captura& c) {
        Pacote& p = c.novo_pacote().por(s);
        retangulo(p, a);
        p.por(t);
        retangulo(p, b);
        p.por(filtro);
        c.soltar_pacote(POSICAO(StretchRect));
    });
}
FUNCAO(ColorFill, IDirect3DSurface9* s, const RECT* r, D3DCOLOR cor) {
    Superficie t = {};
    return passar([&](Captura& c) {
        t = c.superficie(s);
        c.vai_usar(t, r == nullptr);
    }, [&] { return dev(eu)->ColorFill(s, r, cor); }, [&](Captura& c) {
        Pacote& p = c.novo_pacote().por(t);
        retangulo(p, r);
        p.por(cor);
        c.soltar_pacote(POSICAO(ColorFill));
    });
}
FUNCAO(UpdateTexture, IDirect3DBaseTexture9* de, IDirect3DBaseTexture9* para) {
    return passar(nada, [&] { return dev(eu)->UpdateTexture(de, para); }, [&](Captura& c) { c.conteudo_trocado(para); });
}
FUNCAO(UpdateSurface, IDirect3DSurface9* de, const RECT* r, IDirect3DSurface9* para, const POINT* onde) {
    return passar(nada, [&] { return dev(eu)->UpdateSurface(de, r, para, onde); }, [&](Captura& c) {
        IDirect3DBaseTexture9* dona = nullptr;
        if (FAILED(para->GetContainer(kTexturaBase, reinterpret_cast<void**>(&dona))) || !dona) return;
        c.conteudo_trocado(dona);
        dona->Release();
    });
}

}  // namespace

const std::vector<Nossa>& funcoes_da_captura() {
#define NOSSA(nome) {POSICAO(nome), reinterpret_cast<void*>(&g_##nome)}
    static const std::vector<Nossa> lista = {
        NOSSA(SetRenderTarget), NOSSA(SetDepthStencilSurface), NOSSA(BeginScene), NOSSA(EndScene), NOSSA(Clear), NOSSA(SetTransform),
        NOSSA(SetViewport), NOSSA(SetMaterial), NOSSA(SetClipPlane), NOSSA(SetScissorRect), NOSSA(SetRenderState),
        NOSSA(SetTextureStageState), NOSSA(SetSamplerState), NOSSA(SetTexture), NOSSA(SetVertexDeclaration), NOSSA(SetFVF),
        NOSSA(SetVertexShader), NOSSA(SetPixelShader), NOSSA(SetVertexShaderConstantF), NOSSA(SetVertexShaderConstantI),
        NOSSA(SetVertexShaderConstantB), NOSSA(SetPixelShaderConstantF), NOSSA(SetPixelShaderConstantI), NOSSA(SetPixelShaderConstantB),
        NOSSA(SetStreamSource), NOSSA(SetStreamSourceFreq), NOSSA(SetIndices), NOSSA(DrawPrimitive), NOSSA(DrawIndexedPrimitive),
        NOSSA(DrawPrimitiveUP), NOSSA(DrawIndexedPrimitiveUP), NOSSA(StretchRect), NOSSA(ColorFill), NOSSA(UpdateTexture),
        NOSSA(UpdateSurface),
    };
    return lista;
}

}  // namespace arc
