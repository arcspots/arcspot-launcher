// O que é de todos os núcleos no motor próprio: os recursos do quadro, os shaders, os pipelines e os conjuntos
// de texturas. Depois da carga, só muda com a tranca fechada. Só o motor.cpp inclui este arquivo.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

#include "fixa.h"
#include "formatos.h"
#include "livro.h"
#include "motor.h"
#include "placa.h"
#include "tradutor.h"

namespace arc {

using namespace quadro_gravado;

#define POSICAO(nome) static_cast<uint32_t>(ARC_POSICAO(nome))

constexpr uint32_t kLugares = 20;         // 16 texturas dos pontos e 4 dos vértices
constexpr uint32_t kFluxos = 16;
constexpr uint32_t kTextoVazio = kFluxos; // onde ligamos os números que o formato de vértice não traz
constexpr VkDeviceSize kPedaco = 1u << 20, kDeposito = 16u << 20;
constexpr uint32_t kPrimeiraFixa = 1u << 30;  // os números dos shaders e formatos nossos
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

// Os pedidos que só existem no motor ao vivo, junto com os do Direct3D 9 na mesma fila.
enum PedidoNosso : uint32_t { kSubirBuffer = 3000, kSubirImagem, kLerImagem, kFazerNiveis, kContar, kMarcarHora };
struct CopiaDeBuffer {
    VkBuffer de, para;
    VkBufferCopy k;
    uint32_t para_ler;  // o processador vai ler o resultado
};
struct CopiaDeImagem {  // de um buffer para a imagem, ou da imagem para um buffer
    uint32_t id;
    VkBuffer b;
    VkBufferImageCopy k;
};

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


// Uma lista que cresce sem mudar ninguém de lugar: uma thread cria enquanto as outras leem o que já existia.
template <class T>
class Estavel {
public:
    Estavel() = default;
    Estavel(const Estavel&) = delete;
    Estavel& operator=(const Estavel&) = delete;
    ~Estavel() {
        for (auto& b : blocos_) delete[] b.load(std::memory_order_relaxed);
    }
    size_t size() const { return quantos_.load(std::memory_order_acquire); }
    bool empty() const { return size() == 0; }
    T& operator[](size_t i) { return blocos_[i / kPorBloco].load(std::memory_order_acquire)[i % kPorBloco]; }
    const T& operator[](size_t i) const { return blocos_[i / kPorBloco].load(std::memory_order_acquire)[i % kPorBloco]; }
    T& mais_um() {  // só uma thread de cada vez
        const size_t i = quantos_.load(std::memory_order_relaxed);
        if (i == kPorBloco * kBlocos) throw std::bad_alloc();
        if (i % kPorBloco == 0) blocos_[i / kPorBloco].store(new T[kPorBloco], std::memory_order_release);
        quantos_.store(i + 1, std::memory_order_release);
        return (*this)[i];
    }

private:
    static constexpr size_t kPorBloco = 512, kBlocos = 2048;
    std::array<std::atomic<T*>, kBlocos> blocos_ = {};
    std::atomic<size_t> quantos_{0};
};

struct Comum {
    Placa v;
    std::vector<std::string> problemas, recados;  // o segundo é só para contar o que houve

    struct Lugar {  // um pedaço de um buffer grande
        VkBuffer b = VK_NULL_HANDLE;
        VkDeviceSize em = 0;
        VkIndexType indice = VK_INDEX_TYPE_UINT16;  // só vale nos de índices
    };
    struct Coisa {
        Recurso r = {};
        // Texturas e alvos
        VkImage imagem = VK_NULL_HANDLE;
        VkImageView leitura = VK_NULL_HANDLE;
        std::vector<VkImageView> partes;  // por face e nível, para desenhar nelas
        Formato formato;
        bool alvo = false;
        bool geral = false;               // fica sempre no layout geral: os alvos e as superfícies soltas
        uint32_t cheias = 0;              // quantas partes vieram com conteúdo
        // Buffers
        Lugar buffer;
        // Shaders e formatos de vértice
        Shader shader;
        std::vector<Elemento> elementos;
        uint64_t marca = 0;               // do conteúdo deles: a mesma toda vez que o jogo abre
        bool serve = false;
        uint64_t na_carga = 0;            // ao vivo: em que fatia foi aberta para receber cópias
    };
    Estavel<Coisa> coisas;   // na ordem dos recursos
    Estavel<Lugar> versoes;  // a partir do número kPrimeiraVersao + 1
    VkDeviceSize pedaco_novo = kPedaco;  // de quanto em quanto cada gravador pede memória

    // Shaders e formatos nossos, para os desenhos sem shader. Nunca mudam de lugar: um núcleo pode ler um
    // enquanto outro cria o próximo.
    std::array<std::unique_ptr<Coisa>, 1024> fixas;
    std::atomic<uint32_t> quantas_fixas{0};
    std::map<std::vector<uint32_t>, uint32_t> quais_fixas;
    std::map<uint32_t, uint32_t> formatos_da_fvf;
    // Números de shader e de formato: abaixo de kPrimeiraFixa são os do jogo; daí em diante, os nossos.
    const Coisa* coisa(uint32_t id) const {
        if (id && id <= coisas.size()) return &coisas[id - 1];
        const size_t nosso = id - kPrimeiraFixa;
        return id >= kPrimeiraFixa && nosso < quantas_fixas.load(std::memory_order_acquire) ? fixas[nosso].get() : nullptr;
    }
    uint32_t guardar_fixa(std::unique_ptr<Coisa> f) {
        const uint32_t n = quantas_fixas.load(std::memory_order_relaxed);
        if (n == fixas.size()) throw std::runtime_error("jeitos demais de desenhar sem shader");
        fixas[n] = std::move(f);
        quantas_fixas.store(n + 1, std::memory_order_release);
        return kPrimeiraFixa + n;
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
        const size_t versao = id - kPrimeiraVersao - 1;
        return id > kPrimeiraVersao && versao < versoes.size() ? versoes[versao] : Lugar();
    }
    VkImageView parte_de(const Superficie& s) const {
        if (!s.id) return VK_NULL_HANDLE;
        const Coisa& o = coisas[s.id - 1];
        const size_t i = static_cast<size_t>(s.face) * std::max(1u, o.r.niveis) + s.nivel;
        return i < o.partes.size() ? o.partes[i] : VK_NULL_HANDLE;
    }
    VkExtent2D tamanho_de(const Superficie& s) const {
        const Recurso& r = coisas[s.id - 1].r;
        return {no_nivel(r.largura, s.nivel), no_nivel(r.classe == kCubo ? r.largura : r.altura, s.nivel)};
    }
    VkImageAspectFlags aspecto_de(const Coisa& o) const {
        if (!o.formato.profundidade) return VK_IMAGE_ASPECT_COLOR_BIT;
        return o.formato.f == VK_FORMAT_D16_UNORM ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }
    VkFormat formato24 = VK_FORMAT_D24_UNORM_S8_UINT;  // o da placa para as profundidades de 24 bits

    // ------------------------------------------------------------ criar recursos

    static VkImageCreateInfo molde_da_imagem(const Recurso& r, VkFormat f, VkImageUsageFlags uso) {
        VkImageCreateInfo i = {};
        i.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        i.flags = r.classe == kCubo ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        i.imageType = r.classe == kVolume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
        i.format = f;
        i.extent = {r.largura, r.classe == kCubo ? r.largura : r.altura, r.classe == kVolume ? std::max(1u, r.fatias) : 1u};
        i.mipLevels = std::max(1u, r.niveis);
        i.arrayLayers = r.classe == kCubo ? 6 : 1;
        i.samples = VK_SAMPLE_COUNT_1_BIT;
        i.tiling = VK_IMAGE_TILING_OPTIMAL;
        i.usage = uso;
        i.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        i.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        return i;
    }
    // A imagem inteira para ler, ou uma parte dela (`parte` >= 0) para desenhar.
    VkImageView vista(VkImage i, const Recurso& r, VkFormat f, VkImageAspectFlags aspecto, VkComponentMapping troca, int parte = -1) {
        const uint32_t niveis = std::max(1u, r.niveis), p = static_cast<uint32_t>(std::max(parte, 0));
        VkImageViewCreateInfo vi = {};
        vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        vi.image = i;
        vi.viewType = parte >= 0 ? VK_IMAGE_VIEW_TYPE_2D : r.classe == kCubo ? VK_IMAGE_VIEW_TYPE_CUBE : r.classe == kVolume ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
        vi.format = f;
        vi.components = troca;
        vi.subresourceRange = parte >= 0 ? VkImageSubresourceRange{aspecto, p % niveis, 1, p / niveis, 1}
                                         : VkImageSubresourceRange{aspecto, 0, niveis, 0, r.classe == kCubo ? 6u : 1u};
        VkImageView w = VK_NULL_HANDLE;
        Placa::exigir(v.CreateImageView(v.d, &vi, nullptr, &w), "vkCreateImageView");
        return w;
    }
    // A imagem de `o.r` e as vistas dela. Falso se o motor não conhece o formato; o conteúdo fica por fazer.
    bool criar_imagem(Coisa& o) {
        const Recurso& r = o.r;
        o.formato = formato_de(r.formato);
        if (o.formato.f == VK_FORMAT_D24_UNORM_S8_UINT) o.formato.f = formato24;
        if (o.formato.f == VK_FORMAT_UNDEFINED) return problema("um formato que o motor nao conhece: " + nome_do_formato(r.formato)), false;
        if (r.amostras > 1) problema("um alvo com antisserrilhado (MSAA), que o motor desenha sem");
        o.alvo = e_alvo(r) || o.formato.profundidade;
        o.geral = o.alvo || r.classe == kFolha;
        VkImageUsageFlags uso = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (o.alvo && o.formato.profundidade) uso |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (o.alvo && !o.formato.profundidade) uso |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (!o.formato.profundidade) uso |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        o.imagem = v.imagem(molde_da_imagem(r, o.formato.f, uso));
        const VkImageAspectFlags aspecto = aspecto_de(o);
        o.leitura = vista(o.imagem, r, o.formato.f, aspecto & ~static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_STENCIL_BIT), o.formato.leitura);
        if (o.alvo) {
            const uint32_t partes = std::max(1u, r.niveis) * (r.classe == kCubo ? 6 : 1);
            for (uint32_t i = 0; i < partes; ++i) o.partes.push_back(vista(o.imagem, r, o.formato.f, aspecto, {}, static_cast<int>(i)));
        }
        return true;
    }
    void criar_shader(Coisa& o, const void* p, size_t n) {
        std::vector<uint32_t> codigo(n / 4);
        if (!codigo.empty()) std::memcpy(codigo.data(), p, codigo.size() * 4);
        const std::string erro = examinar(codigo.data(), codigo.size(), o.shader);
        o.marca = marca_de(codigo.data(), codigo.size());
        o.serve = erro.empty() && o.shader.dos_pontos == (o.r.classe == kShaderP);
        if (!o.serve) problema("um shader usa algo que o motor nao conhece: " + erro);
    }
    static void ler_elementos(Coisa& o, const void* p, size_t n) {
        o.elementos.resize(n / sizeof(Elemento));
        if (n >= sizeof(Elemento)) std::memcpy(o.elementos.data(), p, o.elementos.size() * sizeof(Elemento));
        while (!o.elementos.empty() && o.elementos.back().fluxo >= kFluxos) o.elementos.pop_back();  // o marcador do fim
        o.marca = marca_dos(o.elementos);
        o.serve = true;
    }
    static uint64_t marca_dos(const std::vector<Elemento>& e) {
        const Palavras p = palavras_de(e);
        return marca_de(p.data(), p.size());
    }
    void soltar_vistas(Coisa& o) {
        v.DestroyImageView(v.d, o.leitura, nullptr);
        for (VkImageView w : o.partes) v.DestroyImageView(v.d, w, nullptr);
        o.leitura = VK_NULL_HANDLE;
        o.partes.clear();
    }
    // Com a placa parada. As imagens e os buffers vão embora junto com ela.
    void soltar_tudo() {
        v.DestroyQueryPool(v.d, pontos, nullptr);
        v.DestroyQueryPool(v.d, horas, nullptr);
        for (const auto& f : feitos) v.DestroyPipeline(v.d, f.second.p.p, nullptr);
        modulos.clear();
        for (VkDescriptorPool p : panelas) v.DestroyDescriptorPool(v.d, p, nullptr);
        for (VkSampler s : amostradores) v.DestroySampler(v.d, s, nullptr);
        for (size_t i = 0; i < coisas.size(); ++i) soltar_vistas(coisas[i]);
        for (VkImageView w : nada) v.DestroyImageView(v.d, w, nullptr);
        v.DestroyPipelineLayout(v.d, molde, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_das_texturas, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_dos_ajustes, nullptr);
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
    // Ao vivo, texturas morrem: os conjuntos que as citam precisam sair, e as cópias de cada gravador também.
    bool ao_vivo = false;
    std::unordered_map<uint32_t, std::vector<Texturas>> citada_em;
    std::vector<VkDescriptorSet> conjuntos_livres;
    std::atomic<uint32_t> geracao{0};
    void esquecer_textura(uint32_t id) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        const auto onde = citada_em.find(id);
        if (onde == citada_em.end()) return;
        for (const Texturas& t : onde->second) {
            const auto s = quais_texturas.find(t);
            if (s == quais_texturas.end()) continue;  // já saiu com outra textura
            conjuntos_livres.push_back(s->second);
            quais_texturas.erase(s);
        }
        citada_em.erase(onde);
        geracao.fetch_add(1, std::memory_order_release);
    }
    VkDescriptorSet texturas(const Texturas& t) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        VkDescriptorSet& s = quais_texturas[t];
        if (s) return s;
        if (conjuntos_livres.empty()) {
            s = conjunto(molde_das_texturas);
        } else {
            s = conjuntos_livres.back();
            conjuntos_livres.pop_back();
        }
        for (uint32_t i = 0; ao_vivo && i < kLugares; ++i) {
            const uint32_t id = t[i] >> 8;
            if (id > 3 && std::none_of(t.begin(), t.begin() + i, [&](uint32_t o) { return o >> 8 == id; })) citada_em[id - 3].push_back(t);
        }
        VkDescriptorImageInfo ii[kLugares] = {};
        for (uint32_t i = 0; i < kLugares; ++i) {
            const uint32_t id = t[i] >> 8;
            const Coisa* o = id > 3 ? &coisas[id - 4] : nullptr;  // de 1 a 3, o vazio de cada forma
            ii[i] = {amostradores[t[i] & 255], o ? o->leitura : nada[id ? id - 1 : 0], o && o->geral ? kGeral : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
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

    // ------------------------------------------------------------ perguntas: quantos pontos passaram, que horas são

    static constexpr uint32_t kPerguntas = 4096, kSemPergunta = ~0u;
    VkQueryPool pontos = VK_NULL_HANDLE, horas = VK_NULL_HANDLE;
    std::vector<uint32_t> pontos_livres;
    std::vector<uint16_t> donos_dos_pontos;                         // quantas contagens usam cada pergunta
    std::unordered_map<uint32_t, std::vector<uint32_t>> contagens;  // as perguntas de cada contagem do jogo
    void criar_perguntas() {
        VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_OCCLUSION, kPerguntas, 0};
        Placa::exigir(v.CreateQueryPool(v.d, &qi, nullptr, &pontos), "vkCreateQueryPool");
        v.ResetQueryPool(v.d, pontos, 0, kPerguntas);
        if (v.tem_relogio) {
            qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
            Placa::exigir(v.CreateQueryPool(v.d, &qi, nullptr, &horas), "vkCreateQueryPool");
            v.ResetQueryPool(v.d, horas, 0, kPerguntas);
        }
        donos_dos_pontos.assign(kPerguntas, 0);
        for (uint32_t i = kPerguntas; i--;) pontos_livres.push_back(i);
    }
    uint32_t pergunta_nova(const std::vector<uint32_t>& para_quem) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        uint32_t i = kSemPergunta;
        if (pontos_livres.empty()) {
            problema("contagens de pontos demais ao mesmo tempo");
        } else {
            i = pontos_livres.back();
            pontos_livres.pop_back();
            donos_dos_pontos[i] = static_cast<uint16_t>(para_quem.size());
        }
        for (const uint32_t c : para_quem) contagens[c].push_back(i);
        return i;
    }
    // Quantos pontos uma contagem viu. A placa já terminou; a contagem deixa de existir.
    uint64_t fechar_contagem(uint32_t qual) {
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        const auto onde = contagens.find(qual);
        if (onde == contagens.end()) return 0;
        uint64_t soma = 0;
        for (const uint32_t i : onde->second) {
            uint64_t n = 1;  // sem saber, o seguro é dizer que apareceu
            if (i != kSemPergunta) {
                v.GetQueryPoolResults(v.d, pontos, i, 1, 8, &n, 8, VK_QUERY_RESULT_64_BIT);
                if (--donos_dos_pontos[i] == 0) {
                    v.ResetQueryPool(v.d, pontos, i, 1);
                    pontos_livres.push_back(i);
                }
            }
            soma += n;
        }
        contagens.erase(onde);
        return soma;
    }

    // ------------------------------------------------------------ pipelines

    struct Modulo {
        const Placa& v;
        VkShaderModule m = VK_NULL_HANDLE;
        explicit Modulo(const Placa& p) : v(p) {}
        Modulo(const Modulo&) = delete;
        Modulo& operator=(const Modulo&) = delete;
        ~Modulo() { v.DestroyShaderModule(v.d, m, nullptr); }
    };
    std::map<std::array<uint32_t, 5>, std::shared_ptr<Modulo>> modulos;  // o código já traduzido
    std::mutex tranca_dos_modulos;
    struct Pronto {
        VkPipeline p = VK_NULL_HANDLE;
        uint32_t fluxos = 0;  // um bit por fluxo de vértice que ele lê
    };
    std::unordered_map<Chave, Pronto, Embaralhar> pipelines;  // pelos números de agora

    // A mesma chave, com a marca do conteúdo no lugar dos números: vale também na próxima vez que o jogo abrir.
    struct Firme {
        uint32_t marcas[6];
        Chave k;  // com os três números em zero
        bool operator==(const Firme& o) const { return std::memcmp(this, &o, sizeof o) == 0; }
    };
    enum Fase : uint32_t { kPorFazer, kFazendo, kFeito };
    struct Feito {
        Pronto p;
        Fase fase = kPorFazer;
    };
    std::unordered_map<Firme, Feito, Embaralhar> feitos;
    std::mutex tranca_dos_feitos;  // e do livro
    std::condition_variable mais_um_feito;
    Livro livro;
    std::atomic<uint32_t> novos{0}, us_dos_novos{0};  // preparados na hora, com um desenho esperando

    std::shared_ptr<Modulo> modulo(const Shader& s, uint32_t marca_a, uint32_t marca_b, const Jeito& j) {
        const std::lock_guard<std::mutex> um_por_vez(tranca_dos_modulos);
        std::shared_ptr<Modulo>& m = modulos[{marca_a, marca_b, j.le, j.planos, j.teste_de_alfa | j.bits_do_alfa << 8 | j.cores << 16}];
        if (m) return m;
        std::vector<uint32_t> spirv;
        const std::string erro = traduzir(s, j, spirv);
        if (!erro.empty()) throw std::runtime_error("um shader usa algo que o motor nao conhece: " + erro);
        const VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, spirv.size() * 4, spirv.data()};
        auto novo = std::make_shared<Modulo>(v);
        Placa::exigir(v.CreateShaderModule(v.d, &mi, nullptr, &novo->m), "vkCreateShaderModule");
        return m = std::move(novo);
    }

    const Pronto& pipeline(const Chave& k) {
        {
            const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
            const auto feito = pipelines.find(k);
            if (feito != pipelines.end()) return feito->second;
        }
        const Coisa &cv = *coisa(k.vertices), &cf = *coisa(k.formato), *const cp = k.pontos ? coisa(k.pontos) : nullptr;
        const uint64_t m[3] = {cv.marca, cp ? cp->marca : 0, cf.marca};
        Firme q = {{}, k};
        std::memcpy(q.marcas, m, sizeof m);
        q.k.vertices = q.k.pontos = q.k.formato = 0;
        const Pronto pronto = preparar(q, cv.shader, cp ? &cp->shader : nullptr, cf.elementos, true);
        const std::lock_guard<std::recursive_mutex> um_por_vez(tranca);
        return pipelines.emplace(k, pronto).first->second;
    }

    // Prepara um, ou espera quem já está preparando o mesmo. Os diferentes são preparados ao mesmo tempo. `na_hora` é
    // um desenho que precisa dele agora; senão, é o livro sendo preparado antes.
    Pronto preparar(const Firme& q, const Shader& sv, const Shader* sp, const std::vector<Elemento>& elementos, bool na_hora) {
        std::unique_lock<std::mutex> t(tranca_dos_feitos);
        Feito& f = feitos[q];
        if (f.fase == kFeito || (f.fase == kFazendo && !na_hora)) return f.p;
        const double antes = agora_ms();
        const auto contar = [&] {
            if (!na_hora) return;
            novos.fetch_add(1, std::memory_order_relaxed);
            us_dos_novos.fetch_add(static_cast<uint32_t>((agora_ms() - antes) * 1000), std::memory_order_relaxed);
        };
        mais_um_feito.wait(t, [&] { return f.fase != kFazendo; });
        if (f.fase == kFeito) return contar(), f.p;
        f.fase = kFazendo;
        t.unlock();
        Pronto p;
        try {
            p = montar(q, sv, sp, elementos);
        } catch (...) {
            t.lock();
            f.fase = kPorFazer;
            mais_um_feito.notify_all();
            throw;
        }
        contar();
        t.lock();
        f.p = p;
        f.fase = kFeito;
        mais_um_feito.notify_all();
        if (na_hora) escrever_no_livro(q, sv, sp, elementos);
        return p;
    }
    void escrever_no_livro(const Firme& q, const Shader& sv, const Shader* sp, const std::vector<Elemento>& elementos) {
        livro.conteudo(sv.codigo);
        if (sp) livro.conteudo(sp->codigo);
        livro.conteudo(palavras_de(elementos));
        Palavras r(sizeof q / 4);
        std::memcpy(r.data(), &q, sizeof q);
        livro.receita(r);
    }
    static Palavras palavras_de(const std::vector<Elemento>& e) {
        Palavras p(e.size() * 2);
        if (!e.empty()) std::memcpy(p.data(), e.data(), p.size() * 4);
        return p;
    }

    Pronto montar(const Firme& q, const Shader& sv, const Shader* sp, const std::vector<Elemento>& elementos) {
        const Chave& k = q.k;
        Pronto pronto;
        Jeito jv, jp;
        jv.planos = k.planos;
        jp.teste_de_alfa = k.teste_de_alfa;
        jp.bits_do_alfa = k.bits_do_alfa;
        jp.cores = 0;
        for (uint32_t i = 0; i < 4; ++i) jp.cores |= (k.cores[i] ? 1u : 0u) << i;
        VkPipelineShaderStageCreateInfo etapas[2] = {};
        std::shared_ptr<Modulo> m_dos_pontos;
        uint32_t quantas = 1, cores = 0;
        if (sp) {
            jv.le = sp->le;
            cores = sp->cores;
            m_dos_pontos = modulo(*sp, q.marcas[2], q.marcas[3], jp);
            etapas[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, m_dos_pontos->m, "main", nullptr};
            quantas = 2;
        }
        const std::shared_ptr<Modulo> m_dos_vertices = modulo(sv, q.marcas[0], q.marcas[1], jv);
        etapas[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, m_dos_vertices->m, "main", nullptr};

        // Cada número que o shader lê sai de um lugar do formato de vértice; o que não existir vem do vazio.
        std::vector<VkVertexInputAttributeDescription> numeros_lidos;
        uint32_t fluxos = 0;
        for (const Shader::Ligacao& e : sv.entradas) {
            VkVertexInputAttributeDescription a = {e.registrador, kTextoVazio, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
            for (const Elemento& x : elementos) {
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
            VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_DEPTH_BIAS};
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
        nova->marca = marca_dos(l);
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
        a->marca = marca_de(v3.data(), v3.size());
        b->marca = marca_de(p3.data(), p3.size());
        a->serve = b->serve = erro.empty();
        if (!erro.empty()) problema(erro);
        id = guardar_fixa(std::move(a));
        guardar_fixa(std::move(b));
        return id;
    }
};

}  // namespace arc
