#include "capa.h"

#include <cstring>
#include <mutex>
#include <vector>

namespace arc {

void** fazer_tabela(int total, const std::vector<Nossa>& nossas, std::atomic<uint32_t>* contar) {
    static_assert(sizeof(std::atomic<uint32_t>) == 4, "a ponte soma direto na memoria");
    static const BYTE kSomar[] = {0xF0, 0xFF, 0x05};  // lock inc dword [...]   conta, mesmo com várias threads
    static const BYTE kPonte[] = {
        0x8B, 0x44, 0x24, 0x04,  // mov eax, [esp+4]   a capa
        0x8B, 0x40, 0x04,        // mov eax, [eax+4]   o verdadeiro
        0x89, 0x44, 0x24, 0x04,  // mov [esp+4], eax   troca um pelo outro
        0x8B, 0x08,              // mov ecx, [eax]     a tabela dele
        0xFF, 0xA1,              // jmp [ecx+...]      a mesma função, nele
    };
    constexpr size_t kPasso = 32;
    static_assert(sizeof kSomar + 4 + sizeof kPonte + 4 <= kPasso, "cabe no espaco de cada ponte");
    const size_t tamanho = static_cast<size_t>(total) * kPasso;
    BYTE* codigo = static_cast<BYTE*>(VirtualAlloc(nullptr, tamanho, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!codigo) return nullptr;
    void** tabela = new void*[static_cast<size_t>(total)];
    for (int i = 0; i < total; ++i) {
        BYTE* ponte = codigo + static_cast<size_t>(i) * kPasso;
        tabela[i] = ponte;
        if (contar) {
            const auto onde = static_cast<DWORD>(reinterpret_cast<UINT_PTR>(&contar[i]));
            std::memcpy(ponte, kSomar, sizeof kSomar);
            std::memcpy(ponte + sizeof kSomar, &onde, sizeof onde);
            ponte += sizeof kSomar + sizeof onde;
        }
        const DWORD distancia = static_cast<DWORD>(i) * 4;
        std::memcpy(ponte, kPonte, sizeof kPonte);
        std::memcpy(ponte + sizeof kPonte, &distancia, sizeof distancia);
    }
    DWORD antes = 0;
    if (!VirtualProtect(codigo, tamanho, PAGE_EXECUTE_READ, &antes)) return nullptr;
    FlushInstructionCache(GetCurrentProcess(), codigo, tamanho);
    for (const Nossa& n : nossas) tabela[n.posicao] = n.funcao;
    return tabela;
}

namespace {

std::mutex& trava_das_capas() {
    static std::mutex trava;
    return trava;
}

// As capas nunca são apagadas, de propósito: são 12 bytes, e há jogo que solta um objeto e
// continua usando o endereço. A contagem de referências é a do verdadeiro, pelas pontes.
std::vector<Capa*>& capas() {
    static std::vector<Capa*>& lista = *new std::vector<Capa*>;
    return lista;
}

}  // namespace

void trocar_tabelas(void** base, void** nova) {
    const std::lock_guard<std::mutex> guarda(trava_das_capas());
    for (Capa* c : capas()) {
        if (c->base != base) continue;
        // Outras threads do jogo podem estar lendo este endereço agora mesmo.
        InterlockedExchangePointer(reinterpret_cast<void* volatile*>(&c->tabela), nova ? nova : base);
    }
}

void* vestir(void* verdadeiro, void** tabela) {
    if (!verdadeiro || !tabela) return verdadeiro;
    const std::lock_guard<std::mutex> guarda(trava_das_capas());
    for (Capa* c : capas()) {
        // Confere a tabela também: o Windows reaproveita endereços, e um device pode nascer onde
        // antes havia outro tipo de objeto.
        if (c->verdadeiro == verdadeiro && c->base == tabela) return c;
    }
    capas().push_back(new Capa{tabela, verdadeiro, tabela});
    return capas().back();
}

}  // namespace arc
