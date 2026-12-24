// Por onde a camada entra no jogo.
//
// É um plugin (.asi, que é uma DLL com outro nome) e quem carrega é o FusionFix, então nenhum
// arquivo do jogo nem de outro mod é trocado. Ao abrir, achamos na memória do jogo o endereço que
// ele usa para pedir o Direct3D e colocamos o nosso no lugar.
#include <windows.h>
#include <d3d9.h>

#include <cstring>

#include "arquivos.h"
#include "direct3d.h"
#include "queda.h"
#include "versao.h"

// O launcher procura estes dois textos no arquivo: o primeiro para nunca apagar o que não é
// nosso, o segundo para dizer qual versão está dentro do jogo.
extern "C" __declspec(dllexport) const char arcspot_marca[] = "ARCSPOT-CAMADA-D3D9";
extern "C" __declspec(dllexport) const char arcspot_versao[] = "ARCSPOT-VERSAO=" ARCSPOT_VERSAO;

namespace arc {
namespace {

bool escrever(void* onde, const void* valor, size_t tamanho) {
    DWORD antes = 0;
    if (!VirtualProtect(onde, tamanho, PAGE_EXECUTE_READWRITE, &antes)) return false;
    std::memcpy(onde, valor, tamanho);
    VirtualProtect(onde, tamanho, antes, &antes);
    return true;
}

// Um programa ou DLL já aberto na memória, no formato que o Windows usa (PE).
struct Modulo {
    BYTE* base = nullptr;
    const IMAGE_OPTIONAL_HEADER* cab = nullptr;

    explicit Modulo(HMODULE h) {
        if (!h) return;
        BYTE* b = reinterpret_cast<BYTE*>(h);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(b);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(b + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE) return;
        base = b;
        cab = &nt->OptionalHeader;
    }
    // Endereço a partir de uma posição no arquivo; nulo se ela for zero ou cair fora dele.
    template <class T>
    T* em(DWORD posicao) const {
        return base && posicao && posicao < cab->SizeOfImage ? reinterpret_cast<T*>(base + posicao) : nullptr;
    }
    template <class T>
    T* pasta(int qual) const {
        return base ? em<T>(cab->DataDirectory[qual].VirtualAddress) : nullptr;
    }
};

// O lugar onde o jogo guardou o endereço de uma função da d3d9.dll, ou nulo se ele não a pede ao abrir.
void** porta_do_jogo(const char* funcao) {
    const Modulo jogo(GetModuleHandleW(nullptr));
    const auto* d = jogo.pasta<const IMAGE_IMPORT_DESCRIPTOR>(IMAGE_DIRECTORY_ENTRY_IMPORT);
    for (; d && d->Name; ++d) {
        const char* dll = jogo.em<const char>(d->Name);
        if (!dll || _stricmp(dll, "d3d9.dll") != 0) continue;
        const auto* nome = jogo.em<const IMAGE_THUNK_DATA>(d->OriginalFirstThunk);
        auto* endereco = jogo.em<IMAGE_THUNK_DATA>(d->FirstThunk);
        for (; nome && endereco && nome->u1.AddressOfData; ++nome, ++endereco) {
            if (IMAGE_SNAP_BY_ORDINAL(nome->u1.Ordinal)) continue;  // pedida por número, sem nome
            const auto* n = jogo.em<const IMAGE_IMPORT_BY_NAME>(static_cast<DWORD>(nome->u1.AddressOfData));
            if (n && std::strcmp(reinterpret_cast<const char*>(n->Name), funcao) == 0) {
                return reinterpret_cast<void**>(&endereco->u1.Function);
            }
        }
    }
    return nullptr;
}

template <class F>
bool entrar_em(const char* funcao, F nossa, F& guardada) {
    void** porta = porta_do_jogo(funcao);
    if (!porta || !*porta) return false;
    // Guarda antes de trocar. Se outro mod já entrou aqui, é ele que chamamos depois.
    guardada = reinterpret_cast<F>(*porta);
    const void* valor = reinterpret_cast<const void*>(nossa);
    const bool ok = escrever(porta, &valor, sizeof valor);
    registrar(formatar("entrada em %s: %s", funcao, ok ? "ok" : "ERRO"));
    return ok;
}

}  // namespace

void entrar_no_jogo() {
    const bool comum = entrar_em("Direct3DCreate9", &nosso_Create9, g_create9);
    const bool ex = entrar_em("Direct3DCreate9Ex", &nosso_Create9Ex, g_create9ex);
    if (!comum && !ex) registrar("ERRO: nao achei por onde entrar no Direct3D do jogo");
}

}  // namespace arc

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD motivo, LPVOID) {
    if (motivo == DLL_PROCESS_ATTACH) {
        arc::registrar("camada ARCSPOT " ARCSPOT_VERSAO " carregada");
        arc::vigiar_quedas();
        // O Windows já resolveu os pedidos do jogo quando os plugins são abertos, então dá para entrar
        // aqui mesmo. Aqui não se pode abrir outra DLL, e não abrimos.
        arc::entrar_no_jogo();
    }
    return TRUE;
}
