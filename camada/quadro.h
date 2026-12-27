// O que a camada faz a cada quadro pronto: teclas, efeitos, medição, painel e menu.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <string>

namespace arc {

double agora_ms();

// Antes e depois de entregar o quadro. `tela` pode ser nula.
void antes_de_apresentar(IDirect3DDevice9* d, IDirect3DSurface9* tela);
void depois_de_apresentar(HRESULT hr, double entrou, double saiu);

// O Direct3D recusa o Reset se sobrar algo nosso na placa.
void antes_do_reset();

// Quem desenha de verdade (DirectX 9, Vulkan, DirectX 12...) e o arquivo da DLL.
void anotar_api(const std::string& api, const std::string& dll);

}  // namespace arc
