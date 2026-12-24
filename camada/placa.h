// Como a camada mexe na placa sem incomodar o jogo.
//
// Regra da casa: mudar só o que for preciso e devolver só o que mudou. Até a 0.3 guardávamos e devolvíamos
// todos os ajustes de uma vez, com um bloco de estado do Direct3D, e a neblina, o céu e o halo
// das luzes do GTA IV piscavam.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include "desenho.h"

namespace arc {

// Copia uma imagem pronta para dentro do quadro, sem tocar em nenhum ajuste.
//
// A imagem passa por uma folha na memória comum (não na placa), que fica guardada entre um quadro e
// outro e só é reescrita quando a imagem muda. Até a 0.6.0 era uma folha nova por quadro, e no
// Vulkan criar cada uma custava mais de 1 ms. São duas folhas, alternadas: a que acabou de ser
// copiada pode ainda estar sendo lida pela placa, e escrever nela faria o processador esperar.
class CopiaParaTela {
public:
    HRESULT copiar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, const Imagem& img);
    void soltar();

private:
    IDirect3DSurface9* folhas_[2] = {};
    int atual_ = -1;  // a folha com a imagem; -1 se nenhuma
    IDirect3DDevice9* dono_ = nullptr;
    D3DFORMAT formato_ = D3DFMT_UNKNOWN;
    Imagem escrita_;  // o que está na folha atual
};

// Prepara a placa para desenhar um efeito de tela cheia em `tela`. Ao sair de cena, devolve o
// que o jogo tinha.
class EmprestarPlaca {
public:
    // `suave`: a textura é lida misturando os pontos vizinhos, para ampliar; senão, ponto a ponto.
    EmprestarPlaca(IDirect3DDevice9* device, IDirect3DSurface9* tela, bool suave = false);
    ~EmprestarPlaca();
    EmprestarPlaca(const EmprestarPlaca&) = delete;
    EmprestarPlaca& operator=(const EmprestarPlaca&) = delete;

    // Falso se não deu para guardar o que o jogo tinha. Aí nada foi mudado.
    bool pronta() const { return pronta_; }

private:
    void devolver();

    static constexpr DWORD kAlvos = 4;
    static constexpr int kEstados = 12, kAmostragem = 6;

    IDirect3DDevice9* d_;
    bool pronta_ = false;
    IDirect3DSurface9* alvos_[kAlvos] = {};
    IDirect3DSurface9* profundidade_ = nullptr;
    D3DVIEWPORT9 vista_ = {};
    RECT recorte_ = {};
    IDirect3DVertexShader9* vs_ = nullptr;
    IDirect3DPixelShader9* ps_ = nullptr;
    IDirect3DVertexDeclaration9* formato_ = nullptr;
    DWORD fvf_ = 0;
    IDirect3DBaseTexture9* textura_ = nullptr;
    IDirect3DVertexBuffer9* vertices_ = nullptr;
    UINT inicio_ = 0, passo_ = 0, frequencia_ = 1;
    DWORD estados_[kEstados] = {};
    DWORD amostragem_[kAmostragem] = {};
};

}  // namespace arc
