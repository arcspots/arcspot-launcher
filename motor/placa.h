// O mínimo do Vulkan que o motor usa: abrir a placa, guardar memória e criar buffers e imagens.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#define VK_NO_PROTOTYPES
#include "../terceiros/vulkan/vulkan_core.h"

#undef CreateSemaphore  // o windows.h usa este nome para outra coisa

// O pedaço do Vulkan que fala do Windows, escrito aqui para não precisar do windows.h.
struct VkWin32SurfaceCreateInfoKHR {
    VkStructureType sType;
    const void* pNext;
    VkFlags flags;
    void* hinstance;
    void* hwnd;
};
using PFN_vkCreateWin32SurfaceKHR = VkResult(VKAPI_PTR*)(VkInstance, const VkWin32SurfaceCreateInfoKHR*, const VkAllocationCallbacks*, VkSurfaceKHR*);

// As funções do Vulkan, uma por linha. Elas vêm do driver, em tempo de execução: assim nada precisa ser instalado
// para compilar, e um computador sem Vulkan recebe um aviso em vez de um erro do Windows.
#define ARC_VK_INSTANCIA(X) \
    X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceFeatures2) \
    X(GetPhysicalDeviceFormatProperties) X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceQueueFamilyProperties) \
    X(CreateDevice) X(GetDeviceProcAddr)
// As que o motor chama enquanto desenha um quadro.
#define ARC_VK_COMANDOS(X) \
    X(QueueSubmit) X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdResetQueryPool) X(CmdWriteTimestamp2) \
    X(CmdPipelineBarrier2) X(CmdBeginRendering) X(CmdEndRendering) X(CmdClearAttachments) X(CmdClearColorImage) \
    X(CmdClearDepthStencilImage) X(CmdCopyBuffer) X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdCopyImage) X(CmdBlitImage) \
    X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdBindVertexBuffers2) X(CmdBindIndexBuffer) X(CmdDraw) X(CmdDrawIndexed) \
    X(CmdSetViewport) X(CmdSetScissor) X(CmdSetBlendConstants) X(CmdSetCullMode) X(CmdSetPrimitiveTopology) \
    X(CmdSetDepthTestEnable) X(CmdSetDepthWriteEnable) X(CmdSetDepthCompareOp) X(CmdSetStencilTestEnable) X(CmdSetStencilOp) \
    X(CmdSetStencilCompareMask) X(CmdSetStencilWriteMask) X(CmdSetStencilReference) \
    X(CmdSetDepthBiasEnable) X(CmdSetDepthBias) X(CmdBeginQuery) X(CmdEndQuery)
#define ARC_VK_DEVICE(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(DeviceWaitIdle) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) X(DestroyImageView) \
    X(CreateSampler) X(DestroySampler) X(CreateFence) X(DestroyFence) X(WaitForFences) X(ResetFences) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) \
    X(CreateQueryPool) X(DestroyQueryPool) X(GetQueryPoolResults) X(ResetQueryPool) \
    X(CreateSemaphore) X(DestroySemaphore) X(WaitSemaphores) X(GetSemaphoreCounterValue) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) \
    X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
    X(CreateShaderModule) X(DestroyShaderModule) X(CreateGraphicsPipelines) X(DestroyPipeline) \
    ARC_VK_COMANDOS(X)

// Só para quem mostra na tela.
#define ARC_VK_TELA_INSTANCIA(X) \
    X(CreateWin32SurfaceKHR) X(DestroySurfaceKHR) X(GetPhysicalDeviceSurfaceSupportKHR) X(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
    X(GetPhysicalDeviceSurfaceFormatsKHR) X(GetPhysicalDeviceSurfacePresentModesKHR)
#define ARC_VK_TELA_DEVICE(X) \
    X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) X(QueuePresentKHR)

namespace arc {

// Reparte um espaço de tamanho fixo e recebe os pedaços de volta. Os vizinhos livres se juntam.
class Vagas {
public:
    explicit Vagas(uint64_t tamanho) : livre_(tamanho) { vagas_[0] = tamanho; }
    // O começo do pedaço, ou ~0 se não couber.
    uint64_t pegar(uint64_t n, uint64_t alinhado) {
        for (auto v = vagas_.begin(); n <= livre_ && v != vagas_.end(); ++v) {
            const uint64_t em = (v->first + alinhado - 1) / alinhado * alinhado, fim = v->first + v->second;
            if (em + n > fim) continue;
            const uint64_t antes = em - v->first;
            if (antes) v->second = antes;
            else vagas_.erase(v);
            if (em + n < fim) vagas_[em + n] = fim - em - n;
            livre_ -= n;
            return em;
        }
        return ~0ull;
    }
    void devolver(uint64_t em, uint64_t n) {
        auto v = vagas_.emplace(em, n).first;
        livre_ += n;
        const auto depois = std::next(v);
        if (depois != vagas_.end() && em + n == depois->first) v->second += depois->second, vagas_.erase(depois);
        if (v == vagas_.begin()) return;
        const auto antes = std::prev(v);
        if (antes->first + antes->second == em) antes->second += v->second, vagas_.erase(v);
    }
    uint64_t livre() const { return livre_; }

private:
    std::map<uint64_t, uint64_t> vagas_;  // onde começa cada uma, e quanto tem
    uint64_t livre_;
};

struct Buffer {
    VkBuffer b = VK_NULL_HANDLE;
    VkDeviceSize tamanho = 0;
    uint8_t* memoria = nullptr;  // só nos que o processador enxerga
};

class Placa {
public:
    Placa() = default;
    Placa(const Placa&) = delete;
    Placa& operator=(const Placa&) = delete;
    ~Placa();

    // Vazio se deu certo. `validar` liga a camada de conferência do Vulkan, se ela estiver instalada.
    // `mostrar` pede também o que é preciso para pôr a imagem numa janela.
    std::string abrir(bool validar, bool mostrar = false);

    enum class Onde { kNaPlaca, kEscrever, kEscreverSempre, kLer };  // o terceiro muda todo quadro: na placa, se couber
    // Estes lançam std::bad_alloc quando a memória acaba.
    Buffer buffer(VkDeviceSize tamanho, VkBufferUsageFlags uso, Onde onde);
    VkImage imagem(const VkImageCreateInfo& info);
    // A placa já não pode estar usando.
    void soltar(VkImage i);
    void soltar(const Buffer& b);
    // Os erros que não têm conserto no meio do quadro viram uma exceção com o nome da função.
    static void exigir(VkResult r, const char* funcao);

    bool aceita(VkFormat f, VkFormatFeatureFlags uso) const;

    // Troca as funções que gravam comandos por outras que não fazem nada, e devolve ao trocar de novo.
    // Serve para medir só a conta do motor. Quem usa cuida de não esperar pela placa no meio.
    void fingir(bool sim);

#define X(nome) PFN_vk##nome nome = nullptr;
    ARC_VK_INSTANCIA(X)
    ARC_VK_DEVICE(X)
    ARC_VK_TELA_INSTANCIA(X)
    ARC_VK_TELA_DEVICE(X)
#undef X
    VkInstance instancia = VK_NULL_HANDLE;
    VkPhysicalDevice fisica = VK_NULL_HANDLE;
    VkDevice d = VK_NULL_HANDLE;
    VkQueue fila = VK_NULL_HANDLE;
    uint32_t familia = 0;
    VkPhysicalDeviceProperties dados = {};
    bool tem_relogio = false;
    std::vector<std::string> conferencia;  // o que a camada de conferência reclamou
    std::atomic<uint32_t> blocos_pedidos{0}, us_dos_blocos{0};  // quantas vezes o driver deu memória, e o tempo disso
    size_t usada = 0;                      // memória pedida, em bytes

private:
    struct Bloco {
        VkDeviceMemory memoria;
        VkDeviceSize tamanho;
        Vagas vagas;
        uint32_t tipo;
        bool de_imagem;
        uint8_t* aberta;
    };
    struct Guardado {
        std::list<Bloco>::iterator bloco;
        VkDeviceSize em, tamanho;
    };
    // Um pedaço de um bloco grande: a placa só deixa pedir memória umas quatro mil vezes.
    Guardado guardar(const VkMemoryRequirements& r, VkMemoryPropertyFlags quer, VkMemoryPropertyFlags prefere, bool de_imagem);

    void devolver(const Guardado& g);

    void* dll_ = nullptr;
    std::vector<PFN_vkVoidFunction> de_verdade_;
    VkDebugUtilsMessengerEXT ouvinte_ = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr buscar_ = nullptr;
    VkPhysicalDeviceMemoryProperties memorias_ = {};
    std::list<Bloco> blocos_;
    std::unordered_map<VkBuffer, Guardado> buffers_;
    std::unordered_map<VkImage, Guardado> imagens_;
};

}  // namespace arc
