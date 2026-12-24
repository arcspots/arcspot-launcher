#include "efeitos.h"

#include <cstring>
#include <vector>

#include "arquivos.h"
#include "placa.h"

// Gerados pelo fxc a partir do efeitos.hlsl (ver compilar.bat).
#include "efeitos_ampliar_ps.h"
#include "efeitos_ps.h"
#include "efeitos_vs.h"

namespace arc {

struct Efeitos::Vertice {
    float posicao[4];
    float uv[4];
    float ajustes[4];
};

namespace {

template <class T>
void soltar_um(T*& objeto) {
    if (objeto) objeto->Release();
    objeto = nullptr;
}

// O fxc entrega bytes e o Direct3D pede DWORDs alinhados.
template <size_t N>
std::vector<DWORD> em_palavras(const BYTE (&bytes)[N]) {
    std::vector<DWORD> p((N + sizeof(DWORD) - 1) / sizeof(DWORD));
    std::memcpy(p.data(), bytes, N);
    return p;
}

}  // namespace

// ---------------------------------------------------------------- relógio

void RelogioDaPlaca::criar(IDirect3DDevice9* d) {
    for (Volta& v : voltas_) {
        const bool ok = SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &v.valida)) &&
                        SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &v.frequencia)) &&
                        SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &v.inicio)) &&
                        SUCCEEDED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &v.fim));
        if (!ok) return soltar();  // sem relógio os efeitos funcionam igual, só não mostramos o tempo
    }
}

void RelogioDaPlaca::soltar() {
    for (Volta& v : voltas_) {
        soltar_um(v.valida);
        soltar_um(v.frequencia);
        soltar_um(v.inicio);
        soltar_um(v.fim);
        v.esperando = false;
    }
    medindo_ = false;
    ms_ = ultima_ = -1;
}

bool RelogioDaPlaca::ler(Volta& v) {
    BOOL pulou = FALSE;
    UINT64 frequencia = 0, inicio = 0, fim = 0;
    // S_FALSE quer dizer "ainda não". Sem D3DGETDATA_FLUSH, perguntar não força a placa a nada.
    if (v.valida->GetData(&pulou, sizeof pulou, 0) != S_OK || v.frequencia->GetData(&frequencia, sizeof frequencia, 0) != S_OK ||
        v.inicio->GetData(&inicio, sizeof inicio, 0) != S_OK || v.fim->GetData(&fim, sizeof fim, 0) != S_OK) {
        return false;
    }
    if (!pulou && frequencia != 0 && fim >= inicio) {
        const float agora = static_cast<float>(1000.0 * static_cast<double>(fim - inicio) / static_cast<double>(frequencia));
        ultima_ = agora;
        ms_ = ms_ < 0 ? agora : ms_ * 0.95f + agora * 0.05f;
    }
    v.esperando = false;
    return true;
}

void RelogioDaPlaca::comecar() {
    Volta& v = voltas_[atual_];
    medindo_ = v.valida && (!v.esperando || ler(v));
    if (!medindo_) return;
    v.valida->Issue(D3DISSUE_BEGIN);
    v.inicio->Issue(D3DISSUE_END);
}

void RelogioDaPlaca::terminar() {
    if (!medindo_) return;
    Volta& v = voltas_[atual_];
    v.fim->Issue(D3DISSUE_END);
    v.frequencia->Issue(D3DISSUE_END);
    v.valida->Issue(D3DISSUE_END);
    v.esperando = true;
    medindo_ = false;
    atual_ = (atual_ + 1) % 4;
}

// ---------------------------------------------------------------- efeitos

bool Efeitos::falhar(const char* onde, HRESULT hr) {
    registrar(formatar("ERRO nos efeitos: %s, %#lx", onde, static_cast<unsigned long>(hr)));
    soltar();
    falhou_ = true;  // não tenta de novo a cada quadro; só depois do próximo Reset
    return false;
}

void Efeitos::soltar() {
    relogio_.soltar();
    soltar_um(face_);
    soltar_um(copia_);
    soltar_um(vs_);
    soltar_um(ps_);
    soltar_um(ps_ampliar_);
    soltar_um(formato_);
    dono_ = nullptr;
    falhou_ = false;
}

// Os shaders e o relógio: um jogo de cada por device.
bool Efeitos::preparar(IDirect3DDevice9* d) {
    if (dono_ == d) return true;
    soltar();
    static const D3DVERTEXELEMENT9 kFormato[] = {
        {0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0},
        {0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {0, 32, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1},
        D3DDECL_END()};
    HRESULT hr = D3D_OK;
    if (FAILED(hr = d->CreateVertexShader(em_palavras(kEfeitosVS).data(), &vs_))) return falhar("CreateVertexShader", hr);
    if (FAILED(hr = d->CreatePixelShader(em_palavras(kEfeitosPS).data(), &ps_))) return falhar("CreatePixelShader", hr);
    if (FAILED(hr = d->CreatePixelShader(em_palavras(kAmpliarPS).data(), &ps_ampliar_))) return falhar("CreatePixelShader (ampliar)", hr);
    if (FAILED(hr = d->CreateVertexDeclaration(kFormato, &formato_))) return falhar("CreateVertexDeclaration", hr);
    relogio_.criar(d);
    dono_ = d;
    return true;
}

// A cópia do quadro, que os efeitos leem enquanto escrevem na tela. Com a escala não precisa: o
// jogo já desenhou numa textura.
bool Efeitos::preparar_copia(IDirect3DDevice9* d, const D3DSURFACE_DESC& desc) {
    if (copia_ && largura_ == desc.Width && altura_ == desc.Height && formato_da_tela_ == desc.Format) return true;
    soltar_um(face_);
    soltar_um(copia_);
    HRESULT hr = d->CreateTexture(desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &copia_, nullptr);
    if (FAILED(hr)) return falhar("CreateTexture", hr);
    if (FAILED(hr = copia_->GetSurfaceLevel(0, &face_))) return falhar("GetSurfaceLevel", hr);
    largura_ = desc.Width;
    altura_ = desc.Height;
    formato_da_tela_ = desc.Format;
    registrar(formatar("efeitos prontos: %ux%u, formato %d", largura_, altura_, static_cast<int>(desc.Format)));
    return true;
}

bool Efeitos::desenhar(IDirect3DDevice9* d, IDirect3DSurface9* tela, IDirect3DTexture9* fonte, bool ampliar,
                       const Vertice* triangulo) {
    const EmprestarPlaca placa(d, tela, ampliar);  // ao sair daqui, devolve tudo como estava
    if (!placa.pronta()) return false;
    d->SetVertexShader(vs_);
    d->SetPixelShader(ampliar ? ps_ampliar_ : ps_);
    d->SetVertexDeclaration(formato_);
    d->SetTexture(0, fonte);
    const bool abriu = SUCCEEDED(d->BeginScene());  // falha se o jogo deixou uma cena aberta: aí usamos a dele
    const HRESULT hr = d->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 1, triangulo, sizeof(Vertice));
    if (abriu) d->EndScene();
    return SUCCEEDED(hr);
}

bool Efeitos::aplicar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, const Ajustes& a,
                      IDirect3DTexture9* fonte, UINT fonte_largura, UINT fonte_altura) {
    if (falhou_ || desc.Width == 0 || desc.Height == 0 || !preparar(d)) return false;
    const bool ampliar = fonte != nullptr && fonte_largura > 0 && fonte_altura > 0;
    if (!ampliar) {
        if (!preparar_copia(d, desc)) return false;
    } else if (copia_) {
        soltar_um(face_);  // a escala começou: a cópia não serve mais
        soltar_um(copia_);
    }
    relogio_.comecar();
    if (!ampliar) {
        const HRESULT hr = d->StretchRect(tela, nullptr, face_, nullptr, D3DTEXF_NONE);
        if (FAILED(hr)) return falhar("StretchRect", hr);
    }

    // px e py: um ponto da tela, para o meio ponto da posição. du e dv: um ponto de onde se lê.
    const float px = 1.0f / static_cast<float>(desc.Width), py = 1.0f / static_cast<float>(desc.Height);
    const float du = ampliar ? 1.0f / static_cast<float>(fonte_largura) : px;
    const float dv = ampliar ? 1.0f / static_cast<float>(fonte_altura) : py;
    const float nitidez = static_cast<float>(a.nitidez) / 100, brilho = static_cast<float>(a.brilho) / 100;
    const float contraste = static_cast<float>(a.contraste) / 100, saturacao = static_cast<float>(a.saturacao) / 100;
    // Um triângulo que cobre a tela inteira. No Direct3D 9 o centro do pixel fica em coordenada
    // inteira, então a posição anda meio pixel para cada ponto da cópia cair em si mesmo.
    // Com a escala, o centro do ponto x da tela lê (x + 0,5) / largura da tela: o mesmo lugar da
    // imagem, que a curva acha no quadro menor.
    const Vertice triangulo[3] = {
        {{-1 - px, 1 + py, 0, 1}, {0, 0, du, dv}, {nitidez, brilho, contraste, saturacao}},
        {{3 - px, 1 + py, 0, 1}, {2, 0, du, dv}, {nitidez, brilho, contraste, saturacao}},
        {{-1 - px, -3 + py, 0, 1}, {0, 2, du, dv}, {nitidez, brilho, contraste, saturacao}},
    };
    if (!desenhar(d, tela, ampliar ? fonte : copia_, ampliar, triangulo)) return falhar("desenhar", D3DERR_NOTAVAILABLE);
    relogio_.terminar();
    return true;
}

}  // namespace arc
