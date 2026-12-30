// A janela: leva o quadro pronto até o monitor. Só a thread que entrega usa. Só o vivo.h inclui este arquivo.
#pragma once
#include "comum.h"

namespace arc {

class Tela {
public:
    explicit Tela(Placa& v) : v_(v) {}
    Tela(const Tela&) = delete;
    Tela& operator=(const Tela&) = delete;
    ~Tela() { fechar(); }

    struct Pedido {
        void* janela = nullptr;
        VkImage imagem = VK_NULL_HANDLE;
        VkExtent2D tamanho = {};
        bool esperar_monitor = true;
    };

    // Copia a imagem para a janela e mostra. `avisa` e `valor`: o que a placa marca quando terminar de copiar.
    // Uma janela minimizada, ou no meio de uma troca de tamanho, só pula este quadro.
    void mostrar(const Pedido& p, VkSemaphore avisa, uint64_t valor) {
        if (p.janela != janela_ || p.esperar_monitor != esperar_monitor_) fechar();
        janela_ = p.janela;
        esperar_monitor_ = p.esperar_monitor;
        for (int tentativa = 0; tentativa < 2; ++tentativa) {
            if (!troca_ && !abrir()) break;
            Vez& vez = vezes_[qual_];
            // O comando desta vez pode ainda estar na placa.
            Placa::exigir(v_.WaitForFences(v_.d, 1, &vez.livre, VK_TRUE, kLimite), "vkWaitForFences");
            uint32_t i = 0;
            const VkResult r = v_.AcquireNextImageKHR(v_.d, troca_, kLimite, vez.chegou, VK_NULL_HANDLE, &i);
            if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) {
                fechar();
                continue;
            }
            if (r != VK_SUBOPTIMAL_KHR) Placa::exigir(r, "vkAcquireNextImageKHR");
            Placa::exigir(v_.ResetFences(v_.d, 1, &vez.livre), "vkResetFences");
            gravar(vez.c, p, i);
            enviar(vez, i, avisa, valor);
            qual_ = (qual_ + 1) % kVezes;
            const VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, nullptr, 1, &prontas_[i], 1, &troca_, &i, nullptr};
            const VkResult m = v_.QueuePresentKHR(v_.fila, &pi);
            if (m == VK_ERROR_OUT_OF_DATE_KHR || m == VK_ERROR_SURFACE_LOST_KHR || m == VK_SUBOPTIMAL_KHR) fechar();
            else Placa::exigir(m, "vkQueuePresentKHR");
            return;
        }
        // Nada foi mostrado, mas quem espera por este valor precisa receber.
        VkTimelineSemaphoreSubmitInfo ti = {};
        ti.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        ti.signalSemaphoreValueCount = 1;
        ti.pSignalSemaphoreValues = &valor;
        VkSubmitInfo si = {};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.pNext = &ti;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &avisa;
        Placa::exigir(v_.QueueSubmit(v_.fila, 1, &si, VK_NULL_HANDLE), "vkQueueSubmit");
    }

    void fechar() {
        if (!v_.d || !v_.DestroySwapchainKHR) return;
        v_.DeviceWaitIdle(v_.d);
        for (VkSemaphore s : prontas_) v_.DestroySemaphore(v_.d, s, nullptr);
        prontas_.clear();
        for (Vez& vez : vezes_) {
            v_.DestroySemaphore(v_.d, vez.chegou, nullptr);
            v_.DestroyFence(v_.d, vez.livre, nullptr);
            vez = {};
        }
        v_.DestroyCommandPool(v_.d, panela_, nullptr);
        panela_ = VK_NULL_HANDLE;
        v_.DestroySwapchainKHR(v_.d, troca_, nullptr);
        troca_ = VK_NULL_HANDLE;
        v_.DestroySurfaceKHR(v_.instancia, superficie_, nullptr);
        superficie_ = VK_NULL_HANDLE;
        qual_ = 0;
    }

private:
    static constexpr uint32_t kVezes = 3;
    static constexpr uint64_t kLimite = 5000000000ull;
    struct Vez {
        VkCommandBuffer c = VK_NULL_HANDLE;
        VkSemaphore chegou = VK_NULL_HANDLE;
        VkFence livre = VK_NULL_HANDLE;
    };

    // Falso se a janela não tem tamanho agora.
    bool abrir() {
        const VkWin32SurfaceCreateInfoKHR ji = {VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR, nullptr, 0, nullptr, janela_};
        Placa::exigir(v_.CreateWin32SurfaceKHR(v_.instancia, &ji, nullptr, &superficie_), "vkCreateWin32SurfaceKHR");
        VkBool32 pode = VK_FALSE;
        Placa::exigir(v_.GetPhysicalDeviceSurfaceSupportKHR(v_.fisica, v_.familia, superficie_, &pode), "vkGetPhysicalDeviceSurfaceSupportKHR");
        if (!pode) throw std::runtime_error("essa placa nao mostra imagens nesta janela");
        VkSurfaceCapabilitiesKHR tem = {};
        const VkResult r = v_.GetPhysicalDeviceSurfaceCapabilitiesKHR(v_.fisica, superficie_, &tem);
        if (r != VK_ERROR_SURFACE_LOST_KHR) Placa::exigir(r, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        tamanho_ = tem.currentExtent;
        if (r != VK_SUCCESS || !tamanho_.width || !tamanho_.height || tamanho_.width == UINT32_MAX) return fechar(), false;

        uint32_t n = 0;
        v_.GetPhysicalDeviceSurfaceFormatsKHR(v_.fisica, superficie_, &n, nullptr);
        std::vector<VkSurfaceFormatKHR> formatos(n);
        v_.GetPhysicalDeviceSurfaceFormatsKHR(v_.fisica, superficie_, &n, formatos.data());
        if (formatos.empty()) throw std::runtime_error("a janela nao aceita nenhum formato");
        VkSurfaceFormatKHR formato = formatos[0];
        for (const VkSurfaceFormatKHR& f : formatos) {
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
                formato = f;
                break;
            }
        }
        v_.GetPhysicalDeviceSurfacePresentModesKHR(v_.fisica, superficie_, &n, nullptr);
        std::vector<VkPresentModeKHR> modos(n);
        v_.GetPhysicalDeviceSurfacePresentModesKHR(v_.fisica, superficie_, &n, modos.data());
        VkPresentModeKHR modo = VK_PRESENT_MODE_FIFO_KHR;  // o único que sempre existe: espera o monitor
        for (const VkPresentModeKHR quer : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) {
            if (!esperar_monitor_ && std::find(modos.begin(), modos.end(), quer) != modos.end()) modo = quer;
        }
        VkSwapchainCreateInfoKHR ti = {};
        ti.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        ti.surface = superficie_;
        ti.minImageCount = std::max(3u, tem.minImageCount);
        if (tem.maxImageCount) ti.minImageCount = std::min(ti.minImageCount, tem.maxImageCount);
        ti.imageFormat = formato.format;
        ti.imageColorSpace = formato.colorSpace;
        ti.imageExtent = tamanho_;
        ti.imageArrayLayers = 1;
        ti.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ti.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ti.preTransform = tem.currentTransform;
        ti.compositeAlpha = tem.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        ti.presentMode = modo;
        ti.clipped = VK_TRUE;
        Placa::exigir(v_.CreateSwapchainKHR(v_.d, &ti, nullptr, &troca_), "vkCreateSwapchainKHR");
        v_.GetSwapchainImagesKHR(v_.d, troca_, &n, nullptr);
        imagens_.resize(n);
        v_.GetSwapchainImagesKHR(v_.d, troca_, &n, imagens_.data());

        const VkSemaphoreCreateInfo si = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0};
        prontas_.assign(n, VK_NULL_HANDLE);
        for (VkSemaphore& s : prontas_) Placa::exigir(v_.CreateSemaphore(v_.d, &si, nullptr, &s), "vkCreateSemaphore");
        const VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, v_.familia};
        Placa::exigir(v_.CreateCommandPool(v_.d, &pi, nullptr, &panela_), "vkCreateCommandPool");
        for (Vez& vez : vezes_) {
            const VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, panela_, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
            Placa::exigir(v_.AllocateCommandBuffers(v_.d, &ai, &vez.c), "vkAllocateCommandBuffers");
            Placa::exigir(v_.CreateSemaphore(v_.d, &si, nullptr, &vez.chegou), "vkCreateSemaphore");
            const VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
            Placa::exigir(v_.CreateFence(v_.d, &fi, nullptr, &vez.livre), "vkCreateFence");
        }
        return true;
    }

    void gravar(VkCommandBuffer c, const Pedido& p, uint32_t i) {
        const VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        Placa::exigir(v_.BeginCommandBuffer(c, &bi), "vkBeginCommandBuffer");
        VkImageMemoryBarrier2 m[2] = {};
        for (VkImageMemoryBarrier2& b : m) {
            b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        }
        m[0].image = p.imagem;
        m[0].oldLayout = m[0].newLayout = kGeral;
        m[1].image = imagens_[i];
        m[1].srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;  // o mesmo ponto em que o envio espera a imagem chegar
        m[1].srcAccessMask = 0;
        m[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        m[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        VkDependencyInfo di = {};
        di.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        di.imageMemoryBarrierCount = 2;
        di.pImageMemoryBarriers = m;
        v_.CmdPipelineBarrier2(c, &di);
        VkImageBlit k = {};
        k.srcSubresource = k.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        k.srcOffsets[1] = {static_cast<int32_t>(p.tamanho.width), static_cast<int32_t>(p.tamanho.height), 1};
        k.dstOffsets[1] = {static_cast<int32_t>(tamanho_.width), static_cast<int32_t>(tamanho_.height), 1};
        const bool igual = p.tamanho.width == tamanho_.width && p.tamanho.height == tamanho_.height;
        v_.CmdBlitImage(c, p.imagem, kGeral, imagens_[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &k, igual ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        m[1].srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        m[1].dstAccessMask = 0;
        m[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        m[1].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        di.imageMemoryBarrierCount = 1;
        di.pImageMemoryBarriers = &m[1];
        v_.CmdPipelineBarrier2(c, &di);
        Placa::exigir(v_.EndCommandBuffer(c), "vkEndCommandBuffer");
    }

    void enviar(Vez& vez, uint32_t i, VkSemaphore avisa, uint64_t valor) {
        const VkSemaphore quais[] = {avisa, prontas_[i]};
        const uint64_t valores[] = {valor, 0}, nenhum = 0;
        VkTimelineSemaphoreSubmitInfo ti = {};
        ti.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        ti.waitSemaphoreValueCount = 1;
        ti.pWaitSemaphoreValues = &nenhum;
        ti.signalSemaphoreValueCount = 2;
        ti.pSignalSemaphoreValues = valores;
        const VkPipelineStageFlags onde = VK_PIPELINE_STAGE_TRANSFER_BIT;
        const VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, &ti, 1, &vez.chegou, &onde, 1, &vez.c, 2, quais};
        Placa::exigir(v_.QueueSubmit(v_.fila, 1, &si, vez.livre), "vkQueueSubmit");
    }

    Placa& v_;
    void* janela_ = nullptr;
    bool esperar_monitor_ = true;
    VkSurfaceKHR superficie_ = VK_NULL_HANDLE;
    VkSwapchainKHR troca_ = VK_NULL_HANDLE;
    VkExtent2D tamanho_ = {};
    std::vector<VkImage> imagens_;
    std::vector<VkSemaphore> prontas_;  // uma por imagem: quem mostra espera a cópia
    VkCommandPool panela_ = VK_NULL_HANDLE;
    Vez vezes_[kVezes];
    uint32_t qual_ = 0;
};

}  // namespace arc
