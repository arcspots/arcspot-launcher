#include "placa.h"

#ifdef _WIN32
#include <windows.h>
#undef CreateSemaphore
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <new>
#include <stdexcept>

namespace arc {

namespace {

#ifdef _WIN32
void* abrir_biblioteca() { return LoadLibraryW(L"vulkan-1.dll"); }
void* achar(void* dll, const char* nome) { return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(dll), nome)); }
void fechar(void* dll) { FreeLibrary(static_cast<HMODULE>(dll)); }
#else
void* abrir_biblioteca() { return dlopen("libvulkan.so.1", RTLD_NOW); }
void* achar(void* dll, const char* nome) { return dlsym(dll, nome); }
void fechar(void* dll) { dlclose(dll); }
#endif

VKAPI_ATTR VkBool32 VKAPI_CALL ouvir(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                                     const VkDebugUtilsMessengerCallbackDataEXT* m, void* quem) {
    auto& lista = *static_cast<std::vector<std::string>*>(quem);
    const std::string t = std::string(m->pMessageIdName ? m->pMessageIdName : "") + ": " + m->pMessage;
    if (lista.size() < 20) lista.push_back(t.substr(0, 900));
    return VK_FALSE;
}

constexpr VkDeviceSize kBloco = 32u << 20;

}  // namespace

void Placa::exigir(VkResult r, const char* funcao) {
    if (r == VK_SUCCESS) return;
    if (r == VK_ERROR_OUT_OF_HOST_MEMORY || r == VK_ERROR_OUT_OF_DEVICE_MEMORY) throw std::bad_alloc();
    throw std::runtime_error(std::string("o Vulkan falhou em ") + funcao + " (" + std::to_string(r) + ")");
}

Placa::~Placa() {
    if (d) {
        DeviceWaitIdle(d);
        for (const auto& b : buffers_) DestroyBuffer(d, b.first, nullptr);
        for (const auto& i : imagens_) DestroyImage(d, i.first, nullptr);
        for (const Bloco& b : blocos_) FreeMemory(d, b.memoria, nullptr);
        DestroyDevice(d, nullptr);
    }
    if (ouvinte_) {
        const auto f = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(buscar_(instancia, "vkDestroyDebugUtilsMessengerEXT"));
        if (f) f(instancia, ouvinte_, nullptr);
    }
    if (instancia && DestroyInstance) DestroyInstance(instancia, nullptr);
    if (dll_) fechar(dll_);
}

std::string Placa::abrir(bool validar, bool mostrar) {
    dll_ = abrir_biblioteca();
    if (!dll_) return "este computador nao tem o Vulkan (faltou a vulkan-1.dll, que vem com o driver da placa)";
    buscar_ = reinterpret_cast<PFN_vkGetInstanceProcAddr>(achar(dll_, "vkGetInstanceProcAddr"));
    const auto criar = buscar_ ? reinterpret_cast<PFN_vkCreateInstance>(buscar_(nullptr, "vkCreateInstance")) : nullptr;
    if (!criar) return "o Vulkan deste computador esta estragado";

    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "ArcspotRepetir", 1, "ARCSPOT", 1, VK_API_VERSION_1_3};
    VkDebugUtilsMessengerCreateInfoEXT ouvinte = {VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT, nullptr, 0,
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT,
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, ouvir, &conferencia};
    const char* camada = "VK_LAYER_KHRONOS_validation";
    std::vector<const char*> extensoes;
    if (validar) extensoes.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (mostrar) extensoes.insert(extensoes.end(), {"VK_KHR_surface", "VK_KHR_win32_surface"});
    VkInstanceCreateInfo ic = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 0, nullptr, 0, nullptr};
    if (validar) {
        ic.pNext = &ouvinte;
        ic.enabledLayerCount = 1;
        ic.ppEnabledLayerNames = &camada;
    }
    ic.enabledExtensionCount = static_cast<uint32_t>(extensoes.size());
    ic.ppEnabledExtensionNames = extensoes.data();
    VkResult r = criar(&ic, nullptr, &instancia);
    if (r == VK_ERROR_LAYER_NOT_PRESENT) return "a camada de conferencia do Vulkan nao esta instalada";
    if (r != VK_SUCCESS) return "o Vulkan nao abriu (" + std::to_string(r) + ")";
#define X(nome) \
    nome = reinterpret_cast<PFN_vk##nome>(buscar_(instancia, "vk" #nome)); \
    if (!nome) return "faltou uma funcao no Vulkan: vk" #nome;
    ARC_VK_INSTANCIA(X)
    if (mostrar) {
        ARC_VK_TELA_INSTANCIA(X)
    }
#undef X
    if (validar) {
        const auto f = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(buscar_(instancia, "vkCreateDebugUtilsMessengerEXT"));
        if (f) f(instancia, &ouvinte, nullptr, &ouvinte_);
    }

    // A placa de vídeo de verdade primeiro; a embutida ou a simulada só se não houver outra.
    uint32_t n = 0;
    EnumeratePhysicalDevices(instancia, &n, nullptr);
    std::vector<VkPhysicalDevice> todas(n);
    EnumeratePhysicalDevices(instancia, &n, todas.data());
    int melhor = -1;
    std::string velha;
    for (VkPhysicalDevice p : todas) {
        VkPhysicalDeviceProperties q = {};
        GetPhysicalDeviceProperties(p, &q);
        if (q.apiVersion < VK_API_VERSION_1_3) {
            velha = q.deviceName;
            continue;
        }
        const int nota = q.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : q.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
        if (nota > melhor) {
            melhor = nota;
            fisica = p;
            dados = q;
        }
    }
    if (!fisica) return velha.empty() ? "nenhuma placa com Vulkan" : "o driver da " + velha + " e antigo: precisa do Vulkan 1.3";

    GetPhysicalDeviceQueueFamilyProperties(fisica, &n, nullptr);
    std::vector<VkQueueFamilyProperties> filas(n);
    GetPhysicalDeviceQueueFamilyProperties(fisica, &n, filas.data());
    while (familia < n && !(filas[familia].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++familia;
    if (familia == n) return "essa placa nao desenha";
    tem_relogio = filas[familia].timestampValidBits != 0;
    GetPhysicalDeviceMemoryProperties(fisica, &memorias_);

    VkPhysicalDeviceVulkan12Features tem12 = {};
    tem12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    VkPhysicalDeviceVulkan13Features tem13 = {};
    tem13.pNext = &tem12;
    tem13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceFeatures2 tem = {};
    tem.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    tem.pNext = &tem13;
    GetPhysicalDeviceFeatures2(fisica, &tem);
    VkPhysicalDeviceVulkan12Features quero12 = {};
    quero12.sType = tem12.sType;
    VkPhysicalDeviceVulkan13Features quero13 = {};
    quero13.pNext = &quero12;
    quero13.sType = tem13.sType;
    VkPhysicalDeviceFeatures2 quero = {};
    quero.sType = tem.sType;
    quero.pNext = &quero13;
    std::string falta;
#define PRECISO(quer, existe, oque) \
    quer.oque = VK_TRUE; \
    if (!existe.oque) falta = #oque;
    PRECISO(quero12, tem12, timelineSemaphore)
    PRECISO(quero12, tem12, hostQueryReset)
    PRECISO(quero13, tem13, dynamicRendering)
    PRECISO(quero13, tem13, synchronization2)
    PRECISO(quero13, tem13, shaderDemoteToHelperInvocation)
    PRECISO(quero.features, tem.features, independentBlend)
    PRECISO(quero.features, tem.features, samplerAnisotropy)
    PRECISO(quero.features, tem.features, shaderClipDistance)
    PRECISO(quero.features, tem.features, textureCompressionBC)
    PRECISO(quero.features, tem.features, robustBufferAccess)
    PRECISO(quero.features, tem.features, occlusionQueryPrecise)
#undef PRECISO
    if (!falta.empty()) return std::string("a placa ") + dados.deviceName + " nao tem " + falta;

    const float prioridade = 1;
    const VkDeviceQueueCreateInfo qc = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, familia, 1, &prioridade};
    VkDeviceCreateInfo dc = {};
    dc.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dc.pNext = &quero;
    dc.queueCreateInfoCount = 1;
    dc.pQueueCreateInfos = &qc;
    const char* troca = "VK_KHR_swapchain";
    dc.enabledExtensionCount = mostrar ? 1 : 0;
    dc.ppEnabledExtensionNames = &troca;
    r = CreateDevice(fisica, &dc, nullptr, &d);
    if (r != VK_SUCCESS) return std::string("a placa ") + dados.deviceName + " nao abriu (" + std::to_string(r) + ")";
    std::string sem;
#define X(nome) \
    nome = reinterpret_cast<PFN_vk##nome>(GetDeviceProcAddr(d, "vk" #nome)); \
    if (!nome) sem = "faltou uma funcao no Vulkan: vk" #nome;
    ARC_VK_DEVICE(X)
    if (mostrar) {
        ARC_VK_TELA_DEVICE(X)
    }
#undef X
    if (!sem.empty()) {
        d = VK_NULL_HANDLE;  // sem as funções nem dá para fechar direito
        return sem;
    }
    GetDeviceQueue(d, familia, 0, &fila);
    return "";
}

namespace {
template <class R, class... A>
R VKAPI_CALL nada(A...) {
    return R();
}
template <class R, class... A>
void por_nada(R(VKAPI_PTR*& f)(A...)) {
    f = &nada<R, A...>;
}
}  // namespace

void Placa::fingir(bool sim) {
    if (sim == !de_verdade_.empty()) return;
    size_t i = 0;
#define X(nome)                                                                              \
    if (sim) {                                                                               \
        de_verdade_.push_back(reinterpret_cast<PFN_vkVoidFunction>(nome));                   \
        por_nada(nome);                                                                      \
    } else {                                                                                 \
        nome = reinterpret_cast<PFN_vk##nome>(de_verdade_[i++]);                             \
    }
    ARC_VK_COMANDOS(X)
#undef X
    if (!sim) de_verdade_.clear();
}

bool Placa::aceita(VkFormat f, VkFormatFeatureFlags uso) const {
    VkFormatProperties p = {};
    GetPhysicalDeviceFormatProperties(fisica, f, &p);
    return (p.optimalTilingFeatures & uso) == uso;
}

Placa::Guardado Placa::guardar(const VkMemoryRequirements& r, VkMemoryPropertyFlags quer, VkMemoryPropertyFlags prefere, bool de_imagem) {
    const bool enxergar = quer & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
    const VkDeviceSize tamanho = r.size > kBloco / 4 ? r.size : kBloco;
    VkDeviceMemory nova = VK_NULL_HANDLE;
    uint32_t qual = 0;
    // O tipo preferido pode não existir, ou ser pequeno e já estar cheio; aí vale o próximo que serve.
    for (const VkMemoryPropertyFlags p : {quer | prefere, quer}) {
        for (uint32_t tipo = 0; tipo < memorias_.memoryTypeCount && !nova; ++tipo) {
            if (!(r.memoryTypeBits >> tipo & 1) || (memorias_.memoryTypes[tipo].propertyFlags & p) != p) continue;
            for (auto a = blocos_.begin(); a != blocos_.end(); ++a) {
                if ((enxergar && !a->aberta) || a->tipo != tipo || a->de_imagem != de_imagem) continue;
                const uint64_t em = a->vagas.pegar(r.size, r.alignment);
                if (em != ~0ull) return {a, em, r.size};
            }
            const VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, tamanho, tipo};
            const auto antes = std::chrono::steady_clock::now();
            const VkResult deu = AllocateMemory(d, &ai, nullptr, &nova);
            blocos_pedidos.fetch_add(1, std::memory_order_relaxed);
            us_dos_blocos.fetch_add(static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - antes).count()), std::memory_order_relaxed);
            if (deu == VK_SUCCESS) {
                qual = tipo;
                break;
            }
            nova = VK_NULL_HANDLE;
            if (deu != VK_ERROR_OUT_OF_HOST_MEMORY && deu != VK_ERROR_OUT_OF_DEVICE_MEMORY) exigir(deu, "vkAllocateMemory");
        }
    }
    if (!nova) throw std::bad_alloc();
    usada += static_cast<size_t>(tamanho);
    blocos_.push_back({nova, tamanho, Vagas(tamanho), qual, de_imagem, nullptr});
    const auto b = std::prev(blocos_.end());
    if (enxergar) {
        void* p = nullptr;
        exigir(MapMemory(d, nova, 0, VK_WHOLE_SIZE, 0, &p), "vkMapMemory");
        b->aberta = static_cast<uint8_t*>(p);
    }
    return {b, b->vagas.pegar(r.size, 1), r.size};
}

void Placa::devolver(const Guardado& g) {
    g.bloco->vagas.devolver(g.em, g.tamanho);
    // Um bloco vazio do tamanho comum fica para o próximo; os grandes, feitos para um só, vão embora.
    if (g.bloco->vagas.livre() != g.bloco->tamanho || g.bloco->tamanho == kBloco) return;
    FreeMemory(d, g.bloco->memoria, nullptr);
    usada -= static_cast<size_t>(g.bloco->tamanho);
    blocos_.erase(g.bloco);
}

Buffer Placa::buffer(VkDeviceSize tamanho, VkBufferUsageFlags uso, Onde onde) {
    Buffer b;
    b.tamanho = tamanho;
    const VkBufferCreateInfo bc = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, tamanho, uso, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
    exigir(CreateBuffer(d, &bc, nullptr, &b.b), "vkCreateBuffer");
    try {
        VkMemoryRequirements r = {};
        GetBufferMemoryRequirements(d, b.b, &r);
        const VkMemoryPropertyFlags visivel = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        const VkMemoryPropertyFlags na_placa = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, guardada = VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
        const Guardado m = guardar(r, onde == Onde::kNaPlaca ? na_placa : visivel, onde == Onde::kLer ? guardada : onde == Onde::kEscreverSempre ? na_placa : 0, false);
        buffers_.emplace(b.b, m);
        exigir(BindBufferMemory(d, b.b, m.bloco->memoria, m.em), "vkBindBufferMemory");
        if (m.bloco->aberta) b.memoria = m.bloco->aberta + m.em;
    } catch (...) {
        soltar(b);
        throw;
    }
    return b;
}

VkImage Placa::imagem(const VkImageCreateInfo& info) {
    VkImage i = VK_NULL_HANDLE;
    exigir(CreateImage(d, &info, nullptr, &i), "vkCreateImage");
    try {
        VkMemoryRequirements r = {};
        GetImageMemoryRequirements(d, i, &r);
        const Guardado m = guardar(r, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, true);
        imagens_.emplace(i, m);
        exigir(BindImageMemory(d, i, m.bloco->memoria, m.em), "vkBindImageMemory");
    } catch (...) {
        soltar(i);
        throw;
    }
    return i;
}

void Placa::soltar(VkImage i) {
    if (!i) return;
    DestroyImage(d, i, nullptr);
    const auto m = imagens_.find(i);
    if (m == imagens_.end()) return;
    devolver(m->second);
    imagens_.erase(m);
}

void Placa::soltar(const Buffer& b) {
    if (!b.b) return;
    DestroyBuffer(d, b.b, nullptr);
    const auto m = buffers_.find(b.b);
    if (m == buffers_.end()) return;
    devolver(m->second);
    buffers_.erase(m);
}

}  // namespace arc
