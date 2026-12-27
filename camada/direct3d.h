// As funções do Direct3D 9 que passam por nós. Todas as outras vão direto para o verdadeiro.
#pragma once
#include <windows.h>
#include <d3d9.h>

namespace arc {

using Create9_t = IDirect3D9*(WINAPI*)(UINT);
using Create9Ex_t = HRESULT(WINAPI*)(UINT, IDirect3D9Ex**);

// As que estavam no lugar antes de nós. Se outro mod já tinha entrado, são as dele.
extern Create9_t g_create9;
extern Create9Ex_t g_create9ex;

IDirect3D9* WINAPI nosso_Create9(UINT versao);
HRESULT WINAPI nosso_Create9Ex(UINT versao, IDirect3D9Ex** saida);

// Faz os devices do jogo passarem pela tabela do raio-x, ou voltarem à de sempre. Falso se não deu.
bool ligar_raio_x(bool ligado);

// A tabela que pula o reflexo da água (ver reflexo.h). Vale junto com o raio-x. Falso se não deu.
bool ligar_reflexo(bool ligado);
// A que pula os desenhos de sombra fora do mapa (ver sombras.h), por cima das outras. Falso se não deu.
bool ligar_sombras(bool ligado);

// Só por um quadro: a tabela que grava cada pedido (ver captura.h). Ao desligar, volta a que estava.
bool ligar_captura(bool ligada);

}  // namespace arc
