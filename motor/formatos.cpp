#include "formatos.h"

#include "../camada/gravacao.h"

namespace arc {

using quadro_gravado::quatro_letras;

Formato formato_de(uint32_t d3d) {
    constexpr VkComponentSwizzle r = VK_COMPONENT_SWIZZLE_R, g = VK_COMPONENT_SWIZZLE_G, b = VK_COMPONENT_SWIZZLE_B, a = VK_COMPONENT_SWIZZLE_A;
    constexpr VkComponentSwizzle um = VK_COMPONENT_SWIZZLE_ONE, zero = VK_COMPONENT_SWIZZLE_ZERO;
    constexpr VkComponentMapping todas = {r, g, b, a}, sem_alfa = {r, g, b, um}, uma = {r, um, um, um}, duas = {r, g, um, um}, igual = {r, r, r, r};
    switch (d3d) {
        case 21: return {VK_FORMAT_B8G8R8A8_UNORM, todas, 8, false};              // A8R8G8B8
        case 22: return {VK_FORMAT_B8G8R8A8_UNORM, sem_alfa, 8, false};           // X8R8G8B8
        case 23: return {VK_FORMAT_R5G6B5_UNORM_PACK16, sem_alfa, 8, false};      // R5G6B5
        case 25: return {VK_FORMAT_A1R5G5B5_UNORM_PACK16, todas, 8, false};       // A1R5G5B5
        case 28: return {VK_FORMAT_R8_UNORM, {zero, zero, zero, r}, 8, false};    // A8
        case 31: return {VK_FORMAT_A2B10G10R10_UNORM_PACK32, todas, 2, false};    // A2B10G10R10
        case 32: return {VK_FORMAT_R8G8B8A8_UNORM, todas, 8, false};              // A8B8G8R8
        case 33: return {VK_FORMAT_R8G8B8A8_UNORM, sem_alfa, 8, false};           // X8B8G8R8
        case 34: return {VK_FORMAT_R16G16_UNORM, duas, 16, false};                // G16R16
        case 35: return {VK_FORMAT_A2R10G10B10_UNORM_PACK32, todas, 2, false};    // A2R10G10B10
        case 36: return {VK_FORMAT_R16G16B16A16_UNORM, todas, 16, false};         // A16B16G16R16
        case 50: return {VK_FORMAT_R8_UNORM, {r, r, r, um}, 8, false};            // L8
        case 51: return {VK_FORMAT_R8G8_UNORM, {r, r, r, g}, 8, false};           // A8L8
        case 111: return {VK_FORMAT_R16_SFLOAT, uma, 0, false};                   // R16F
        case 112: return {VK_FORMAT_R16G16_SFLOAT, duas, 0, false};               // G16R16F
        case 113: return {VK_FORMAT_R16G16B16A16_SFLOAT, todas, 0, false};        // A16B16G16R16F
        case 114: return {VK_FORMAT_R32_SFLOAT, uma, 0, false};                   // R32F
        case 115: return {VK_FORMAT_R32G32_SFLOAT, duas, 0, false};               // G32R32F
        case 116: return {VK_FORMAT_R32G32B32A32_SFLOAT, todas, 0, false};        // A32B32G32R32F
        case quatro_letras('D', 'X', 'T', '1'): return {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, todas, 8, false};
        case quatro_letras('D', 'X', 'T', '2'): case quatro_letras('D', 'X', 'T', '3'): return {VK_FORMAT_BC2_UNORM_BLOCK, todas, 8, false};
        case quatro_letras('D', 'X', 'T', '4'): case quatro_letras('D', 'X', 'T', '5'): return {VK_FORMAT_BC3_UNORM_BLOCK, todas, 8, false};
        // As profundidades de 24 bits; a INTZ é a que o shader lê como número. Sem ela na placa, o motor usa a de 32.
        case 75: case 77: case quatro_letras('I', 'N', 'T', 'Z'): return {VK_FORMAT_D24_UNORM_S8_UINT, igual, 8, true};
        case 80: return {VK_FORMAT_D16_UNORM, igual, 8, true};                    // D16
        default: return {};
    }
}

VkFormat formato_do_elemento(uint32_t tipo) {
    constexpr VkFormat f[] = {
        VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_B8G8R8A8_UNORM,
        VK_FORMAT_R8G8B8A8_USCALED, VK_FORMAT_R16G16_SSCALED, VK_FORMAT_R16G16B16A16_SSCALED, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R16G16_SNORM,
        VK_FORMAT_R16G16B16A16_SNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16A16_UNORM, VK_FORMAT_A2B10G10R10_USCALED_PACK32,
        VK_FORMAT_A2B10G10R10_SNORM_PACK32, VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT};
    return tipo < sizeof f / sizeof f[0] ? f[tipo] : VK_FORMAT_UNDEFINED;
}

// Os dois contam na mesma ordem; o Direct3D começa do 1.
VkCompareOp comparacao(uint32_t d) { return d >= 1 && d <= 8 ? static_cast<VkCompareOp>(d - 1) : VK_COMPARE_OP_ALWAYS; }
VkBlendOp mistura(uint32_t d) { return d >= 1 && d <= 5 ? static_cast<VkBlendOp>(d - 1) : VK_BLEND_OP_ADD; }

VkStencilOp operacao_do_estencil(uint32_t d) {
    constexpr VkStencilOp o[] = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_INCREMENT_AND_CLAMP,
                                 VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT, VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP};
    return d >= 1 && d <= 8 ? o[d - 1] : VK_STENCIL_OP_KEEP;
}

VkBlendFactor fator(uint32_t d) {
    constexpr VkBlendFactor f[] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
                                   VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA,
                                   VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
                                   VK_BLEND_FACTOR_SRC_ALPHA_SATURATE};
    if (d == 14) return VK_BLEND_FACTOR_CONSTANT_COLOR;
    if (d == 15) return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    return d >= 1 && d <= 11 ? f[d - 1] : VK_BLEND_FACTOR_ONE;
}

VkSamplerAddressMode endereco(uint32_t d) {
    switch (d) {
        case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case 3: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        default: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    }
}

VkPrimitiveTopology figura(uint32_t d) {
    constexpr VkPrimitiveTopology f[] = {VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP,
                                         VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN};
    return d >= 1 && d <= 6 ? f[d - 1] : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}
uint32_t familia_da_figura(uint32_t d) { return d == 1 ? 0 : d == 2 || d == 3 ? 1 : 2; }

}  // namespace arc
