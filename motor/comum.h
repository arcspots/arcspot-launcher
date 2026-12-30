// O que é de todos os núcleos no motor próprio: os recursos do quadro, os shaders, os pipelines e os conjuntos
// de texturas. Depois da carga, só muda com a tranca fechada. Só o motor.cpp inclui este arquivo.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

#include "fixa.h"
#include "formatos.h"
#include "motor.h"
#include "placa.h"
#include "tradutor.h"

namespace arc {

using namespace quadro_gravado;

#define POSICAO(nome) static_cast<uint32_t>(posicao_de(#nome))

constexpr uint32_t kLugares = 20;         // 16 texturas dos pontos e 4 dos vértices
constexpr uint32_t kFluxos = 16;
constexpr uint32_t kTextoVazio = kFluxos; // onde ligamos os números que o formato de vértice não traz
constexpr VkDeviceSize kPedaco = 1u << 20, kDeposito = 16u << 20;
constexpr VkImageLayout kGeral = VK_IMAGE_LAYOUT_GENERAL;
constexpr uint32_t kDesenhosPorEnvio = 500;  // a placa já começa enquanto o resto é preparado
constexpr uint32_t kDesenhosPorFatia = 600;  // com vários núcleos, quanto cada um grava de uma vez

// Os ajustes do Direct3D 9 pelo número deles (D3DRS_*).
enum Ajuste : uint32_t {
    rsZ = 7, rsPreencher = 8, rsZEscreve = 14, rsTesteDeAlfa = 15, rsOrigem = 19, rsDestino = 20, rsCorte = 22, rsZCompara = 23, rsAlfaLimite = 24,
    rsAlfaCompara = 25, rsMistura = 27, rsNevoa = 28, rsEstencil = 52, rsEstencilFalha = 53, rsEstencilZ = 54, rsEstencilPassa = 55,
    rsEstencilCompara = 56, rsEstencilValor = 57, rsEstencilLe = 58, rsEstencilEscreve = 59, rsLuz = 137, rsAmbiente = 139, rsPlanos = 152,
    rsMascara0 = 168, rsMisturaOp = 171, rsRecorte = 174, rsInclinado = 175, rsDoisLados = 185, rsVerso = 186, rsMascara1 = 190,
    rsFatorFixo = 193, rsSrgb = 194, rsAfastado = 195, rsAlfaSeparado = 206, rsOrigemAlfa = 207, rsDestinoAlfa = 208, rsMisturaAlfaOp = 209
};

inline double agora_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline float como_real(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
inline std::array<float, 4> cor_de(uint32_t argb) {
    return {static_cast<float>(argb >> 16 & 255) / 255, static_cast<float>(argb >> 8 & 255) / 255, static_cast<float>(argb & 255) / 255,
            static_cast<float>(argb >> 24) / 255};
}
inline uint32_t lugar_da_textura(uint32_t estagio) {  // D3DVERTEXTEXTURESAMPLER0 é 257
    return estagio < 16 ? estagio : estagio >= 257 && estagio <= 260 ? estagio - 257 + 16 : kLugares;
}
inline bool e_alvo(const Recurso& r) { return (r.uso & 1) || r.classe == kAlvo || r.classe == kTela; }

struct Embaralhar {  // FNV-1a, para as chaves abaixo, que são só números de 32 bits
    template <class T>
    size_t operator()(const T& chave) const {
        static_assert(sizeof(T) % 4 == 0, "so numeros de 32 bits");
        uint32_t p[sizeof(T) / 4];
        std::memcpy(p, &chave, sizeof chave);
        uint64_t h = 14695981039346656037ull;
        for (const uint32_t v : p) h = (h ^ v) * 1099511628211ull;
        return static_cast<size_t>(h ^ h >> 32);
    }
};

using Matriz = std::array<float, 16>;
constexpr Matriz kIdentidade = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
inline Matriz vezes(const Matriz& a, const Matriz& b) {
    Matriz m = {};
    for (size_t l = 0; l < 4; ++l) {
        for (size_t c = 0; c < 4; ++c) {
            for (size_t k = 0; k < 4; ++k) m[l * 4 + c] += a[l * 4 + k] * b[k * 4 + c];
        }
    }
    return m;
}

struct Elemento {  // D3DVERTEXELEMENT9
    uint16_t fluxo, inicio;
    uint8_t tipo, metodo, uso, numero;
};
static_assert(sizeof(Elemento) == 8, "o formato do Direct3D");

// Tudo que decide um pipeline. O resto muda sem precisar de outro.
struct Chave {
    uint32_t vertices, pontos, formato, por_instancia;
    uint32_t mistura, mascaras, familia, planos, teste_de_alfa, bits_do_alfa;
    uint32_t cores[4], profundidade;
    bool operator==(const Chave& o) const { return std::memcmp(this, &o, sizeof o) == 0; }
};

using Texturas = std::array<uint32_t, kLugares>;  // {textura, amostrador} em 24 e 8 bits
using JeitoDeLer = std::array<uint32_t, 14>;      // D3DSAMP_*
constexpr JeitoDeLer kLeituraDeFabrica = {0, 1, 1, 1, 0, 1, 1, 0, 0, 0, 1, 0, 0, 0};


struct Comum {
    Placa v;
    Gravacao g;
    std::vector<std::string> problemas;

    struct Lugar {  // um pedaço de um buffer grande
        VkBuffer b = VK_NULL_HANDLE;
        VkDeviceSize em = 0;
    };
    struct Coisa {
        // Texturas e alvos
        VkImage imagem = VK_NULL_HANDLE;
        VkImageView leitura = VK_NULL_HANDLE;
        std::vector<VkImageView> partes;  // por face e nível, para desenhar nelas
        Formato formato;
        bool alvo = false;
        uint32_t cheias = 0;              // quantas partes vieram com conteúdo
        // Buffers
        Lugar buffer;
        VkIndexType indice = VK_INDEX_TYPE_UINT16;
        // Shaders e formatos de vértice
        Shader shader;
        std::vector<Elemento> elementos;
        bool serve = false;
    };
    std::vector<Coisa> coisas;  // na ordem dos recursos
    std::unordered_map<uint32_t, Lugar> versoes;
    std::unordered_map<uint32_t, uint32_t> original;  // de que buffer é cada versão

    // Shaders e formatos nossos, para os desenhos sem shader. Nunca mudam de lugar: um núcleo pode ler um
    // enquanto outro cria o próximo.
    std::array<std::unique_ptr<Coisa>, 1024> fixas;
    std::atomic<uint32_t> quantas_fixas{0};
    std::map<std::vector<uint32_t>, uint32_t> quais_fixas;
    std::map<uint32_t, uint32_t> formatos_da_fvf;
    // Números de shader e de formato: até a quantidade de recursos são os do quadro; daí em diante, os nossos.
    const Coisa* coisa(uint32_t id) const {
        if (id && id <= coisas.size()) return &coisas[id - 1];
        const size_t nosso = id - coisas.size() - 1;
        return id && nosso < quantas_fixas.load(std::memory_order_acquire) ? fixas[nosso].get() : nullptr;
    }
    uint32_t guardar_fixa(std::unique_ptr<Coisa> f) {
        const uint32_t n = quantas_fixas.load(std::memory_order_relaxed);
        if (n == fixas.size()) throw std::runtime_error("jeitos demais de desenhar sem shader");
        fixas[n] = std::move(f);
        quantas_fixas.store(n + 1, std::memory_order_release);
        return static_cast<uint32_t>(coisas.size()) + n + 1;
    }

    // Quem cria algo que todos usam, ou anota um problema, passa por aqui.
    std::recursive_mutex tranca;
    Buffer buffer_novo(VkDeviceSize n, VkBufferUsageFlags uso, Placa::Onde onde) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        return v.buffer(n, uso, onde);
    }

    void problema(const std::string& t) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        if (std::find(problemas.begin(), problemas.end(), t) == problemas.end()) problemas.push_back(t);
    }
    Lugar buffer(uint32_t id) const {
        if (id && id <= coisas.size()) return coisas[id - 1].buffer;
        const auto a = id > kPrimeiraVersao ? versoes.find(id) : versoes.end();
        return a == versoes.end() ? Lugar() : a->second;
    }
    VkImageView parte_de(const Superficie& s) const {
        if (!s.id) return VK_NULL_HANDLE;
        const Coisa& o = coisas[s.id - 1];
        const size_t i = static_cast<size_t>(s.face) * std::max(1u, g.recursos[s.id - 1].niveis) + s.nivel;
        return i < o.partes.size() ? o.partes[i] : VK_NULL_HANDLE;
    }
    VkExtent2D tamanho_de(const Superficie& s) const {
        const Recurso& r = g.recursos[s.id - 1];
        return {no_nivel(r.largura, s.nivel), no_nivel(r.classe == kCubo ? r.largura : r.altura, s.nivel)};
    }
    VkImageAspectFlags aspecto_de(const Coisa& o) const {
        if (!o.formato.profundidade) return VK_IMAGE_ASPECT_COLOR_BIT;
        return o.formato.f == VK_FORMAT_D16_UNORM ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    VkImage nadas[3] = {};         // o que um lugar sem textura lê: preto, com alfa 1
    VkImageView nada[3] = {};
    Buffer zeros;                  // para os fluxos de vértice sem buffer

    // ------------------------------------------------------------ o que os shaders recebem

    VkDescriptorSetLayout molde_dos_ajustes = VK_NULL_HANDLE, molde_das_texturas = VK_NULL_HANDLE;
    VkPipelineLayout molde = VK_NULL_HANDLE;
    std::vector<VkDescriptorPool> panelas;
    uint32_t sobram = 0;

    void criar_moldes() {
        VkDescriptorSetLayoutBinding b[kLugares] = {};
        for (uint32_t i = 0; i < 2; ++i) b[i] = {i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VkShaderStageFlags(i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT), nullptr};
        VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 2, b};
        Placa::exigir(v.CreateDescriptorSetLayout(v.d, &li, nullptr, &molde_dos_ajustes), "vkCreateDescriptorSetLayout");
        for (uint32_t i = 0; i < kLugares; ++i) {
            b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        }
        li.bindingCount = kLugares;
        Placa::exigir(v.CreateDescriptorSetLayout(v.d, &li, nullptr, &molde_das_texturas), "vkCreateDescriptorSetLayout");
        const VkDescriptorSetLayout dois[] = {molde_dos_ajustes, molde_das_texturas};
        const VkPipelineLayoutCreateInfo pi = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 2, dois, 0, nullptr};
        Placa::exigir(v.CreatePipelineLayout(v.d, &pi, nullptr, &molde), "vkCreatePipelineLayout");
    }
    VkDescriptorSet conjunto(VkDescriptorSetLayout qual) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        if (!sobram) {
            const VkDescriptorPoolSize t[] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512 * kLugares}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 512 * 2}};
            const VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 512, 2, t};
            VkDescriptorPool p = VK_NULL_HANDLE;
            Placa::exigir(v.CreateDescriptorPool(v.d, &pi, nullptr, &p), "vkCreateDescriptorPool");
            panelas.push_back(p);
            sobram = 512;
        }
        --sobram;
        VkDescriptorSet s = VK_NULL_HANDLE;
        const VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, panelas.back(), 1, &qual};
        Placa::exigir(v.AllocateDescriptorSets(v.d, &ai, &s), "vkAllocateDescriptorSets");
        return s;
    }

    std::map<JeitoDeLer, uint32_t> quais_amostradores;
    std::vector<VkSampler> amostradores;
    uint32_t amostrador(const JeitoDeLer& j) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        const auto achou = quais_amostradores.find(j);
        if (achou != quais_amostradores.end()) return achou->second;
        const bool aniso = j[5] == 3 || j[6] == 3;
        VkSamplerCreateInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        si.magFilter = j[5] >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        si.minFilter = j[6] >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        si.mipmapMode = j[7] >= 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = endereco(j[1]);
        si.addressModeV = endereco(j[2]);
        si.addressModeW = endereco(j[3]);
        const float limite = v.dados.limits.maxSamplerLodBias;
        si.mipLodBias = std::min(std::max(como_real(j[8]), -limite), limite);
        si.anisotropyEnable = aniso ? VK_TRUE : VK_FALSE;
        si.maxAnisotropy = std::min(std::max(static_cast<float>(j[10]), 1.f), v.dados.limits.maxSamplerAnisotropy);
        si.minLod = j[7] ? static_cast<float>(std::min(j[9], 16u)) : 0;
        si.maxLod = j[7] ? VK_LOD_CLAMP_NONE : 0;  // sem filtro entre níveis, só o maior
        const std::array<float, 4> borda = cor_de(j[4]);
        si.borderColor = borda[0] > 0.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : borda[3] > 0.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        if ((j[1] == 4 || j[2] == 4) && j[4] != 0 && j[4] != 0xFF000000u && j[4] != 0xFFFFFFFFu) problema("uma borda de textura colorida");
        if (j[11]) problema("uma textura em sRGB");
        VkSampler s = VK_NULL_HANDLE;
        Placa::exigir(v.CreateSampler(v.d, &si, nullptr, &s), "vkCreateSampler");
        amostradores.push_back(s);
        const uint32_t i = static_cast<uint32_t>(amostradores.size() - 1);
        if (i > 255) throw std::runtime_error("jeitos demais de ler texturas");
        return quais_amostradores[j] = i;
    }

    std::unordered_map<Texturas, VkDescriptorSet, Embaralhar> quais_texturas;
    VkDescriptorSet texturas(const Texturas& t) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        VkDescriptorSet& s = quais_texturas[t];
        if (s) return s;
        s = conjunto(molde_das_texturas);
        VkDescriptorImageInfo ii[kLugares] = {};
        for (uint32_t i = 0; i < kLugares; ++i) {
            const uint32_t id = t[i] >> 8;
            const Coisa* o = id > 3 ? &coisas[id - 4] : nullptr;  // de 1 a 3, o vazio de cada forma
            ii[i] = {amostradores[t[i] & 255], o ? o->leitura : nada[id ? id - 1 : 0], o && o->alvo ? kGeral : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        }
        VkWriteDescriptorSet w = {};
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = s;
        w.descriptorCount = kLugares;  // continua pelos lugares seguintes
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = ii;
        v.UpdateDescriptorSets(v.d, 1, &w, 0, nullptr);
        return s;
    }

    // ------------------------------------------------------------ pipelines

    std::map<std::array<uint32_t, 4>, VkShaderModule> modulos;
    struct Pronto {
        VkPipeline p = VK_NULL_HANDLE;
        uint32_t fluxos = 0;  // um bit por fluxo de vértice que ele lê
    };
    std::unordered_map<Chave, Pronto, Embaralhar> pipelines;

    VkShaderModule modulo(uint32_t id, const Jeito& j) {
        VkShaderModule& m = modulos[{id, j.le, j.planos, j.teste_de_alfa | j.bits_do_alfa << 8 | j.cores << 16}];
        if (m) return m;
        std::vector<uint32_t> spirv;
        const std::string erro = traduzir(coisa(id)->shader, j, spirv);
        if (!erro.empty()) throw std::runtime_error("um shader usa algo que o motor nao conhece: " + erro);
        const VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, spirv.size() * 4, spirv.data()};
        Placa::exigir(v.CreateShaderModule(v.d, &mi, nullptr, &m), "vkCreateShaderModule");
        return m;
    }

    const Pronto& pipeline(const Chave& k) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        Pronto& pronto = pipelines[k];
        if (pronto.p) return pronto;
        const Shader& sv = coisa(k.vertices)->shader;
        Jeito jv, jp;
        jv.planos = k.planos;
        jp.teste_de_alfa = k.teste_de_alfa;
        jp.bits_do_alfa = k.bits_do_alfa;
        jp.cores = 0;
        for (uint32_t i = 0; i < 4; ++i) jp.cores |= (k.cores[i] ? 1u : 0u) << i;
        VkPipelineShaderStageCreateInfo etapas[2] = {};
        uint32_t quantas = 1, cores = 0;
        if (k.pontos) {
            const Shader& sp = coisa(k.pontos)->shader;
            jv.le = sp.le;
            cores = sp.cores;
            etapas[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, modulo(k.pontos, jp), "main", nullptr};
            quantas = 2;
        }
        etapas[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, modulo(k.vertices, jv), "main", nullptr};

        // Cada número que o shader lê sai de um lugar do formato de vértice; o que não existir vem do vazio.
        std::vector<VkVertexInputAttributeDescription> numeros_lidos;
        uint32_t fluxos = 0;
        for (const Shader::Ligacao& e : sv.entradas) {
            VkVertexInputAttributeDescription a = {e.registrador, kTextoVazio, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
            for (const Elemento& x : coisa(k.formato)->elementos) {
                if (x.uso != e.uso || x.numero != e.numero) continue;
                a = {e.registrador, x.fluxo, formato_do_elemento(x.tipo), x.inicio};
                if (a.format == VK_FORMAT_UNDEFINED) throw std::runtime_error("um tipo de vertice desconhecido: " + std::to_string(x.tipo));
                break;
            }
            fluxos |= 1u << a.binding;
            numeros_lidos.push_back(a);
        }
        std::vector<VkVertexInputBindingDescription> ligados;
        for (uint32_t i = 0; i <= kFluxos; ++i) {
            if (fluxos >> i & 1) ligados.push_back({i, 0, k.por_instancia >> i & 1 ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX});
        }
        VkPipelineVertexInputStateCreateInfo entrada = {};
        entrada.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        entrada.vertexBindingDescriptionCount = static_cast<uint32_t>(ligados.size());
        entrada.pVertexBindingDescriptions = ligados.data();
        entrada.vertexAttributeDescriptionCount = static_cast<uint32_t>(numeros_lidos.size());
        entrada.pVertexAttributeDescriptions = numeros_lidos.data();

        VkPipelineInputAssemblyStateCreateInfo montagem = {};
        montagem.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        montagem.topology = k.familia == 0 ? VK_PRIMITIVE_TOPOLOGY_POINT_LIST : k.familia == 1 ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo janela = {};
        janela.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        janela.viewportCount = janela.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo pintura = {};
        pintura.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        pintura.frontFace = VK_FRONT_FACE_CLOCKWISE;
        pintura.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo amostras = {};
        amostras.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        amostras.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo fundo = {};
        fundo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        VkPipelineColorBlendAttachmentState m[4] = {};
        for (uint32_t i = 0; i < 4; ++i) {
            const bool sem_alfa = k.cores[i] >> 31;
            // Um alvo sem alfa vale sempre 1 na mistura.
            const auto f = [&](uint32_t d) { return fator(sem_alfa && (d == 7 || d == 8) ? 9 - d : d); };
            const uint32_t op = k.mistura >> 9 & 7;
            m[i].blendEnable = k.mistura & 1;
            m[i].srcColorBlendFactor = f(k.mistura >> 1 & 15);
            m[i].dstColorBlendFactor = f(k.mistura >> 5 & 15);
            m[i].colorBlendOp = mistura(op);
            m[i].srcAlphaBlendFactor = f(k.mistura >> 12 & 15);
            m[i].dstAlphaBlendFactor = f(k.mistura >> 16 & 15);
            m[i].alphaBlendOp = mistura(k.mistura >> 20 & 7);
            if (cores >> i & 1) m[i].colorWriteMask = k.mascaras >> (4 * i) & 15;  // D3DCOLORWRITEENABLE tem a mesma ordem
        }
        VkPipelineColorBlendStateCreateInfo mistura_ = {};
        mistura_.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        mistura_.attachmentCount = 4;
        mistura_.pAttachments = m;
        constexpr VkDynamicState muda[] = {
            VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY,
            VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
            VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE,
            VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
        VkPipelineDynamicStateCreateInfo dinamico = {};
        dinamico.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dinamico.dynamicStateCount = sizeof muda / sizeof muda[0];
        dinamico.pDynamicStates = muda;
        VkFormat formatos[4];
        for (uint32_t i = 0; i < 4; ++i) formatos[i] = static_cast<VkFormat>(k.cores[i] & 0x7FFFFFFFu);
        VkPipelineRenderingCreateInfo alvos_ = {};
        alvos_.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
        alvos_.colorAttachmentCount = 4;
        alvos_.pColorAttachmentFormats = formatos;
        alvos_.depthAttachmentFormat = static_cast<VkFormat>(k.profundidade);
        alvos_.stencilAttachmentFormat = k.profundidade == VK_FORMAT_D16_UNORM ? VK_FORMAT_UNDEFINED : alvos_.depthAttachmentFormat;
        VkGraphicsPipelineCreateInfo pi = {};
        pi.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        pi.pNext = &alvos_;
        pi.stageCount = quantas;
        pi.pStages = etapas;
        pi.pVertexInputState = &entrada;
        pi.pInputAssemblyState = &montagem;
        pi.pViewportState = &janela;
        pi.pRasterizationState = &pintura;
        pi.pMultisampleState = &amostras;
        pi.pDepthStencilState = &fundo;
        pi.pColorBlendState = &mistura_;
        pi.pDynamicState = &dinamico;
        pi.layout = molde;
        Placa::exigir(v.CreateGraphicsPipelines(v.d, VK_NULL_HANDLE, 1, &pi, nullptr, &pronto.p), "vkCreateGraphicsPipelines");
        pronto.fluxos = fluxos;
        return pronto;
    }

    // ------------------------------------------------------------ desenhos sem shader

    uint32_t formato_da_fvf(uint32_t fvf) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        uint32_t& id = formatos_da_fvf[fvf];
        if (id) return id;
        auto nova = std::make_unique<Coisa>();
        std::vector<Elemento>& l = nova->elementos;
        uint16_t em = 0;
        const auto por = [&](uint8_t tipo, uint8_t uso, uint8_t numero, uint32_t bytes) {
            l.push_back({0, em, tipo, 0, uso, numero});
            em = static_cast<uint16_t>(em + bytes);
        };
        const uint32_t posicao = fvf & 0x400E;
        if (posicao == 2) por(2, 0, 0, 12);
        else if (posicao == 4) por(3, 9, 0, 16);
        else if (posicao == 0x4002) por(3, 0, 0, 16);
        else problema("um formato de vertice antigo com pesos");
        if (fvf & 0x10) por(2, 3, 0, 12);
        if (fvf & 0x20) em = static_cast<uint16_t>(em + 4);
        if (fvf & 0x40) por(4, 10, 0, 4);
        if (fvf & 0x80) por(4, 10, 1, 4);
        for (uint8_t i = 0; i < (fvf >> 8 & 15); ++i) {
            constexpr uint8_t tipos[] = {1, 2, 3, 0};
            constexpr uint32_t tamanhos[] = {8, 12, 16, 4};
            const uint32_t t = fvf >> (16 + 2 * i) & 3;
            por(tipos[t], 5, i, tamanhos[t]);
        }
        nova->serve = true;
        return id = guardar_fixa(std::move(nova));
    }
    // O par de shaders de um desenho sem shader: devolve o de vértices; o de pontos é o número seguinte.
    uint32_t shaders_fixos(const Fixa& x) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        const std::vector<uint32_t> qual = {x.ja_na_tela, x.com_cor, x.com_brilho, x.texturas, x.com_luz, x.cor, x.cor1, x.cor2, x.alfa, x.alfa1, x.alfa2};
        uint32_t& id = quais_fixas[qual];
        if (id) return id;
        std::vector<uint32_t> v3, p3;
        std::string erro = shaders_da_fixa(x, v3, p3);
        auto a = std::make_unique<Coisa>(), b = std::make_unique<Coisa>();
        if (erro.empty()) erro = examinar(v3.data(), v3.size(), a->shader);
        if (erro.empty()) erro = examinar(p3.data(), p3.size(), b->shader);
        a->serve = b->serve = erro.empty();
        if (!erro.empty()) problema(erro);
        id = guardar_fixa(std::move(a));
        guardar_fixa(std::move(b));
        return id;
    }
};

}  // namespace arc
