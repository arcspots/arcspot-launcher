// O motor próprio dentro do jogo: a arcspot_motor.dll no lugar do Direct3D 9. Vem desligado. Se algo falhar, o
// jogo segue pelo caminho de sempre, e a opção se desliga sozinha.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include "capa.h"

namespace arc {

class MotorProprio {
public:
    // Abre o motor, se [motor] ligado=1 no arcspot.ini. `de_sempre` é o Direct3D que o jogo usaria. Devolve o do
    // motor, ou nulo para o jogo continuar com o de sempre.
    IDirect3D9* abrir(IDirect3D9* de_sempre);
    bool e_o(const void* d3d) const { return d3d && d3d == nosso_; }
    IDirect3D9* de_sempre() const { return de_sempre_; }
    // Depois do CreateDevice pelo motor. Se falhou, cria o device pelo caminho de sempre, e devolve a resposta dele.
    HRESULT criou(HRESULT hr, UINT placa, D3DDEVTYPE tipo, HWND janela, DWORD flags, D3DPRESENT_PARAMETERS* pp, const D3DPRESENT_PARAMETERS& pedido, IDirect3DDevice9** saida);
    // A cada quadro entregue. Se o motor parou, avisa e fecha o jogo: não há mais imagem.
    void entregou(const void* device, HRESULT hr);
    const std::vector<Nossa>& perguntas_sobre_a_placa() const;  // respondidas pelo Direct3D de sempre

private:
    void desligar(const char* motivo);

    IDirect3D9 *nosso_ = nullptr, *de_sempre_ = nullptr;  // os dois ficam presos até o jogo fechar
    const void* device_ = nullptr;
    unsigned quadros_ = 0;
};
MotorProprio& motor_proprio();

}  // namespace arc
