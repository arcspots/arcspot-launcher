#include "placa.h"

#include <cstddef>
#include <cstring>
#include <iterator>

namespace arc {
namespace {

// O mesmo ponto no formato de 10 bits por cor, que alguns modos de tela usam.
uint32_t em_10_bits(uint32_t p) {
    const uint32_t r = p >> 16 & 0xFF, g = p >> 8 & 0xFF, b = p & 0xFF;
    return 3u << 30 | (r << 2 | r >> 6) << 20 | (g << 2 | g >> 6) << 10 | (b << 2 | b >> 6);
}

struct Estado {
    D3DRENDERSTATETYPE qual;
    DWORD valor;
};
constexpr Estado kEstadosDoEfeito[] = {
    {D3DRS_ZENABLE, D3DZB_FALSE},     {D3DRS_ZWRITEENABLE, FALSE},    {D3DRS_ALPHATESTENABLE, FALSE},
    {D3DRS_ALPHABLENDENABLE, FALSE},  {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_FILLMODE, D3DFILL_SOLID},
    {D3DRS_STENCILENABLE, FALSE},     {D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_CLIPPLANEENABLE, 0},
    {D3DRS_SRGBWRITEENABLE, FALSE},   {D3DRS_FOGENABLE, FALSE},       {D3DRS_COLORWRITEENABLE, 0x7},  // sem o alfa
};

struct Amostra {
    D3DSAMPLERSTATETYPE qual;
    DWORD valor;
};
constexpr Amostra kAmostragemDoEfeito[] = {
    {D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP}, {D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP}, {D3DSAMP_MAGFILTER, D3DTEXF_POINT},
    {D3DSAMP_MINFILTER, D3DTEXF_POINT},    {D3DSAMP_MIPFILTER, D3DTEXF_NONE},     {D3DSAMP_SRGBTEXTURE, 0},
};

template <class T>
void soltar(T*& objeto) {
    if (objeto) objeto->Release();
    objeto = nullptr;
}

}  // namespace

namespace {

HRESULT escrever(IDirect3DSurface9* folha, const Imagem& img, bool dez_bits) {
    D3DLOCKED_RECT trava = {};
    const HRESULT hr = folha->LockRect(&trava, nullptr, 0);
    if (SUCCEEDED(hr)) {
        const size_t largura = static_cast<size_t>(img.largura);
        for (int y = 0; y < img.altura; ++y) {
            BYTE* para = static_cast<BYTE*>(trava.pBits) + static_cast<ptrdiff_t>(y) * trava.Pitch;
            const uint32_t* de = img.pontos.data() + static_cast<size_t>(y) * largura;
            if (!dez_bits) {
                std::memcpy(para, de, largura * 4);
                continue;
            }
            for (size_t x = 0; x < largura; ++x) {
                const uint32_t ponto = em_10_bits(de[x]);
                std::memcpy(para + x * 4, &ponto, 4);
            }
        }
        folha->UnlockRect();
    }
    return hr;
}

}  // namespace

HRESULT CopiaParaTela::copiar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, const Imagem& img) {
    if (img.pontos.empty()) return D3D_OK;
    const bool dez_bits = desc.Format == D3DFMT_A2R10G10B10;
    if (!dez_bits && desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8) return D3DERR_NOTAVAILABLE;
    if (d != dono_ || desc.Format != formato_ || img.largura != escrita_.largura || img.altura != escrita_.altura) {
        soltar();
        dono_ = d;
        formato_ = desc.Format;
    }
    if (atual_ < 0 || img.pontos != escrita_.pontos) {
        const int proxima = atual_ < 0 ? 0 : 1 - atual_;
        IDirect3DSurface9*& folha = folhas_[proxima];
        if (!folha) {
            const HRESULT hr = d->CreateOffscreenPlainSurface(static_cast<UINT>(img.largura), static_cast<UINT>(img.altura),
                                                              desc.Format, D3DPOOL_SYSTEMMEM, &folha, nullptr);
            if (FAILED(hr)) {
                folha = nullptr;
                return hr;
            }
        }
        const HRESULT hr = escrever(folha, img, dez_bits);
        if (FAILED(hr)) return hr;
        atual_ = proxima;
        escrita_ = img;
    }
    const POINT onde = {img.x, img.y};
    return d->UpdateSurface(folhas_[atual_], nullptr, tela, &onde);
}

void CopiaParaTela::soltar() {
    for (IDirect3DSurface9*& f : folhas_) {
        if (f) f->Release();
        f = nullptr;
    }
    atual_ = -1;
    dono_ = nullptr;
    formato_ = D3DFMT_UNKNOWN;
    escrita_ = Imagem();
}

EmprestarPlaca::EmprestarPlaca(IDirect3DDevice9* device, IDirect3DSurface9* tela, bool suave) : d_(device) {
    static_assert(std::size(kEstadosDoEfeito) == kEstados && std::size(kAmostragemDoEfeito) == kAmostragem, "tamanhos iguais");
    for (DWORD i = 0; i < kAlvos; ++i) {
        if (FAILED(d_->GetRenderTarget(i, &alvos_[i]))) alvos_[i] = nullptr;
    }
    if (FAILED(d_->GetDepthStencilSurface(&profundidade_))) profundidade_ = nullptr;
    d_->GetViewport(&vista_);
    d_->GetScissorRect(&recorte_);
    if (FAILED(d_->GetVertexShader(&vs_))) vs_ = nullptr;
    if (FAILED(d_->GetPixelShader(&ps_))) ps_ = nullptr;
    if (FAILED(d_->GetVertexDeclaration(&formato_))) formato_ = nullptr;
    if (FAILED(d_->GetFVF(&fvf_))) fvf_ = 0;
    if (FAILED(d_->GetTexture(0, &textura_))) textura_ = nullptr;
    if (FAILED(d_->GetStreamSource(0, &vertices_, &inicio_, &passo_))) vertices_ = nullptr;
    d_->GetStreamSourceFreq(0, &frequencia_);
    // Há um tipo de device que não deixa ler os ajustes. Sem saber o que havia, não mexemos.
    bool leu = alvos_[0] != nullptr;
    for (int i = 0; i < kEstados; ++i) leu = SUCCEEDED(d_->GetRenderState(kEstadosDoEfeito[i].qual, &estados_[i])) && leu;
    for (int i = 0; i < kAmostragem; ++i) {
        leu = SUCCEEDED(d_->GetSamplerState(0, kAmostragemDoEfeito[i].qual, &amostragem_[i])) && leu;
    }

    pronta_ = leu && SUCCEEDED(d_->SetRenderTarget(0, tela));
    if (!pronta_) return;
    for (DWORD i = 1; i < kAlvos; ++i) {
        if (alvos_[i]) d_->SetRenderTarget(i, nullptr);
    }
    d_->SetDepthStencilSurface(nullptr);
    d_->SetStreamSourceFreq(0, 1);
    for (int i = 0; i < kEstados; ++i) {
        const Estado& e = kEstadosDoEfeito[i];
        if (estados_[i] != e.valor) d_->SetRenderState(e.qual, e.valor);
    }
    for (int i = 0; i < kAmostragem; ++i) {
        const Amostra& a = kAmostragemDoEfeito[i];
        const bool filtro = a.qual == D3DSAMP_MAGFILTER || a.qual == D3DSAMP_MINFILTER;
        const DWORD valor = suave && filtro ? static_cast<DWORD>(D3DTEXF_LINEAR) : a.valor;
        if (amostragem_[i] != valor) d_->SetSamplerState(0, a.qual, valor);
    }
}

EmprestarPlaca::~EmprestarPlaca() {
    if (pronta_) devolver();
    for (IDirect3DSurface9*& alvo : alvos_) soltar(alvo);
    soltar(profundidade_);
    soltar(vs_);
    soltar(ps_);
    soltar(formato_);
    soltar(textura_);
    soltar(vertices_);
}

void EmprestarPlaca::devolver() {
    // Alvos primeiro: trocar o alvo mexe na viewport e no recorte, que são devolvidos depois.
    for (DWORD i = 0; i < kAlvos; ++i) {
        if (alvos_[i]) d_->SetRenderTarget(i, alvos_[i]);
    }
    d_->SetDepthStencilSurface(profundidade_);
    d_->SetViewport(&vista_);
    d_->SetScissorRect(&recorte_);
    for (int i = 0; i < kEstados; ++i) {
        if (estados_[i] != kEstadosDoEfeito[i].valor) d_->SetRenderState(kEstadosDoEfeito[i].qual, estados_[i]);
    }
    for (int i = 0; i < kAmostragem; ++i) {
        if (amostragem_[i] != kAmostragemDoEfeito[i].valor) d_->SetSamplerState(0, kAmostragemDoEfeito[i].qual, amostragem_[i]);
    }
    d_->SetVertexShader(vs_);
    d_->SetPixelShader(ps_);
    if (fvf_) {
        d_->SetFVF(fvf_);
    } else {
        d_->SetVertexDeclaration(formato_);
    }
    d_->SetTexture(0, textura_);
    d_->SetStreamSource(0, vertices_, inicio_, passo_);  // o DrawPrimitiveUP solta este
    d_->SetStreamSourceFreq(0, frequencia_);
}

}  // namespace arc
