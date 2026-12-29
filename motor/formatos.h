// O que muda de nome entre o Direct3D 9 e o Vulkan: formatos, filtros, misturas e comparações.
#pragma once
#include <cstdint>

#define VK_NO_PROTOTYPES
#include "../terceiros/vulkan/vulkan_core.h"

namespace arc {

struct Formato {
    VkFormat f = VK_FORMAT_UNDEFINED;  // indefinido: não conhecemos
    // De onde o shader tira cada cor quando lê a textura. O alvo é sempre escrito sem troca.
    VkComponentMapping leitura = {};
    uint32_t bits_do_alfa = 8;  // quanto o alvo guarda do alfa; 0 é número real
    bool profundidade = false;
};
Formato formato_de(uint32_t d3d);
VkFormat formato_do_elemento(uint32_t tipo);  // D3DDECLTYPE

VkCompareOp comparacao(uint32_t d3d);
VkStencilOp operacao_do_estencil(uint32_t d3d);
VkBlendFactor fator(uint32_t d3d);
VkBlendOp mistura(uint32_t d3d);
VkSamplerAddressMode endereco(uint32_t d3d);
VkPrimitiveTopology figura(uint32_t d3d);
// 0 pontos, 1 linhas, 2 triângulos: o que não pode mudar depois do pipeline pronto.
uint32_t familia_da_figura(uint32_t d3d);

}  // namespace arc
