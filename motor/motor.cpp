#include "motor.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <new>
#include <stdexcept>
#include <unordered_map>

#include "fixa.h"
#include "formatos.h"
#include "placa.h"
#include "tradutor.h"

namespace arc {

using namespace quadro_gravado;

namespace {

#define POSICAO(nome) static_cast<uint32_t>(posicao_de(#nome))

constexpr uint32_t kLugares = 20;         // 16 texturas dos pontos e 4 dos vértices
constexpr uint32_t kFluxos = 16;
constexpr uint32_t kTextoVazio = kFluxos; // onde ligamos os números que o formato de vértice não traz
constexpr VkDeviceSize kPedaco = 4u << 20, kDeposito = 16u << 20;
constexpr VkImageLayout kGeral = VK_IMAGE_LAYOUT_GENERAL;
constexpr uint32_t kDesenhosPorEnvio = 500;  // a placa já começa enquanto o resto é preparado

// Os ajustes do Direct3D 9 pelo número deles (D3DRS_*).
enum Ajuste : uint32_t {
    rsZ = 7, rsPreencher = 8, rsZEscreve = 14, rsTesteDeAlfa = 15, rsOrigem = 19, rsDestino = 20, rsCorte = 22, rsZCompara = 23, rsAlfaLimite = 24,
    rsAlfaCompara = 25, rsMistura = 27, rsNevoa = 28, rsEstencil = 52, rsEstencilFalha = 53, rsEstencilZ = 54, rsEstencilPassa = 55,
    rsEstencilCompara = 56, rsEstencilValor = 57, rsEstencilLe = 58, rsEstencilEscreve = 59, rsLuz = 137, rsAmbiente = 139, rsPlanos = 152,
    rsMascara0 = 168, rsMisturaOp = 171, rsRecorte = 174, rsInclinado = 175, rsDoisLados = 185, rsVerso = 186, rsMascara1 = 190,
    rsFatorFixo = 193, rsSrgb = 194, rsAfastado = 195, rsAlfaSeparado = 206, rsOrigemAlfa = 207, rsDestinoAlfa = 208, rsMisturaAlfaOp = 209
};

double agora_ms() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
float como_real(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
std::array<float, 4> cor_de(uint32_t argb) {
    return {static_cast<float>(argb >> 16 & 255) / 255, static_cast<float>(argb >> 8 & 255) / 255, static_cast<float>(argb & 255) / 255,
            static_cast<float>(argb >> 24) / 255};
}
uint32_t lugar_da_textura(uint32_t estagio) {  // D3DVERTEXTEXTURESAMPLER0 é 257
    return estagio < 16 ? estagio : estagio >= 257 && estagio <= 260 ? estagio - 257 + 16 : kLugares;
}
bool e_alvo(const Recurso& r) { return (r.uso & 1) || r.classe == kAlvo || r.classe == kTela; }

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
Matriz vezes(const Matriz& a, const Matriz& b) {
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

}  // namespace

struct Motor::Interno {
    Placa v;
    Gravacao g;
    Numeros numeros;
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
        uint32_t escrito = 0;             // em que etapa foi desenhado pela última vez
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
    std::deque<Coisa> fixas;    // shaders e formatos nossos, para os desenhos sem shader
    std::map<std::vector<uint32_t>, uint32_t> quais_fixas;

    // Como estavam os alvos quando o quadro começou: a cópia vai para a imagem antes de cada repetição.
    struct Antes {
        VkBuffer de;
        VkImage para;
        VkBufferImageCopy pedaco;
    };
    std::vector<Antes> antes;

    // ------------------------------------------------------------ comandos

    VkCommandPool panela = VK_NULL_HANDLE;
    std::vector<VkCommandBuffer> comandos;
    size_t proximo = 0;
    VkCommandBuffer c = VK_NULL_HANDLE;
    VkFence cerca = VK_NULL_HANDLE;
    VkQueryPool relogio = VK_NULL_HANDLE;

    void comecar_comandos() {
        if (proximo == comandos.size()) {
            VkCommandBuffer novo = VK_NULL_HANDLE;
            const VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, panela, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
            Placa::exigir(v.AllocateCommandBuffers(v.d, &ai, &novo), "vkAllocateCommandBuffers");
            comandos.push_back(novo);
        }
        c = comandos[proximo++];
        const VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        Placa::exigir(v.BeginCommandBuffer(c, &bi), "vkBeginCommandBuffer");
    }
    void enviar(bool ultimo) {
        Placa::exigir(v.EndCommandBuffer(c), "vkEndCommandBuffer");
        VkSubmitInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &c;
        Placa::exigir(v.QueueSubmit(v.fila, 1, &si, ultimo ? cerca : VkFence()), "vkQueueSubmit");
    }
    void esperar() {
        Placa::exigir(v.WaitForFences(v.d, 1, &cerca, VK_TRUE, 60000000000ull), "vkWaitForFences");
        Placa::exigir(v.ResetFences(v.d, 1, &cerca), "vkResetFences");
        Placa::exigir(v.ResetCommandPool(v.d, panela, 0), "vkResetCommandPool");
        proximo = 0;
    }
    // Espera tudo que escreveu antes, para tudo que vem depois.
    void barreira() {
        VkMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        m.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                         VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        m.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m.dstStageMask = m.srcStageMask | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT |
                         VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT;
        m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
    }
    void mudar(VkImage i, VkImageAspectFlags aspecto, VkImageLayout de, VkImageLayout para) {
        VkImageMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        m.srcStageMask = m.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        m.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        m.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        m.oldLayout = de;
        m.newLayout = para;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = i;
        m.subresourceRange = {aspecto, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
    }

    void problema(const std::string& t) {
        if (std::find(problemas.begin(), problemas.end(), t) == problemas.end()) problemas.push_back(t);
    }

    // ------------------------------------------------------------ carregar

    Buffer caixa;                  // por onde o conteúdo passa até a placa
    VkDeviceSize na_caixa = 0;
    VkImage nadas[3] = {};         // o que um lugar sem textura lê: preto, com alfa 1
    VkImageView nada[3] = {};
    Buffer zeros;                  // para os fluxos de vértice sem buffer
    VkFormat formato24 = VK_FORMAT_D24_UNORM_S8_UINT;

    void preparar() {
        const VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, v.familia};
        Placa::exigir(v.CreateCommandPool(v.d, &pi, nullptr, &panela), "vkCreateCommandPool");
        const VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        Placa::exigir(v.CreateFence(v.d, &fi, nullptr, &cerca), "vkCreateFence");
        if (v.tem_relogio) {
            const VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 2, 0};
            Placa::exigir(v.CreateQueryPool(v.d, &qi, nullptr, &relogio), "vkCreateQueryPool");
        }
        if (!v.aceita(formato24, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)) formato24 = VK_FORMAT_D32_SFLOAT_S8_UINT;
        criar_moldes();
        amostrador(kLeituraDeFabrica);  // o número 0, para os lugares sem textura
        caixa = v.buffer(16u << 20, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Placa::Onde::kEscrever);
        zeros = v.buffer(256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, Placa::Onde::kEscrever);
        std::memset(zeros.memoria, 0, 256);
        comecar_comandos();
        for (uint32_t i = 0; i < 3; ++i) {
            const Recurso r = {0, kTextura + i, 1, 1, 1, 1, 0, 21, 0, 0, 0};
            nadas[i] = v.imagem(molde_da_imagem(r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
            mudar(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
            limpar_imagem(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, 1);
            nada[i] = vista(nadas[i], r, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_ASPECT_COLOR_BIT, {});
            mudar(nadas[i], VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }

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
    std::vector<VkImageView> vistas;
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
        vistas.push_back(w);
        return w;
    }
    void limpar_imagem(VkImage i, VkImageAspectFlags aspecto, float alfa) {
        const VkImageSubresourceRange tudo = {aspecto, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        if (aspecto & VK_IMAGE_ASPECT_DEPTH_BIT) {
            const VkClearDepthStencilValue zero = {0, 0};
            v.CmdClearDepthStencilImage(c, i, kGeral, &zero, 1, &tudo);
        } else {
            const VkClearColorValue cor = {{0, 0, 0, alfa}};
            v.CmdClearColorImage(c, i, kGeral, &cor, 1, &tudo);
        }
    }
    VkImageAspectFlags aspecto_de(const Coisa& o) const {
        if (!o.formato.profundidade) return VK_IMAGE_ASPECT_COLOR_BIT;
        return o.formato.f == VK_FORMAT_D16_UNORM ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    }

    void criar(const Recurso& r, const uint8_t* extra, size_t n) {
        coisas.emplace_back();
        Coisa& o = coisas.back();
        switch (r.classe) {
            case kVertices: case kIndices:
                if (!r.largura) return;
                o.buffer = deposito(r.largura);
                if (r.formato == 102) o.indice = VK_INDEX_TYPE_UINT32;
                return;
            case kFormatoDeVertice:
                o.elementos.resize(n / sizeof(Elemento));
                if (n >= sizeof(Elemento)) std::memcpy(o.elementos.data(), extra, o.elementos.size() * sizeof(Elemento));
                while (!o.elementos.empty() && o.elementos.back().fluxo >= kFluxos) o.elementos.pop_back();  // o marcador do fim
                o.serve = true;
                return;
            case kShaderV: case kShaderP: {
                std::vector<uint32_t> codigo(n / 4);
                if (!codigo.empty()) std::memcpy(codigo.data(), extra, codigo.size() * 4);
                const std::string erro = examinar(codigo.data(), codigo.size(), o.shader);
                o.serve = erro.empty() && o.shader.dos_pontos == (r.classe == kShaderP);
                if (!o.serve) problema("um shader usa algo que o motor nao conhece: " + erro);
                return;
            }
            default: break;
        }
        o.formato = formato_de(r.formato);
        if (o.formato.f == VK_FORMAT_D24_UNORM_S8_UINT) o.formato.f = formato24;
        if (o.formato.f == VK_FORMAT_UNDEFINED) return problema("um formato que o motor nao conhece: " + nome_do_formato(r.formato));
        if (r.amostras > 1) problema("um alvo com antisserrilhado (MSAA), que o motor desenha sem");
        o.alvo = e_alvo(r) || o.formato.profundidade;
        VkImageUsageFlags uso = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (o.alvo && o.formato.profundidade) uso |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (o.alvo && !o.formato.profundidade) uso |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (r.classe == kFolha) uso |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        o.imagem = v.imagem(molde_da_imagem(r, o.formato.f, uso));
        const VkImageAspectFlags aspecto = aspecto_de(o);
        o.leitura = vista(o.imagem, r, o.formato.f, aspecto & ~static_cast<VkImageAspectFlags>(VK_IMAGE_ASPECT_STENCIL_BIT), o.formato.leitura);
        if (o.alvo) {
            const uint32_t partes = std::max(1u, r.niveis) * (r.classe == kCubo ? 6 : 1);
            for (uint32_t i = 0; i < partes; ++i) o.partes.push_back(vista(o.imagem, r, o.formato.f, aspecto, {}, static_cast<int>(i)));
        }
        mudar(o.imagem, aspecto, VK_IMAGE_LAYOUT_UNDEFINED, kGeral);
    }
    // Os vértices e os índices do jogo moram juntos em buffers grandes: trocar de um para outro vira só uma
    // conta, sem pedido ao driver.
    Buffer deposito_;
    VkDeviceSize no_deposito = 0;
    Lugar deposito(VkDeviceSize n) {
        if (!deposito_.b || no_deposito + n > deposito_.tamanho) {
            const VkBufferUsageFlags uso = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            deposito_ = v.buffer(std::max(kDeposito, n), uso, Placa::Onde::kNaPlaca);
            no_deposito = 0;
        }
        const Lugar l = {deposito_.b, no_deposito};
        no_deposito = (no_deposito + n + 15) / 16 * 16;
        return l;
    }

    uint8_t* reservar(size_t n, VkDeviceSize& em) {
        na_caixa = (na_caixa + 15) & ~static_cast<VkDeviceSize>(15);
        if (na_caixa + n > caixa.tamanho) {
            enviar(true);
            esperar();
            comecar_comandos();
            na_caixa = 0;
        }
        em = na_caixa;
        na_caixa += n;
        return caixa.memoria + em;
    }
    void encher_buffer(const Lugar& l, const uint8_t* p, size_t n) {
        for (size_t feito = 0; feito < n;) {
            const size_t agora = std::min<size_t>(n - feito, 8u << 20);
            VkDeviceSize em = 0;
            std::memcpy(reservar(agora, em), p + feito, agora);
            const VkBufferCopy copia = {em, l.em + feito, agora};
            v.CmdCopyBuffer(c, caixa.b, l.b, 1, &copia);
            feito += agora;
        }
    }
    // `p` nulo enche de zeros.
    void encher_imagem(const Recurso& r, const Coisa& o, uint32_t face, uint32_t nivel, const uint8_t* p) {
        const uint32_t largura = no_nivel(r.largura, nivel), altura = no_nivel(r.classe == kCubo ? r.largura : r.altura, nivel);
        const uint32_t lado = medida(r.formato).lado, todas = linhas(r.formato, altura), por_linha = bytes_por_linha(r.formato, largura);
        if (!por_linha || por_linha > caixa.tamanho / 2) return problema("uma textura larga demais");
        const uint32_t de_cada_vez = std::max(1u, (8u << 20) / por_linha);
        VkBuffer guardado = VK_NULL_HANDLE;
        if (o.alvo) {
            const Buffer b = v.buffer(static_cast<VkDeviceSize>(todas) * por_linha, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, Placa::Onde::kNaPlaca);
            encher_buffer({b.b, 0}, p, static_cast<size_t>(todas) * por_linha);
            guardado = b.b;
        }
        for (uint32_t l = 0; l < todas; l += de_cada_vez) {
            const uint32_t n = guardado ? todas : std::min(de_cada_vez, todas - l);
            const size_t bytes = static_cast<size_t>(n) * por_linha;
            VkBufferImageCopy k = {};
            k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, nivel, r.classe == kCubo ? face : 0, 1};
            k.imageOffset = {0, static_cast<int32_t>(l * lado), r.classe == kVolume ? static_cast<int32_t>(face) : 0};
            k.imageExtent = {largura, std::min(n * lado, altura - l * lado), 1};
            if (guardado) {
                antes.push_back({guardado, o.imagem, k});
                return;
            }
            uint8_t* para = reservar(bytes, k.bufferOffset);
            if (p) std::memcpy(para, p + static_cast<size_t>(l) * por_linha, bytes);
            else std::memset(para, 0, bytes);
            v.CmdCopyBufferToImage(c, caixa.b, o.imagem, kGeral, 1, &k);
        }
    }
    void encher(const Conteudo& k, const uint8_t* p) {
        const Recurso& r = *g.recurso(k.id);
        Coisa& o = coisas[k.id - 1];
        if (o.buffer.b) return encher_buffer(o.buffer, p, r.largura);
        if (!o.imagem || o.formato.profundidade) return;
        ++o.cheias;
        encher_imagem(r, o, k.face, k.nivel, p);
    }

    void terminar_carga() {
        for (size_t i = 0; i < coisas.size(); ++i) {
            const Recurso& r = g.recursos[i];
            Coisa& o = coisas[i];
            if (!o.imagem || o.alvo) continue;
            if (!o.cheias) {  // nada veio no arquivo: zeros, em vez do que sobrou na memória da placa
                const uint32_t faces = r.classe == kCubo ? 6 : 1;
                for (uint32_t n = 0; n < std::max(1u, r.niveis); ++n) {
                    for (uint32_t f = 0; f < (r.classe == kVolume ? no_nivel(r.fatias, n) : faces); ++f) encher_imagem(r, o, f, n, nullptr);
                }
            }
            if (r.classe != kFolha) mudar(o.imagem, VK_IMAGE_ASPECT_COLOR_BIT, kGeral, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        for (Versao& e : g.versoes) {
            Lugar b = e.id == e.original ? coisas[e.id - 1].buffer : Lugar();
            if (!b.b && !e.bytes.empty()) b = versoes[e.id] = deposito(e.bytes.size());
            if (b.b) {
                barreira();
                encher_buffer(b, e.bytes.data(), e.bytes.size());
            }
            std::vector<uint8_t>().swap(e.bytes);
        }
        enviar(true);
        esperar();
    }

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

    // Pedaços de memória que o processador escreve e a placa lê, usados de novo a cada repetição.
    struct Pedaco {
        Buffer b;
        VkDescriptorSet ajustes;
    };
    std::vector<Pedaco> pedacos;
    size_t pedaco = 0, pedaco_dos_ajustes = 0;
    VkDeviceSize no_pedaco = 0;
    VkDeviceSize maior_bloco() const { return (std::max(kNossosDosVertices + kAjustesDosVertices, kNossosDosPontos + kAjustesDosPontos)) * 16; }

    // Garante que cabem `n` bytes no pedaço atual; senão, passa para o próximo.
    void abrir_espaco(VkDeviceSize n) {
        const VkDeviceSize passo = std::max<VkDeviceSize>(v.dados.limits.minUniformBufferOffsetAlignment, 16);
        no_pedaco = (no_pedaco + passo - 1) / passo * passo;
        while (pedaco < pedacos.size() && no_pedaco + n > pedacos[pedaco].b.tamanho) {
            ++pedaco;
            no_pedaco = 0;
        }
        if (pedaco < pedacos.size()) return;
        const VkBufferUsageFlags uso = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        const Pedaco p = {v.buffer(std::max(kPedaco, n), uso, Placa::Onde::kEscreverSempre), conjunto(molde_dos_ajustes)};
        const VkDescriptorBufferInfo bi[] = {{p.b.b, 0, (kNossosDosVertices + kAjustesDosVertices) * 16}, {p.b.b, 0, (kNossosDosPontos + kAjustesDosPontos) * 16}};
        VkWriteDescriptorSet w[2] = {};
        for (uint32_t i = 0; i < 2; ++i) {
            w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w[i].dstSet = p.ajustes;
            w[i].dstBinding = i;
            w[i].descriptorCount = 1;
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            w[i].pBufferInfo = &bi[i];
        }
        v.UpdateDescriptorSets(v.d, 2, w, 0, nullptr);
        pedacos.push_back(p);
    }
    // `cabe`: quanto precisa existir depois do começo, mesmo que não seja escrito.
    uint8_t* mandar(size_t n, size_t cabe, uint32_t& em) {
        abrir_espaco(std::max(n, cabe));
        em = static_cast<uint32_t>(no_pedaco);
        no_pedaco += n;
        numeros.enviados += n;
        return pedacos[pedaco].b.memoria + em;
    }

    std::map<JeitoDeLer, uint32_t> quais_amostradores;
    std::vector<VkSampler> amostradores;
    uint32_t amostrador(const JeitoDeLer& j) {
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

    // Números de shader e de formato: até a quantidade de recursos são os do quadro; daí em diante, os nossos.
    const Coisa* coisa(uint32_t id) const {
        if (id && id <= coisas.size()) return &coisas[id - 1];
        const size_t nosso = id - coisas.size() - 1;
        return id && nosso < fixas.size() ? &fixas[nosso] : nullptr;
    }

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

    // ------------------------------------------------------------ o estado, como o Direct3D 9 guarda

    enum Sujo : uint32_t {
        kPipeline = 1, kSujoTexturas = 2, kAjustesV = 4, kAjustesP = 8, kSujoFluxos = 16, kSujoIndices = 32, kFundo = 64, kJanela = 128, kCorFixa = 256,
        kLado = 512, kSujoShaders = 1024, kTudo = 2047
    };
    struct Estado {
        uint32_t rs[256];
        uint32_t ts[8][33];
        JeitoDeLer ler[kLugares];
        uint32_t textura[kLugares];
        Superficie alvo[4], fundo;
        uint32_t vertices, pontos, formato, fvf, indices;
        Fluxo fluxo[kFluxos];
        VkBuffer solto;  // DrawPrimitiveUP: os vértices vieram junto com o pedido
        VkDeviceSize solto_em;
        float cv[kNossosDosVertices + kAjustesDosVertices][4];
        float cp[kNossosDosPontos + kAjustesDosPontos][4];
        Matriz mundo, vista, projecao;
        float material[17];
        uint32_t janela[6];   // D3DVIEWPORT9
        int32_t recorte[4];
    } estado = {};
    uint32_t sujo = kTudo;

    void estado_de_fabrica() {
        estado = Estado();
        const std::pair<uint32_t, uint32_t> comeco[] = {
            {rsZ, 1}, {rsPreencher, 3}, {rsZEscreve, 1}, {rsOrigem, 2}, {rsDestino, 1}, {rsCorte, 3}, {rsZCompara, 4}, {rsAlfaCompara, 8}, {rsEstencilFalha, 1},
            {rsEstencilZ, 1}, {rsEstencilPassa, 1}, {rsEstencilCompara, 8}, {rsEstencilLe, ~0u}, {rsEstencilEscreve, ~0u}, {rsLuz, 1}, {rsMascara0, 15},
            {rsMisturaOp, 1}, {rsVerso, 1}, {rsVerso + 1, 1}, {rsVerso + 2, 1}, {rsVerso + 3, 8}, {rsMascara1, 15}, {rsMascara1 + 1, 15}, {rsMascara1 + 2, 15},
            {rsFatorFixo, ~0u}, {rsOrigemAlfa, 2}, {rsDestinoAlfa, 1}, {rsMisturaAlfaOp, 1}};
        for (const auto& p : comeco) estado.rs[p.first] = p.second;
        for (uint32_t i = 0; i < 8; ++i) {
            const uint32_t t[] = {0, i ? 1u : 4u, 2, 1, i ? 1u : 2u, 2, 1};
            std::memcpy(estado.ts[i], t, sizeof t);
        }
        for (JeitoDeLer& j : estado.ler) j = kLeituraDeFabrica;
        for (Fluxo& f : estado.fluxo) f.frequencia = 1;
        estado.mundo = estado.vista = estado.projecao = kIdentidade;
        sujo = kTudo;
    }

    static uint32_t o_que_suja(uint32_t rs) {
        switch (rs) {
            case rsZ: case rsZEscreve: case rsZCompara: case rsEstencil: case rsEstencilFalha: case rsEstencilZ: case rsEstencilPassa: case rsEstencilCompara:
            case rsEstencilValor: case rsEstencilLe: case rsEstencilEscreve: case rsDoisLados: case rsVerso: case rsVerso + 1: case rsVerso + 2: case rsVerso + 3:
                return kFundo;
            case rsCorte: return kLado;
            case rsRecorte: return kJanela;
            case rsFatorFixo: return kCorFixa;
            case rsAlfaLimite: return kAjustesP;
            case rsPlanos: return kPipeline | kAjustesV;
            case rsLuz: case rsAmbiente: return kPipeline | kAjustesV;
            case rsTesteDeAlfa: case rsAlfaCompara: case rsMistura: case rsOrigem: case rsDestino: case rsMisturaOp: case rsAlfaSeparado: case rsOrigemAlfa:
            case rsDestinoAlfa: case rsMisturaAlfaOp: case rsMascara0: case rsMascara1: case rsMascara1 + 1: case rsMascara1 + 2:
                return kPipeline;
            default: return 0;
        }
    }

    // ------------------------------------------------------------ etapas: os alvos em uso

    bool aberta = false;          // entre CmdBeginRendering e CmdEndRendering
    uint32_t etapa = 0;           // cresce a cada barreira
    uint32_t desenhos_no_envio = 0;
    VkExtent2D area = {};
    // O que o comando atual já tem ligado. Um comando novo começa sem nada.
    struct Ligado {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorSet texturas = VK_NULL_HANDLE, ajustes = VK_NULL_HANDLE;
        VkBuffer fluxo[kFluxos + 1] = {}, indices = VK_NULL_HANDLE;
        VkDeviceSize em[kFluxos + 1] = {}, passo[kFluxos + 1] = {};
        VkIndexType tipo_dos_indices = VK_INDEX_TYPE_UINT16;
        uint32_t figura = ~0u, fundo[8] = {~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
    } ligado;
    uint32_t fluxos_lidos = 0;  // pelo pipeline ligado
    uint32_t inicio_v = 0, inicio_p = 0, dono_dos_v = 0, dono_dos_p = 0;
    // Quais c o jogo mudou desde a última vez que foram para a placa.
    std::bitset<kAjustesDosVertices> mudou_v;
    std::bitset<kAjustesDosPontos> mudou_p;
    void comando_novo() {
        ligado = {};
        sujo |= kPipeline | kFundo | kJanela | kCorFixa | kLado | kSujoFluxos | kSujoIndices;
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
    void fechar_etapa() {
        if (!aberta) return;
        v.CmdEndRendering(c);
        aberta = false;
        barreira();
        ++etapa;
        if (desenhos_no_envio < kDesenhosPorEnvio) return;
        enviar(false);
        comecar_comandos();
        desenhos_no_envio = 0;
        comando_novo();
    }
    bool abrir_etapa() {
        if (aberta) return true;
        VkRenderingAttachmentInfo cores[4] = {}, fundo = {};
        area = {UINT32_MAX, UINT32_MAX};
        const auto por = [&](const Superficie& s, VkRenderingAttachmentInfo& a) {
            a.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            a.imageView = parte_de(s);
            a.imageLayout = kGeral;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            if (!a.imageView) return;
            const VkExtent2D t = tamanho_de(s);
            area = {std::min(area.width, t.width), std::min(area.height, t.height)};
        };
        for (int i = 0; i < 4; ++i) por(estado.alvo[i], cores[i]);
        por(estado.fundo, fundo);
        if (area.width == UINT32_MAX) return false;
        VkRenderingInfo ri = {};
        ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
        ri.renderArea = {{0, 0}, area};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 4;
        ri.pColorAttachments = cores;
        if (fundo.imageView) {
            ri.pDepthAttachment = &fundo;
            if (coisas[estado.fundo.id - 1].formato.f != VK_FORMAT_D16_UNORM) ri.pStencilAttachment = &fundo;
        }
        v.CmdBeginRendering(c, &ri);
        aberta = true;
        ++numeros.etapas;
        sujo |= kJanela | kPipeline;
        return true;
    }

    // Onde dá para pintar: a janela, dentro do alvo, e dentro do recorte quando ele está ligado.
    VkRect2D onde_pinta() const {
        int64_t x0 = estado.janela[0], y0 = estado.janela[1], x1 = x0 + estado.janela[2], y1 = y0 + estado.janela[3];
        if (estado.rs[rsRecorte]) {
            x0 = std::max<int64_t>(x0, estado.recorte[0]);
            y0 = std::max<int64_t>(y0, estado.recorte[1]);
            x1 = std::min<int64_t>(x1, estado.recorte[2]);
            y1 = std::min<int64_t>(y1, estado.recorte[3]);
        }
        x1 = std::min<int64_t>(x1, area.width);
        y1 = std::min<int64_t>(y1, area.height);
        x0 = std::min(x0, x1 = std::max<int64_t>(x1, 0));
        y0 = std::min(y0, y1 = std::max<int64_t>(y1, 0));
        return {{static_cast<int32_t>(x0), static_cast<int32_t>(y0)}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
    }

    void limpar(const uint32_t* u, const uint8_t* p) {  // quantos, o quê, cor, profundidade, estêncil, retângulos
        if (!abrir_etapa()) return;
        VkClearAttachment a[5] = {};
        uint32_t n = 0;
        if (u[1] & 1) {
            const std::array<float, 4> cor = cor_de(u[2]);
            for (uint32_t i = 0; i < 4; ++i) {
                if (!parte_de(estado.alvo[i])) continue;
                a[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                a[n].colorAttachment = i;
                std::memcpy(a[n++].clearValue.color.float32, cor.data(), 16);
                coisas[estado.alvo[i].id - 1].escrito = etapa;
            }
        }
        if ((u[1] & 6) && parte_de(estado.fundo)) {
            Coisa& o = coisas[estado.fundo.id - 1];
            a[n].aspectMask = (u[1] & 6) & aspecto_de(o);  // D3DCLEAR e VkImageAspect usam os mesmos dois bits
            a[n].clearValue.depthStencil = {std::min(std::max(como_real(u[3]), 0.f), 1.f), u[4] & 255};
            if (a[n].aspectMask) ++n;
            o.escrito = etapa;
        }
        const VkRect2D limite = onde_pinta();
        std::vector<VkClearRect> onde;
        for (uint32_t i = 0; i < std::max(1u, u[0]); ++i) {
            VkRect2D q = limite;
            if (u[0]) {
                const auto r = ler_em<std::array<int32_t, 4>>(p, 20 + i * 16);
                const int32_t x0 = std::max(r[0], q.offset.x), y0 = std::max(r[1], q.offset.y);
                const int32_t x1 = std::min(r[2], q.offset.x + static_cast<int32_t>(q.extent.width)), y1 = std::min(r[3], q.offset.y + static_cast<int32_t>(q.extent.height));
                q = {{x0, y0}, {static_cast<uint32_t>(std::max(0, x1 - x0)), static_cast<uint32_t>(std::max(0, y1 - y0))}};
            }
            if (q.extent.width && q.extent.height) onde.push_back({q, 0, 1});
        }
        if (n && !onde.empty()) v.CmdClearAttachments(c, n, a, static_cast<uint32_t>(onde.size()), onde.data());
    }

    void copiar(const uint8_t* p) {  // StretchRect
        const auto de = ler_em<Superficie>(p), para = ler_em<Superficie>(p, 32);
        if (!de.id || !para.id) return;
        Coisa &a = coisas[de.id - 1], &b = coisas[para.id - 1];
        if (!a.imagem || !b.imagem) return;
        if (a.formato.profundidade || b.formato.profundidade) return problema("uma copia de profundidade");
        fechar_etapa();
        const auto canto = [&](const Superficie& s, size_t em) {
            const VkExtent2D t = tamanho_de(s);
            if (ler_em<uint32_t>(p, em)) return ler_em<std::array<int32_t, 4>>(p, em + 4);
            return std::array<int32_t, 4>{0, 0, static_cast<int32_t>(t.width), static_cast<int32_t>(t.height)};
        };
        const std::array<int32_t, 4> ra = canto(de, 12), rb = canto(para, 44);
        const VkImageSubresourceLayers sa = {VK_IMAGE_ASPECT_COLOR_BIT, de.nivel, de.face, 1}, sb = {VK_IMAGE_ASPECT_COLOR_BIT, para.nivel, para.face, 1};
        if (a.formato.f == b.formato.f && ra[2] - ra[0] == rb[2] - rb[0] && ra[3] - ra[1] == rb[3] - rb[1]) {
            const VkImageCopy k = {sa, {ra[0], ra[1], 0}, sb, {rb[0], rb[1], 0}, {static_cast<uint32_t>(ra[2] - ra[0]), static_cast<uint32_t>(ra[3] - ra[1]), 1}};
            v.CmdCopyImage(c, a.imagem, kGeral, b.imagem, kGeral, 1, &k);
        } else {
            const VkImageBlit k = {sa, {{ra[0], ra[1], 0}, {ra[2], ra[3], 1}}, sb, {{rb[0], rb[1], 0}, {rb[2], rb[3], 1}}};
            v.CmdBlitImage(c, a.imagem, kGeral, b.imagem, kGeral, 1, &k, ler_em<uint32_t>(p, 64) >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST);
        }
        barreira();
        ++etapa;
    }

    void pintar(const uint8_t* p) {  // ColorFill
        const auto s = ler_em<Superficie>(p);
        const Superficie antigos[] = {estado.alvo[0], estado.alvo[1], estado.alvo[2], estado.alvo[3], estado.fundo};
        if (!parte_de(s) || coisas[s.id - 1].formato.profundidade) return problema("uma pintura fora de um alvo");
        fechar_etapa();
        for (Superficie& a : estado.alvo) a = {};
        estado.fundo = {};
        estado.alvo[0] = s;
        const VkExtent2D t = tamanho_de(s);
        uint32_t janela[6], recorta = estado.rs[rsRecorte];
        std::memcpy(janela, estado.janela, sizeof janela);
        estado.janela[0] = estado.janela[1] = estado.rs[rsRecorte] = 0;
        estado.janela[2] = t.width;
        estado.janela[3] = t.height;
        uint32_t pedido[9] = {ler_em<uint32_t>(p, 12) ? 1u : 0u, 1, ler_em<uint32_t>(p, 32), 0, 0};
        std::memcpy(pedido + 5, p + 16, 16);
        limpar(pedido, reinterpret_cast<const uint8_t*>(pedido));
        fechar_etapa();
        std::copy(antigos, antigos + 4, estado.alvo);
        estado.fundo = antigos[4];
        std::memcpy(estado.janela, janela, sizeof janela);
        estado.rs[rsRecorte] = recorta;
    }

    // ------------------------------------------------------------ desenhar

    // O shader e o formato deste desenho: os do jogo, ou os que fazemos para os desenhos sem shader.
    uint32_t vs = 0, ps = 0, formato = 0;
    bool com_fixa = false;

    bool servem = false, so_do_jogo = false;  // `so_do_jogo`: os dois shaders vieram dele, e só eles decidem
    bool escolher_shaders() {
        if (!(sujo & kSujoShaders) && so_do_jogo) return servem;
        so_do_jogo = false;
        vs = estado.vertices;
        ps = estado.pontos;
        formato = estado.formato ? estado.formato : estado.fvf ? formato_da_fvf(estado.fvf) : 0;
        com_fixa = false;
        const Coisa* f = coisa(formato);
        if (!f || !f->serve) return problema("um desenho sem formato de vertice"), false;
        const bool na_tela = std::any_of(f->elementos.begin(), f->elementos.end(), [](const Elemento& q) { return q.uso == 9; });
        if (na_tela) vs = 0;  // com a posição pronta, o Direct3D 9 não roda o shader de vértices
        if (!vs || !ps) {
            Fixa x;
            x.ja_na_tela = na_tela;
            for (const Elemento& q : f->elementos) {
                if (q.uso == 10 && q.numero == 0) x.com_cor = true;
                if (q.uso == 10 && q.numero == 1) x.com_brilho = true;
                if (q.uso == 5 && q.numero < 8) x.texturas |= 1u << q.numero;
                if (q.uso == 3 && !vs && estado.rs[rsLuz]) problema("um desenho sem shader com luzes");
            }
            x.com_luz = estado.rs[rsLuz] && !x.ja_na_tela;
            const uint32_t* t = estado.ts[0];
            if (!ps) x.cor = t[1], x.cor1 = t[2], x.cor2 = t[3], x.alfa = t[4], x.alfa1 = t[5], x.alfa2 = t[6];
            // Sem textura no lugar 0, o estágio não faz nada: sai a cor do vértice.
            const bool le = (x.cor != 3 && x.cor1 == 2) || (x.cor != 2 && x.cor2 == 2) || (x.alfa != 3 && x.alfa1 == 2) || (x.alfa != 2 && x.alfa2 == 2);
            if (!ps && le && !estado.textura[0]) x.cor = x.alfa = 2, x.cor1 = x.alfa1 = 0;
            if (!ps && estado.ts[1][1] != 1) problema("um desenho sem shader com varias texturas");
            if (estado.rs[rsNevoa] && !ps) problema("um desenho sem shader com nevoa");
            const std::vector<uint32_t> qual = {x.ja_na_tela, x.com_cor, x.com_brilho, x.texturas, x.com_luz, x.cor, x.cor1, x.cor2, x.alfa, x.alfa1, x.alfa2};
            uint32_t& id = quais_fixas[qual];
            if (!id) {
                std::vector<uint32_t> v3, p3;
                std::string erro = shaders_da_fixa(x, v3, p3);
                fixas.emplace_back();
                fixas.emplace_back();
                Coisa &a = fixas[fixas.size() - 2], &b = fixas.back();
                if (erro.empty()) erro = examinar(v3.data(), v3.size(), a.shader);
                if (erro.empty()) erro = examinar(p3.data(), p3.size(), b.shader);
                a.serve = b.serve = erro.empty();
                if (!erro.empty()) problema(erro);
                id = static_cast<uint32_t>(coisas.size() + fixas.size() - 1);
            }
            if (!vs) com_fixa = true, vs = id;
            if (!ps) ps = id + 1;
        }
        so_do_jogo = !com_fixa && ps == estado.pontos;
        return servem = coisa(vs)->serve && coisa(ps)->serve;
    }
    std::map<uint32_t, uint32_t> formatos_da_fvf;
    uint32_t formato_da_fvf(uint32_t fvf) {
        uint32_t& id = formatos_da_fvf[fvf];
        if (id) return id;
        fixas.emplace_back();
        std::vector<Elemento>& l = fixas.back().elementos;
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
        fixas.back().serve = true;
        return id = static_cast<uint32_t>(coisas.size() + fixas.size());
    }

    void ajustes_da_fixa(float (&k)[kAjustesDaFixa][4]) const {
        const Coisa* f = coisa(formato);
        const bool na_tela = std::any_of(f->elementos.begin(), f->elementos.end(), [](const Elemento& q) { return q.uso == 9; });
        if (na_tela) {
            const float x = static_cast<float>(estado.janela[0]), y = static_cast<float>(estado.janela[1]);
            const float l = static_cast<float>(std::max(1u, estado.janela[2])), a = static_cast<float>(std::max(1u, estado.janela[3]));
            const float t[] = {2 / l, -2 / a, -1 - 2 * x / l, 1 + 2 * y / a};
            std::memcpy(k[0], t, sizeof t);
        } else {
            const Matriz m = vezes(vezes(estado.mundo, estado.vista), estado.projecao);
            for (size_t i = 0; i < 16; ++i) k[i % 4][i / 4] = m[i];
        }
        const std::array<float, 4> ambiente = cor_de(estado.rs[rsAmbiente]);
        // D3DMATERIAL9: difusa, ambiente, brilho e luz própria, quatro números cada. Sem lâmpadas, sobram duas.
        for (size_t i = 0; i < 3; ++i) k[4][i] = std::min(1.f, estado.material[13 + i] + estado.material[4 + i] * ambiente[i]);
    }

    // Os ajustes que cada shader lê, juntos e na ordem em que o código dele espera.
    static void juntar(float* para, const float (*de)[4], const std::vector<uint32_t>& quais) {
        for (const uint32_t c_ : quais) {
            std::memcpy(para, de[c_], 16);
            para += 4;
        }
    }
    template <size_t N>
    static bool mudou_um(const std::bitset<N>& mudou, const Shader& s) {
        if (mudou.none()) return false;
        if (s.por_endereco) return true;
        return std::any_of(s.lidos.begin(), s.lidos.end(), [&](uint32_t r) { return mudou[r]; });
    }
    void mandar_ajustes() {
        const Shader &sv = coisa(vs)->shader, &sp = coisa(ps)->shader;
        if (dono_dos_v != vs || com_fixa || mudou_um(mudou_v, sv)) sujo |= kAjustesV;
        if (dono_dos_p != ps || mudou_um(mudou_p, sp)) sujo |= kAjustesP;
        if (sujo & (kAjustesV | kAjustesP)) {
            // Os dois precisam estar no mesmo pedaço de memória; se ele mudou, os dois vão de novo.
            abrir_espaco(2 * maior_bloco() + 1024);
            if (pedaco != pedaco_dos_ajustes) sujo |= kAjustesV | kAjustesP;
            pedaco_dos_ajustes = pedaco;
        }
        if (sujo & kAjustesV) {
            float* m = reinterpret_cast<float*>(mandar((kNossosDosVertices + sv.lidos.size()) * 16, static_cast<size_t>(maior_bloco()), inicio_v));
            std::memcpy(m, estado.cv, kNossosDosVertices * 16);
            m += kNossosDosVertices * 4;
            if (com_fixa) {
                float k[kAjustesDaFixa][4] = {};
                ajustes_da_fixa(k);
                juntar(m, k, sv.lidos);
            } else if (sv.por_endereco) {  // todos, com os números escritos no próprio shader no meio
                std::memcpy(m, estado.cv[kNossosDosVertices], sv.lidos.size() * 16);
                for (const Shader::Fixo& f : sv.fixos) std::memcpy(m + f.qual * 4, f.v.data(), 16);
            } else {
                juntar(m, estado.cv + kNossosDosVertices, sv.lidos);
            }
            dono_dos_v = vs;
            mudou_v.reset();
        }
        if (sujo & kAjustesP) {
            float* m = reinterpret_cast<float*>(mandar((kNossosDosPontos + sp.lidos.size()) * 16, static_cast<size_t>(maior_bloco()), inicio_p));
            const float nosso[4] = {static_cast<float>(estado.rs[rsAlfaLimite] & 255) / 255, 0, 0, 0};
            std::memcpy(m, nosso, 16);
            juntar(m + kNossosDosPontos * 4, estado.cp + kNossosDosPontos, sp.lidos);
            dono_dos_p = ps;
            mudou_p.reset();
        }
        if ((sujo & (kAjustesV | kAjustesP)) || !ligado.ajustes) {
            const uint32_t inicios[] = {inicio_v, inicio_p};
            ligado.ajustes = pedacos[pedaco_dos_ajustes].ajustes;
            v.CmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, molde, 0, 1, &ligado.ajustes, 2, inicios);
        }
    }

    // As texturas que os dois shaders leem, e quais delas são também alvos.
    uint32_t amostrador_de[kLugares] = {};  // número mais um; 0 é por descobrir
    std::vector<uint32_t> alvos_lidos;
    VkDescriptorSet texturas_do_desenho = VK_NULL_HANDLE;
    void juntar_texturas() {
        const Shader &sv = coisa(vs)->shader, &sp = coisa(ps)->shader;
        Texturas t = {};
        alvos_lidos.clear();
        for (uint32_t i = 0; i < kLugares; ++i) {
            const Shader& s = i < 16 ? sp : sv;
            const uint32_t n = i < 16 ? i : i - 16;
            if (!(s.texturas >> n & 1)) {
                t[i] = 1u << 8;
                continue;
            }
            const uint32_t id = estado.textura[i], forma = s.formas[n];
            const uint32_t classe = kTextura + forma - 2;  // plana, cubo e volume, na mesma ordem
            const bool existe = id && coisas[id - 1].leitura && g.recursos[id - 1].classe == classe;
            if (!amostrador_de[i]) amostrador_de[i] = amostrador(estado.ler[i]) + 1;
            t[i] = (existe ? id + 3 : forma - 1) << 8 | (amostrador_de[i] - 1);
            if (existe && coisas[id - 1].alvo) alvos_lidos.push_back(id - 1);
        }
        texturas_do_desenho = texturas(t);
    }

    Chave chave(uint32_t d3d_figura, bool com_indices) const {
        Chave k = {};
        k.vertices = vs;
        k.pontos = ps;
        k.formato = formato;
        if (com_indices) {
            for (uint32_t i = 0; i < kFluxos; ++i) k.por_instancia |= (estado.fluxo[i].frequencia >> 31) << i;
        }
        const uint32_t* rs = estado.rs;
        if (rs[rsMistura]) {
            const bool separado = rs[rsAlfaSeparado] != 0;
            k.mistura = 1 | (rs[rsOrigem] & 15) << 1 | (rs[rsDestino] & 15) << 5 | (rs[rsMisturaOp] & 7) << 9 |
                        (rs[separado ? rsOrigemAlfa : rsOrigem] & 15) << 12 | (rs[separado ? rsDestinoAlfa : rsDestino] & 15) << 16 |
                        (rs[separado ? rsMisturaAlfaOp : rsMisturaOp] & 7) << 20;
        }
        k.mascaras = (rs[rsMascara0] & 15) | (rs[rsMascara1] & 15) << 4 | (rs[rsMascara1 + 1] & 15) << 8 | (rs[rsMascara1 + 2] & 15) << 12;
        k.familia = familia_da_figura(d3d_figura);
        k.planos = com_fixa ? 0 : rs[rsPlanos] & 63;
        k.teste_de_alfa = rs[rsTesteDeAlfa] ? rs[rsAlfaCompara] : 8;
        for (uint32_t i = 0; i < 4; ++i) {
            if (!parte_de(estado.alvo[i])) continue;
            const Formato& f = coisas[estado.alvo[i].id - 1].formato;
            const uint32_t d3d = g.recursos[estado.alvo[i].id - 1].formato;
            k.cores[i] = static_cast<uint32_t>(f.f) | (d3d == 22 || d3d == 33 ? 1u << 31 : 0);
            if (i == 0 && k.teste_de_alfa != 8) k.bits_do_alfa = f.bits_do_alfa;
        }
        if (parte_de(estado.fundo)) k.profundidade = coisas[estado.fundo.id - 1].formato.f;
        return k;
    }

    // Só pede o que mudou: a cada pedido o driver trabalha, mesmo quando o valor é o mesmo.
    void ajustar_fundo() {
        const uint32_t* rs = estado.rs;
        const bool tem = parte_de(estado.fundo) != VK_NULL_HANDLE, z = tem && rs[rsZ], estencil = tem && rs[rsEstencil];
        uint32_t (&antes_)[8] = ligado.fundo;
        const auto mudou = [&](size_t qual, uint32_t valor) { return antes_[qual] != valor ? antes_[qual] = valor, true : false; };
        if (mudou(0, z)) v.CmdSetDepthTestEnable(c, z);
        if (mudou(1, z && rs[rsZEscreve])) v.CmdSetDepthWriteEnable(c, z && rs[rsZEscreve]);
        if (mudou(2, rs[rsZCompara])) v.CmdSetDepthCompareOp(c, comparacao(rs[rsZCompara]));
        if (mudou(3, estencil)) v.CmdSetStencilTestEnable(c, estencil);
        const auto junto = [&](uint32_t de) { return (rs[de] & 15) | (rs[de + 1] & 15) << 4 | (rs[de + 2] & 15) << 8 | (rs[de + 3] & 15) << 12; };
        const uint32_t frente = junto(rsEstencilFalha), verso = rs[rsDoisLados] ? junto(rsVerso) : frente;
        if (mudou(4, frente | verso << 16)) {
            const auto lado = [&](VkStencilFaceFlags f, uint32_t de) {
                v.CmdSetStencilOp(c, f, operacao_do_estencil(rs[de]), operacao_do_estencil(rs[de + 2]), operacao_do_estencil(rs[de + 1]), comparacao(rs[de + 3]));
            };
            lado(VK_STENCIL_FACE_FRONT_AND_BACK, rsEstencilFalha);
            if (rs[rsDoisLados]) lado(VK_STENCIL_FACE_BACK_BIT, rsVerso);
        }
        if (mudou(5, rs[rsEstencilLe] & 255)) v.CmdSetStencilCompareMask(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilLe] & 255);
        if (mudou(6, rs[rsEstencilEscreve] & 255)) v.CmdSetStencilWriteMask(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilEscreve] & 255);
        if (mudou(7, rs[rsEstencilValor] & 255)) v.CmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, rs[rsEstencilValor] & 255);
    }
    void ajustar_janela() {
        // O centro do ponto no Direct3D 9 fica no canto do ponto de hoje: por isso o meio ponto, exato. Um pouco
        // menos já borra a imagem, porque o erro se soma a cada passagem de tela cheia. O y é ao contrário.
        constexpr float meio = 0.5f;
        const float altura = static_cast<float>(estado.janela[3]), perto = como_real(estado.janela[4]), longe = como_real(estado.janela[5]);
        // O Direct3D 9 não deixa a faixa de profundidade fechar: perto de zero, ela tem pelo menos um milésimo.
        VkViewport j = {static_cast<float>(estado.janela[0]) + meio, static_cast<float>(estado.janela[1]) + altura + meio, static_cast<float>(estado.janela[2]), -altura,
                        std::min(std::max(perto, 0.f), 1.f), std::min(std::max(std::max(longe, perto + (perto >= 0.5f ? 0.f : 0.001f)), 0.f), 1.f)};
        if (j.width <= 0) j.width = 1;
        const VkRect2D r = onde_pinta();
        v.CmdSetViewport(c, 0, 1, &j);
        v.CmdSetScissor(c, 0, 1, &r);
    }
    // Só os fluxos que o pipeline lê, e só os que mudaram.
    void ligar_fluxos() {
        for (uint32_t i = 0; i <= kFluxos; ++i) {
            if (!(fluxos_lidos >> i & 1)) continue;
            VkBuffer b = zeros.b;
            VkDeviceSize em = 0, passo = 0;
            if (i < kFluxos) {
                const Fluxo& f = estado.fluxo[i];
                const bool e_solto = i == 0 && estado.solto;
                const Lugar achado = e_solto ? Lugar{estado.solto, estado.solto_em} : buffer(f.id);
                if (achado.b) b = achado.b, em = achado.em + (e_solto ? 0 : f.inicio), passo = f.passo;
            }
            if (ligado.fluxo[i] == b && ligado.em[i] == em && ligado.passo[i] == passo) continue;
            ligado.fluxo[i] = b, ligado.em[i] = em, ligado.passo[i] = passo;
            v.CmdBindVertexBuffers2(c, i, 1, &b, &em, nullptr, &passo);
        }
    }
    Lugar buffer(uint32_t id) const {
        if (id && id <= coisas.size()) return coisas[id - 1].buffer;
        const auto a = id > kPrimeiraVersao ? versoes.find(id) : versoes.end();
        return a == versoes.end() ? Lugar() : a->second;
    }
    void ligar_indices() {
        const Lugar l = buffer(estado.indices);
        if (!l.b) return;
        const VkIndexType tipo = coisas[(estado.indices > kPrimeiraVersao ? original.at(estado.indices) : estado.indices) - 1].indice;
        primeiro_indice = static_cast<uint32_t>(l.em / (tipo == VK_INDEX_TYPE_UINT32 ? 4 : 2));
        if (l.b == ligado.indices && tipo == ligado.tipo_dos_indices) return;
        v.CmdBindIndexBuffer(c, l.b, 0, tipo);
        ligado.indices = l.b;
        ligado.tipo_dos_indices = tipo;
    }
    uint32_t primeiro_indice = 0;
    std::unordered_map<uint32_t, uint32_t> original;  // de que buffer é cada versão

    // Deixa tudo ligado para um desenho. Falso se ele não pode ser feito.
    bool aprontar(uint32_t d3d_figura, bool com_indices) {
        if (!escolher_shaders()) return false;
        if (estado.rs[rsPreencher] != 3 && d3d_figura >= 4) problema("um desenho em linhas (wireframe)");
        if (estado.rs[rsInclinado] || estado.rs[rsAfastado]) problema("um desenho com a profundidade afastada");
        if (estado.rs[rsSrgb]) problema("um alvo em sRGB");
        if (vs != ultimo_vs || ps != ultimo_ps || formato != ultimo_formato || com_indices != ultimo_com_indices || d3d_figura != ultima_figura) {
            if (vs != ultimo_vs || ps != ultimo_ps) sujo |= kSujoTexturas;
            ultimo_vs = vs, ultimo_ps = ps, ultimo_formato = formato, ultimo_com_indices = com_indices, ultima_figura = d3d_figura;
            sujo |= kPipeline;
        }
        if (sujo & kSujoTexturas) juntar_texturas();
        // Também depois de um desenho no alvo: pode ser a primeira leitura do que ele acabou de escrever.
        if (std::any_of(alvos_lidos.begin(), alvos_lidos.end(), [&](uint32_t i) { return coisas[i].escrito == etapa; })) fechar_etapa();
        if (!abrir_etapa()) return false;
        if (sujo & kPipeline) {
            const Pronto& p = pipeline(chave(d3d_figura, com_indices));
            if (p.p != ligado.pipeline) {
                v.CmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, p.p);
                ++numeros.trocas_de_pipeline;
                ligado.pipeline = p.p;
                fluxos_lidos = p.fluxos;
                sujo |= kSujoFluxos;
            }
            if (ligado.figura != d3d_figura) v.CmdSetPrimitiveTopology(c, figura(d3d_figura));
            ligado.figura = d3d_figura;
        }
        if (texturas_do_desenho != ligado.texturas) {
            v.CmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, molde, 1, 1, &texturas_do_desenho, 0, nullptr);
            ++numeros.trocas_de_textura;
            ligado.texturas = texturas_do_desenho;
        }
        mandar_ajustes();
        if (sujo & kSujoFluxos) ligar_fluxos();
        if ((sujo & kSujoIndices) && com_indices) ligar_indices();
        if (sujo & kFundo) ajustar_fundo();
        if (sujo & kJanela) ajustar_janela();
        if (sujo & kCorFixa) v.CmdSetBlendConstants(c, cor_de(estado.rs[rsFatorFixo]).data());
        if (sujo & kLado) v.CmdSetCullMode(c, (std::max(estado.rs[rsCorte], 1u) - 1) & 3);  // 1 nada, 2 frente, 3 verso: no Vulkan, 0, 1 e 2
        sujo = com_indices ? 0 : sujo & kSujoIndices;  // sem índices neste desenho, eles continuam por ligar

        for (uint32_t i = 0; i < 4; ++i) {
            if (estado.alvo[i].id) coisas[estado.alvo[i].id - 1].escrito = etapa;
        }
        if (estado.fundo.id && ((estado.rs[rsZ] && estado.rs[rsZEscreve]) || estado.rs[rsEstencil])) coisas[estado.fundo.id - 1].escrito = etapa;
        ++numeros.desenhos;
        ++desenhos_no_envio;
        return true;
    }
    uint32_t ultimo_vs = 0, ultimo_ps = 0, ultimo_formato = 0, ultima_figura = 0;
    bool ultimo_com_indices = false;

    uint32_t instancias() {
        const uint32_t f = estado.fluxo[0].frequencia;
        for (const Fluxo& x : estado.fluxo) {
            if ((x.frequencia >> 31) && (x.frequencia & 0x3FFFFFFFu) != 1) problema("instancias que repetem o mesmo dado");
        }
        return f & Ligacoes::kRepetido ? std::max(1u, f & 0x3FFFFFFFu) : 1;
    }
    // Os vértices que vêm junto com o pedido. O Direct3D 9 esquece o fluxo 0 depois.
    template <class F>
    void desenho_solto(const uint8_t* p, size_t n, uint32_t passo, F desenhar) {
        uint32_t em = 0;
        std::memcpy(mandar(n, 0, em), p, n);
        estado.solto = pedacos[pedaco].b.b;
        estado.solto_em = em;
        estado.fluxo[0] = {0, 0, passo, 1};
        sujo |= kSujoFluxos;
        desenhar();
        estado.solto = VK_NULL_HANDLE;
        estado.fluxo[0] = {};
        sujo |= kSujoFluxos;
    }

    void ajustar_alvo(uint32_t qual, const Superficie& s) {
        if (qual > 3) return;
        const Superficie antigo = estado.alvo[qual];
        if (std::memcmp(&antigo, &s, sizeof s) != 0) fechar_etapa();
        estado.alvo[qual] = s;
        sujo |= kPipeline;
        if (qual || !s.id) return;
        const VkExtent2D t = tamanho_de(s);  // o alvo principal leva a janela e o recorte com ele
        const uint32_t janela[] = {0, 0, t.width, t.height, 0, 0x3F800000u};
        std::memcpy(estado.janela, janela, sizeof janela);
        estado.recorte[0] = estado.recorte[1] = 0;
        estado.recorte[2] = static_cast<int32_t>(t.width);
        estado.recorte[3] = static_cast<int32_t>(t.height);
        sujo |= kJanela;
    }

    void executar(const std::vector<Pedido>& lista, uint32_t ate) {
        for (const Pedido& q : lista) {
            const uint8_t* const p = g.numeros.data() + q.inicio;  // alinhado em 4 bytes
            const auto* const u = reinterpret_cast<const uint32_t*>(p);
            switch (q.tipo) {
                case POSICAO(SetRenderTarget): ajustar_alvo(u[0], ler_em<Superficie>(p, 4)); break;
                case POSICAO(SetDepthStencilSurface): {
                    const auto s = ler_em<Superficie>(p);
                    if (std::memcmp(&s, &estado.fundo, sizeof s) != 0) fechar_etapa();
                    estado.fundo = s;
                    sujo |= kPipeline | kFundo;
                    break;
                }
                case POSICAO(Clear): limpar(u, p); break;
                case POSICAO(SetTransform): {
                    Matriz* m = u[0] == 2 ? &estado.vista : u[0] == 3 ? &estado.projecao : u[0] == 256 ? &estado.mundo : nullptr;
                    if (m) std::memcpy(m->data(), p + 4, 64);
                    break;
                }
                case POSICAO(SetViewport): std::memcpy(estado.janela, p, 24); sujo |= kJanela; break;
                case POSICAO(SetMaterial): std::memcpy(estado.material, p, sizeof estado.material); break;
                case POSICAO(SetClipPlane):
                    if (u[0] < kPlanos) std::memcpy(estado.cv[u[0]], p + 4, 16);
                    sujo |= kAjustesV;
                    break;
                case POSICAO(SetScissorRect): std::memcpy(estado.recorte, p, 16); sujo |= kJanela; break;
                case POSICAO(SetRenderState):
                    if (u[0] > 255 || estado.rs[u[0]] == u[1]) break;
                    estado.rs[u[0]] = u[1];
                    sujo |= o_que_suja(u[0]);
                    break;
                case POSICAO(SetTextureStageState): if (u[0] < 8 && u[1] < 33) estado.ts[u[0]][u[1]] = u[2]; break;
                case POSICAO(SetSamplerState): {
                    const uint32_t l = lugar_da_textura(u[0]);
                    if (l >= kLugares || u[1] >= 14 || estado.ler[l][u[1]] == u[2]) break;
                    estado.ler[l][u[1]] = u[2];
                    amostrador_de[l] = 0;
                    sujo |= kSujoTexturas;
                    break;
                }
                case POSICAO(SetTexture): {
                    const uint32_t l = lugar_da_textura(u[0]);
                    if (l >= kLugares || estado.textura[l] == u[1]) break;
                    estado.textura[l] = u[1];
                    sujo |= kSujoTexturas;
                    break;
                }
                case POSICAO(SetVertexDeclaration): estado.formato = u[0]; estado.fvf = 0; sujo |= kSujoShaders; break;
                case POSICAO(SetFVF): estado.fvf = u[0]; estado.formato = 0; sujo |= kSujoShaders; break;
                case POSICAO(SetVertexShader): estado.vertices = u[0]; sujo |= kSujoShaders; break;
                case POSICAO(SetPixelShader): estado.pontos = u[0]; sujo |= kSujoShaders; break;
                case POSICAO(SetVertexShaderConstantF):
                    if (u[0] >= kAjustesDosVertices || u[1] > kAjustesDosVertices - u[0]) break;
                    std::memcpy(estado.cv[kNossosDosVertices + u[0]], p + 8, u[1] * 16);
                    for (uint32_t i = 0; i < u[1]; ++i) mudou_v.set(u[0] + i);
                    break;
                case POSICAO(SetPixelShaderConstantF):
                    if (u[0] >= kAjustesDosPontos || u[1] > kAjustesDosPontos - u[0]) break;
                    std::memcpy(estado.cp[kNossosDosPontos + u[0]], p + 8, u[1] * 16);
                    for (uint32_t i = 0; i < u[1]; ++i) mudou_p.set(u[0] + i);
                    break;
                case POSICAO(SetVertexShaderConstantB):
                    for (uint32_t i = 0; i < u[1] && u[0] + i < 16; ++i) estado.cv[kPlanos + (u[0] + i) / 4][(u[0] + i) % 4] = u[2 + i] ? 1.f : 0.f;
                    sujo |= kAjustesV;
                    break;
                case POSICAO(SetStreamSource):
                    if (u[0] >= kFluxos) break;
                    estado.fluxo[u[0]].id = u[1];
                    estado.fluxo[u[0]].inicio = u[2];
                    estado.fluxo[u[0]].passo = u[3];
                    sujo |= kSujoFluxos;
                    break;
                case POSICAO(SetStreamSourceFreq): 
                    if (u[0] >= kFluxos || estado.fluxo[u[0]].frequencia == u[1]) break;
                    estado.fluxo[u[0]].frequencia = u[1];
                    sujo |= kPipeline;
                    break;
                case POSICAO(SetIndices): estado.indices = u[0]; sujo |= kSujoIndices; break;
                case POSICAO(DrawPrimitive):
                    if (aprontar(u[0], false)) v.CmdDraw(c, quantos_indices(u[0], u[2]), 1, u[1], 0);
                    break;
                case POSICAO(DrawIndexedPrimitive):
                    if (buffer(estado.indices).b && aprontar(u[0], true)) v.CmdDrawIndexed(c, quantos_indices(u[0], u[5]), instancias(), primeiro_indice + u[4], static_cast<int32_t>(u[1]), 0);
                    break;
                case POSICAO(DrawPrimitiveUP):
                    desenho_solto(p + 12, static_cast<size_t>(quantos_indices(u[0], u[1])) * u[2], u[2], [&] {
                        if (aprontar(u[0], false)) v.CmdDraw(c, quantos_indices(u[0], u[1]), 1, 0, 0);
                    });
                    break;
                case POSICAO(DrawIndexedPrimitiveUP):  // figura, menor, vértices, figuras, formato, passo, bytes dos índices
                    desenho_solto(p + 28 + ((u[6] + 3) & ~3u), static_cast<size_t>(u[1] + u[2]) * u[5], u[5], [&] {
                        uint32_t em = 0;
                        std::memcpy(mandar(u[6], 0, em), p + 28, u[6]);
                        const VkBuffer b = pedacos[pedaco].b.b;
                        if (!aprontar(u[0], true)) return;
                        v.CmdBindIndexBuffer(c, b, em, u[4] == 102 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
                        v.CmdDrawIndexed(c, quantos_indices(u[0], u[3]), 1, 0, 0, 0);
                        estado.indices = 0;
                        ligado.indices = VK_NULL_HANDLE;
                        sujo |= kSujoIndices;
                    });
                    break;
                case POSICAO(StretchRect): copiar(p); break;
                case POSICAO(ColorFill): pintar(p); break;
                default: break;
            }
            if (ate && e_um_desenho(q.tipo) && numeros.desenhos >= ate) return;
        }
    }

    // Os alvos como estavam quando o quadro começou; os que não vieram no arquivo, em zero.
    void repor() {
        for (Coisa& o : coisas) {
            o.escrito = 0;
            if (o.imagem && o.alvo && !o.cheias) limpar_imagem(o.imagem, aspecto_de(o), 0);
        }
        for (const Antes& a : antes) v.CmdCopyBufferToImage(c, a.de, a.para, kGeral, 1, &a.pedaco);
        barreira();
    }

    void recomecar() {
        numeros = {};
        pedaco = 0;
        no_pedaco = 0;
        etapa = 1;
        aberta = false;
        ultimo_vs = ultimo_ps = ultimo_formato = ultima_figura = 0;
        dono_dos_v = dono_dos_p = 0;
        std::fill(std::begin(amostrador_de), std::end(amostrador_de), 0u);
        desenhos_no_envio = 0;
        estado_de_fabrica();
        comando_novo();
    }
    void repetir(Tempo& t, uint32_t ate) {
        recomecar();
        comecar_comandos();
        repor();
        executar(g.ajustes, 0);
        enviar(true);
        esperar();  // o ponto de partida fica fora da conta

        const double comecou = agora_ms();
        comecar_comandos();
        comando_novo();
        if (relogio) {
            v.CmdResetQueryPool(c, relogio, 0, 2);
            v.CmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, relogio, 0);
        }
        executar(g.quadro, ate);
        fechar_etapa();
        if (relogio) v.CmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, relogio, 1);
        enviar(true);
        t.cpu_ms = agora_ms() - comecou;
        esperar();
        t.total_ms = agora_ms() - comecou;
        t.placa_ms = -1;
        uint64_t r[2] = {};
        if (relogio && v.GetQueryPoolResults(v.d, relogio, 0, 2, sizeof r, r, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && r[1] >= r[0]) {
            t.placa_ms = static_cast<double>(r[1] - r[0]) * static_cast<double>(v.dados.limits.timestampPeriod) / 1e6;
        }
        numeros.pipelines = static_cast<uint32_t>(pipelines.size());
    }

    // Depois de um repetir(): os pipelines e os conjuntos de texturas já existem, como num jogo rodando.
    void ensaiar(double& ms) {
        const Numeros antes_dele = numeros;
        struct Volta {
            Placa& v;
            ~Volta() { v.fingir(false); }
        } volta_ao_normal{v};
        v.fingir(true);
        recomecar();
        comecar_comandos();
        executar(g.ajustes, 0);
        proximo = 0;
        const double comecou = agora_ms();
        comecar_comandos();
        comando_novo();
        executar(g.quadro, 0);
        fechar_etapa();
        enviar(true);
        ms = agora_ms() - comecou;
        proximo = 0;
        numeros = antes_dele;
    }

    ImagemGravada imagem(bool do_alvo_atual) {
        ImagemGravada i;
        const Superficie s = do_alvo_atual ? estado.alvo[0] : Superficie{1, 0, 0};
        if (!s.id || coisas.empty() || !coisas[s.id - 1].imagem || coisas[s.id - 1].formato.profundidade) return i;
        const Recurso& r = g.recursos[s.id - 1];
        const VkExtent2D t = tamanho_de(s);
        i.largura = t.width;
        i.altura = t.height;
        i.formato = r.formato;
        i.por_linha = bytes_por_linha(r.formato, t.width);
        i.bytes.resize(static_cast<size_t>(i.por_linha) * i.altura);
        if (volta.tamanho < i.bytes.size()) volta = v.buffer(i.bytes.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, Placa::Onde::kLer);
        comecar_comandos();
        VkBufferImageCopy k = {};
        k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, s.nivel, s.face, 1};
        k.imageExtent = {t.width, t.height, 1};
        v.CmdCopyImageToBuffer(c, coisas[s.id - 1].imagem, kGeral, volta.b, 1, &k);
        VkMemoryBarrier2 m = {};
        m.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        m.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        m.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        m.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.memoryBarrierCount = 1;
        di.pMemoryBarriers = &m;
        v.CmdPipelineBarrier2(c, &di);
        enviar(true);
        esperar();
        std::memcpy(i.bytes.data(), volta.memoria, i.bytes.size());
        return i;
    }
    Buffer volta;

    ~Interno() {
        if (!v.d) return;
        v.DeviceWaitIdle(v.d);
        for (const auto& p : pipelines) v.DestroyPipeline(v.d, p.second.p, nullptr);
        for (const auto& m : modulos) v.DestroyShaderModule(v.d, m.second, nullptr);
        for (VkDescriptorPool p : panelas) v.DestroyDescriptorPool(v.d, p, nullptr);
        for (VkSampler s : amostradores) v.DestroySampler(v.d, s, nullptr);
        for (VkImageView w : vistas) v.DestroyImageView(v.d, w, nullptr);
        v.DestroyPipelineLayout(v.d, molde, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_das_texturas, nullptr);
        v.DestroyDescriptorSetLayout(v.d, molde_dos_ajustes, nullptr);
        v.DestroyQueryPool(v.d, relogio, nullptr);
        v.DestroyFence(v.d, cerca, nullptr);
        v.DestroyCommandPool(v.d, panela, nullptr);
    }
};

// ---------------------------------------------------------------- a parte de fora

namespace {
template <class F>
std::string cuidar(F f) {
    try {
        return f();
    } catch (const std::bad_alloc&) {
        return "faltou memoria";
    } catch (const std::exception& e) {
        return e.what();
    }
}
}  // namespace

Motor::Motor() : i_(new Interno) {}
Motor::~Motor() = default;

std::string Motor::abrir(bool validar) {
    return cuidar([&] {
        std::string erro = i_->v.abrir(validar);
        if (erro.empty()) i_->preparar();
        return erro;
    });
}

std::string Motor::carregar(std::FILE* f) {
    return cuidar([&] {
        Receptor quem;
        quem.recurso = [&](const Recurso& r, const uint8_t* extra, size_t n) { i_->criar(r, extra, n); };
        quem.conteudo = [&](const Conteudo& c, const uint8_t* p) { i_->encher(c, p); };
        std::string erro = ler_gravacao(f, i_->g, quem);
        if (erro.empty() && (i_->g.recursos.empty() || i_->g.recursos[0].classe != kTela)) erro = "o quadro nao comeca pela tela";
        if (!erro.empty()) return erro;
        for (const Versao& e : i_->g.versoes) i_->original[e.id] = e.original;
        i_->terminar_carga();
        return erro;
    });
}

std::string Motor::repetir(Tempo& t, uint32_t ate) {
    return cuidar([&] {
        i_->repetir(t, ate);
        return std::string();
    });
}
std::string Motor::ensaiar(double& ms) {
    return cuidar([&] {
        i_->ensaiar(ms);
        return std::string();
    });
}
ImagemGravada Motor::imagem(bool do_alvo_atual) {
    ImagemGravada i;
    const std::string erro = cuidar([&] {
        i = i_->imagem(do_alvo_atual);
        return std::string();
    });
    if (!erro.empty()) i_->problema(erro);
    return i;
}

std::string Motor::placa() const { return i_->v.dados.deviceName; }
size_t Motor::memoria() const { return i_->v.usada; }
const Numeros& Motor::numeros() const { return i_->numeros; }
const Gravacao& Motor::gravacao() const { return i_->g; }
std::vector<std::string> Motor::problemas() const { return i_->problemas; }
const std::vector<std::string>& Motor::conferencia() const { return i_->v.conferencia; }

}  // namespace arc
