#include "queda.h"

#include <windows.h>

#include <atomic>
#include <cstdio>
#include <cstring>

#include "arquivos.h"

namespace arc {
namespace {

// Escreve direto, sem registrar(): o erro pode ter acontecido lá dentro.
LONG CALLBACK anotar_queda(EXCEPTION_POINTERS* e) {
    static std::atomic<int> anotadas{0};
    const DWORD codigo = e->ExceptionRecord->ExceptionCode;
    const bool grave = codigo == EXCEPTION_ACCESS_VIOLATION || codigo == EXCEPTION_STACK_OVERFLOW ||
                       codigo == EXCEPTION_ILLEGAL_INSTRUCTION || codigo == EXCEPTION_PRIV_INSTRUCTION ||
                       codigo == EXCEPTION_INT_DIVIDE_BY_ZERO;
    const void* onde = e->ExceptionRecord->ExceptionAddress;
    // Alguns programas provocam um erro de propósito e tratam. Repetido no mesmo lugar, basta uma linha.
    static std::atomic<const void*> ultimo{nullptr};
    if (!grave || ultimo.exchange(onde) == onde || anotadas.fetch_add(1) >= 30) return EXCEPTION_CONTINUE_SEARCH;
    HMODULE dono = nullptr;
    static char nome[512], linha[700];  // fora da pilha, que pode ser justamente o que acabou
    nome[0] = 0;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCWSTR>(onde), &dono)) {
        const DWORD n = GetModuleFileNameA(dono, nome, sizeof nome);
        nome[n < sizeof nome ? n : 0] = 0;
    }
    if (std::strstr(nome, "arcspot_motor.dll")) gravar_opcao(L"motor", L"ligado", 0);  // na próxima vez, o caminho de sempre
    const int n = std::snprintf(linha, sizeof linha, "QUEDA: codigo %08lx em %s +%#lx\r\n", static_cast<unsigned long>(codigo),
                                nome[0] ? nome : "lugar desconhecido",
                                static_cast<unsigned long>(reinterpret_cast<UINT_PTR>(onde) - reinterpret_cast<UINT_PTR>(dono)));
    const HANDLE h = CreateFileW((pasta_arcspot() + L"camada.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD foi = 0;
        WriteFile(h, linha, static_cast<DWORD>(n > 0 ? n : 0), &foi, nullptr);
        CloseHandle(h);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void vigiar_quedas() { AddVectoredExceptionHandler(0, &anotar_queda); }

}  // namespace arc
