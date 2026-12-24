// Os efeitos gráficos: nitidez, brilho, contraste e saturação.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include "ajustes.h"

namespace arc {

// Quanto tempo a própria placa gasta nos efeitos. A resposta dela demora alguns quadros, então
// há quatro medições em rodízio e nunca esperamos por nenhuma.
class RelogioDaPlaca {
public:
    void criar(IDirect3DDevice9* d);
    void soltar();
    void comecar();
    void terminar();
    float ms() const { return ms_; }            // suavizado, para o painel; negativo sem resposta
    float ultima_ms() const { return ultima_; }  // a última resposta, para a medição

private:
    struct Volta {
        IDirect3DQuery9 *valida = nullptr, *frequencia = nullptr, *inicio = nullptr, *fim = nullptr;
        bool esperando = false;
    };
    bool ler(Volta& v);

    Volta voltas_[4];
    int atual_ = 0;
    bool medindo_ = false;
    float ms_ = -1, ultima_ = -1;
};

class Efeitos {
public:
    // Aplica os efeitos em `tela`. Falso se não deu, e aí a imagem fica como o jogo fez.
    //
    // Com `fonte`, a imagem do jogo vem dela, que é menor que a tela (a escala): a mesma passada
    // amplia e aplica os efeitos. Com ajustes zerados, só amplia.
    bool aplicar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, const Ajustes& a,
                 IDirect3DTexture9* fonte = nullptr, UINT fonte_largura = 0, UINT fonte_altura = 0);

    // Solta tudo que está na placa. Obrigatório antes do Reset, que é recusado se sobrar algo.
    void soltar();

    bool falhou() const { return falhou_; }
    float ms_na_placa() const { return relogio_.ms(); }
    float ultima_ms_na_placa() const { return relogio_.ultima_ms(); }

private:
    struct Vertice;

    bool preparar(IDirect3DDevice9* d);
    bool preparar_copia(IDirect3DDevice9* d, const D3DSURFACE_DESC& desc);
    bool desenhar(IDirect3DDevice9* d, IDirect3DSurface9* tela, IDirect3DTexture9* fonte, bool ampliar, const Vertice* triangulo);
    bool falhar(const char* onde, HRESULT hr);

    IDirect3DDevice9* dono_ = nullptr;
    UINT largura_ = 0, altura_ = 0;
    D3DFORMAT formato_da_tela_ = D3DFMT_UNKNOWN;
    IDirect3DTexture9* copia_ = nullptr;  // o quadro do jogo, para ler enquanto escrevemos na tela
    IDirect3DSurface9* face_ = nullptr;
    IDirect3DVertexShader9* vs_ = nullptr;
    IDirect3DPixelShader9* ps_ = nullptr;
    IDirect3DPixelShader9* ps_ampliar_ = nullptr;
    IDirect3DVertexDeclaration9* formato_ = nullptr;
    RelogioDaPlaca relogio_;
    bool falhou_ = false;
};

}  // namespace arc
