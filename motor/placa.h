// O mínimo do Vulkan que o motor usa: abrir a placa, guardar memória e criar buffers e imagens.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#define VK_NO_PROTOTYPES
#include "../terceiros/vulkan/vulkan_core.h"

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
    X(CmdSetStencilCompareMask) X(CmdSetStencilWriteMask) X(CmdSetStencilReference)
#define ARC_VK_DEVICE(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(DeviceWaitIdle) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) X(DestroyImageView) \
    X(CreateSampler) X(DestroySampler) X(CreateFence) X(DestroyFence) X(WaitForFences) X(ResetFences) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) \
    X(CreateQueryPool) X(DestroyQueryPool) X(GetQueryPoolResults) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) \
    X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
    X(CreateShaderModule) X(DestroyShaderModule) X(CreateGraphicsPipelines) X(DestroyPipeline) \
    ARC_VK_COMANDOS(X)

namespace arc {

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
    std::string abrir(bool validar);

    enum class Onde { kNaPlaca, kEscrever, kEscreverSempre, kLer };  // o terceiro muda todo quadro: na placa, se couber
    // Estes lançam std::bad_alloc quando a memória acaba.
    Buffer buffer(VkDeviceSize tamanho, VkBufferUsageFlags uso, Onde onde);
    VkImage imagem(const VkImageCreateInfo& info);
    // Os erros que não têm conserto no meio do quadro viram uma exceção com o nome da função.
    static void exigir(VkResult r, const char* funcao);

    bool aceita(VkFormat f, VkFormatFeatureFlags uso) const;

    // Troca as funções que gravam comandos por outras que não fazem nada, e devolve ao trocar de novo.
    // Serve para medir só a conta do motor. Quem usa cuida de não esperar pela placa no meio.
    void fingir(bool sim);

#define X(nome) PFN_vk##nome nome = nullptr;
    ARC_VK_INSTANCIA(X)
    ARC_VK_DEVICE(X)
#undef X
    VkDevice d = VK_NULL_HANDLE;
    VkQueue fila = VK_NULL_HANDLE;
    uint32_t familia = 0;
    VkPhysicalDeviceProperties dados = {};
    bool tem_relogio = false;
    std::vector<std::string> conferencia;  // o que a camada de conferência reclamou
    size_t usada = 0;                      // memória pedida, em bytes

private:
    struct Bloco {
        VkDeviceMemory memoria;
        VkDeviceSize tamanho, ocupado;
        uint32_t tipo;
        bool de_imagem;
        uint8_t* aberta;
    };
    // Um pedaço de um bloco grande: a placa só deixa pedir memória umas quatro mil vezes.
    std::pair<Bloco*, VkDeviceSize> guardar(const VkMemoryRequirements& r, VkMemoryPropertyFlags quer, VkMemoryPropertyFlags prefere, bool de_imagem);

    void* dll_ = nullptr;
    std::vector<PFN_vkVoidFunction> de_verdade_;
    VkInstance instancia_ = VK_NULL_HANDLE;
    VkPhysicalDevice fisica_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT ouvinte_ = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr buscar_ = nullptr;
    VkPhysicalDeviceMemoryProperties memorias_ = {};
    std::vector<Bloco> blocos_;
    std::vector<VkBuffer> buffers_;
    std::vector<VkImage> imagens_;
};

}  // namespace arc
