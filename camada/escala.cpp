#include "escala.h"

#include "arquivos.h"

namespace arc {

Decisao decidir_escala(bool ligada, UINT pedido_largura, UINT pedido_altura, bool janela, bool antialiasing, bool travavel,
                       UINT placa, const ModoDaTela& monitor) {
    if (!ligada) return {false, "desligada"};
    if (janela) return {false, "so funciona em tela cheia; o jogo esta em janela"};
    if (antialiasing) return {false, "o jogo pediu antialiasing na propria tela"};
    if (travavel) return {false, "o jogo pediu uma tela que ele mesmo le"};
    if (placa != 0) return {false, "so na placa principal"};
    if (monitor.largura == 0 || monitor.altura == 0) return {false, "nao deu para saber o tamanho do monitor"};
    if (pedido_largura == 0 || pedido_altura == 0) return {false, "o jogo nao disse o tamanho"};
    if (pedido_largura > monitor.largura || pedido_altura > monitor.altura) return {false, "o jogo pediu mais que o monitor"};
    if (pedido_largura == monitor.largura && pedido_altura == monitor.altura) return {false, "o jogo ja esta no tamanho do monitor"};
    return {true, ""};
}

bool Escala::preparar(D3DPRESENT_PARAMETERS* pp, UINT placa) {
    preparada_ = false;
    if (!pp || desistiu_) return false;
    const bool ligada = ler_opcao(L"escala", L"ligada", 0) != 0;
    const Decisao d = decidir_escala(ligada, pp->BackBufferWidth, pp->BackBufferHeight, pp->Windowed != FALSE,
                                     static_cast<int>(pp->MultiSampleType) != 0, (pp->Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0,
                                     placa, monitor_);
    if (!d.ampliar) {
        // Uma vez por motivo, para não encher o registro a cada Reset.
        if (ligada && d.motivo != ultimo_motivo_) registrar("escala: nao amplia, " + d.motivo);
        ultimo_motivo_ = d.motivo;
        return false;
    }
    ultimo_motivo_.clear();
    pedido_ = {pp->BackBufferWidth, pp->BackBufferHeight, pp->FullScreen_RefreshRateInHz};
    pp->BackBufferWidth = monitor_.largura;
    pp->BackBufferHeight = monitor_.altura;
    pp->FullScreen_RefreshRateInHz = monitor_.hz;  // a frequência tem que ser de um modo que o monitor tem
    preparada_ = true;
    return true;
}

bool Escala::vestir(IDirect3DDevice9* d) {
    if (!preparada_) return false;
    IDirect3DSurface9* verdadeira = nullptr;
    HRESULT hr = d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &verdadeira);
    if (FAILED(hr) || !verdadeira) {
        registrar(formatar("escala: GetBackBuffer falhou: %#lx", static_cast<unsigned long>(hr)));
        return false;
    }
    D3DSURFACE_DESC desc = {};
    hr = verdadeira->GetDesc(&desc);
    verdadeira->Release();
    if (FAILED(hr) || desc.Width != monitor_.largura || desc.Height != monitor_.altura) {
        registrar(formatar("escala: a tela de verdade saiu %ux%u", desc.Width, desc.Height));
        return false;
    }
    // A tela de mentira tem o mesmo formato da verdadeira e pode ser lida como textura.
    hr = d->CreateTexture(pedido_.largura, pedido_.altura, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &textura_,
                          nullptr);
    if (SUCCEEDED(hr)) hr = textura_->GetSurfaceLevel(0, &superficie_);
    if (SUCCEEDED(hr)) hr = d->SetRenderTarget(0, superficie_);  // é onde o jogo espera começar a desenhar
    if (FAILED(hr)) {
        registrar(formatar("escala: a tela de mentira falhou: %#lx", static_cast<unsigned long>(hr)));
        soltar();
        return false;
    }
    IDirect3DSwapChain9* troca = nullptr;
    if (SUCCEEDED(d->GetSwapChain(0, &troca)) && troca) {
        troca_ = troca;
        troca->Release();
    }
    dono_ = d;
    registrar("escala: o jogo desenha em " + descricao() + " (tela cheia)");
    return true;
}

void Escala::devolver_pedido(D3DPRESENT_PARAMETERS* pp) const {
    if (!pp) return;
    pp->BackBufferWidth = pedido_.largura;
    pp->BackBufferHeight = pedido_.altura;
    pp->FullScreen_RefreshRateInHz = pedido_.hz;
}

void Escala::desistir(const char* motivo) {
    soltar();
    desistiu_ = true;
    registrar(std::string("escala: desligada nesta placa, ") + motivo);
}

void Escala::soltar(bool devolver_alvo) {
    if (devolver_alvo && dono_ && superficie_) {
        // O alvo volta a ser a tela de verdade, como o Direct3D deixaria.
        IDirect3DSurface9* verdadeira = nullptr;
        if (SUCCEEDED(dono_->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &verdadeira)) && verdadeira) {
            dono_->SetRenderTarget(0, verdadeira);
            verdadeira->Release();
        }
    }
    if (superficie_) superficie_->Release();
    superficie_ = nullptr;
    if (textura_) {
        const unsigned long sobrou = textura_->Release();
        // Se o jogo ainda segura a tela, o Reset vai ser recusado: fica anotado o porquê.
        if (sobrou > 0) registrar(formatar("escala: o jogo ainda segura a tela de mentira (%lu)", static_cast<unsigned long>(sobrou)));
    }
    textura_ = nullptr;
    dono_ = nullptr;
    troca_ = nullptr;
}

std::string Escala::descricao() const {
    return formatar("%ux%u > %ux%u", pedido_.largura, pedido_.altura, monitor_.largura, monitor_.altura);
}

Escala& escala() {
    static Escala e;
    return e;
}

}  // namespace arc
