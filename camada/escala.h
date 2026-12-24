// A escala: o jogo desenha numa resolução menor e a camada amplia para a tela inteira.
//
// Como funciona: o jogo pede, por exemplo, 1600x900 em tela cheia. A camada cria a tela de verdade
// no tamanho do monitor e entrega ao jogo uma textura 1600x900 no lugar dela: é nela que o jogo
// desenha tudo. No Present, uma passada nossa amplia essa textura para a tela de verdade (ver
// efeitos.hlsl), junto com os efeitos.
//
// Só em tela cheia. Em janela, o GTA IV tira o tamanho do quadro do tamanho da janela, e aumentar
// a janela faria o jogo voltar a desenhar no tamanho do monitor.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <string>

namespace arc {

struct ModoDaTela {
    UINT largura = 0, altura = 0, hz = 0;
};

// O que fazer com o que o jogo pediu. Só conta, sem Direct3D.
struct Decisao {
    bool ampliar = false;
    std::string motivo;  // por que não, quando não
};
Decisao decidir_escala(bool ligada, UINT pedido_largura, UINT pedido_altura, bool janela, bool antialiasing, bool travavel,
                       UINT placa, const ModoDaTela& monitor);

class Escala {
public:
    // O modo da área de trabalho, guardado quando o jogo abre o Direct3D, antes de qualquer troca.
    void conhecer_monitor(const ModoDaTela& m) { monitor_ = m; }
    const ModoDaTela& monitor() const { return monitor_; }

    // Antes do CreateDevice ou do Reset verdadeiro. Se for ampliar, troca o tamanho e a frequência
    // no `pp` e guarda o que o jogo pediu. Verdadeiro se trocou.
    bool preparar(D3DPRESENT_PARAMETERS* pp, UINT placa);
    // Depois que o verdadeiro deu certo: cria a tela de mentira e a põe como alvo. Falso se não deu,
    // e aí o chamador refaz com o que o jogo pediu.
    bool vestir(IDirect3DDevice9* d);
    // O Direct3D escreve no `pp`; o jogo tem que ver o tamanho que ele mesmo pediu.
    void devolver_pedido(D3DPRESENT_PARAMETERS* pp) const;
    // Não deu: solta tudo e não tenta mais até o jogo criar outro device.
    void desistir(const char* motivo);
    void novo_device() { desistiu_ = false; }
    // Antes do Reset: devolve a tela de verdade como alvo e solta a de mentira. Antes de um device
    // novo, `devolver_alvo` é falso: o antigo pode já ter sido solto pelo jogo, e não é chamado.
    void soltar(bool devolver_alvo = true);

    bool ativa_em(const void* device) const { return superficie_ && dono_ == device; }
    bool e_a_troca(const void* swap) const { return superficie_ && troca_ == swap; }
    IDirect3DTexture9* textura() const { return textura_; }
    IDirect3DSurface9* superficie() const { return superficie_; }
    UINT largura() const { return pedido_.largura; }  // onde o jogo desenha
    UINT altura() const { return pedido_.altura; }
    std::string descricao() const;  // "1600x900 > 1920x1080"

private:
    ModoDaTela monitor_;
    ModoDaTela pedido_;  // o que o jogo pediu
    bool preparada_ = false;
    bool desistiu_ = false;
    std::string ultimo_motivo_;
    IDirect3DDevice9* dono_ = nullptr;
    const void* troca_ = nullptr;  // a swap chain do device, só para comparar
    IDirect3DTexture9* textura_ = nullptr;
    IDirect3DSurface9* superficie_ = nullptr;
};

Escala& escala();

}  // namespace arc
