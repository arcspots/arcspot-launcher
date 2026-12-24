// Um GTAIV.exe de mentira, no formato real dos programas de 32 bits do Windows, montado na memória.
#pragma once
#include <initializer_list>

#include "placa_falsa.h"

extern "C" BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID);

struct ProgramaFalso {
    static constexpr size_t kTamanho = 0x3000;
    static constexpr DWORD kLista = 0x2000;  // onde o programa guarda os endereços que vai chamar
    BYTE* base;
    IMAGE_OPTIONAL_HEADER* cabecalho;
    DWORD livre = 0x400;

    ProgramaFalso() {
        base = static_cast<BYTE*>(mmap(nullptr, kTamanho, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
        auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        dos->e_magic = IMAGE_DOS_SIGNATURE;
        dos->e_lfanew = 0x80;
        auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + 0x80);
        nt->Signature = IMAGE_NT_SIGNATURE;
        cabecalho = &nt->OptionalHeader;
        cabecalho->SizeOfImage = kTamanho;
    }
    DWORD por(const void* dados, size_t n) {
        const DWORD onde = livre;
        memcpy(base + onde, dados, n);
        livre = (livre + n + 15) & ~15u;
        EXIGE(livre < 0x1000);
        return onde;
    }
    DWORD texto(const char* s) { return por(s, strlen(s) + 1); }
    void** lista(int i) { return reinterpret_cast<void**>(base + kLista) + i; }

    // Faz o programa usar estas funções da d3d9.dll. A posição 0 é uma pedida por número, que não é nossa.
    void importar(std::initializer_list<std::pair<const char*, void*>> funcoes, const char* dll = "D3D9.dll") {
        std::vector<DWORD> nomes{0x80000005u};
        *lista(0) = reinterpret_cast<void*>(0x1234);
        int i = 1;
        for (auto [nome, funcao] : funcoes) {
            char t[64] = {};
            strcpy(t + 2, nome);  // dois bytes de "dica" e o nome
            nomes.push_back(por(t, sizeof t));
            *lista(i++) = funcao;
        }
        nomes.push_back(0);
        const DWORD vazio = 0;
        IMAGE_IMPORT_DESCRIPTOR d[3] = {};
        d[0] = {por(&vazio, 4), 0, 0, texto("KERNEL32.dll"), por(&vazio, 4)};
        d[1] = {por(nomes.data(), nomes.size() * 4), 0, 0, texto(dll), kLista};
        cabecalho->DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = por(d, sizeof d);
    }
    void abrir() {  // o Windows deixa a lista só para leitura, e depois carrega a nossa DLL
        EXIGE(mprotect(base, kTamanho, PROT_READ) == 0);
        g_falso.exe = base;
        DllMain(nullptr, DLL_PROCESS_ATTACH, nullptr);
    }
};

// A d3d9.dll que já estava no caminho, como a do FusionFix.
inline int g_pelo_outro_mod = 0;
inline IDirect3D9* WINAPI create9_do_outro_mod(UINT versao) {
    EXIGE(versao == 32);
    ++g_pelo_outro_mod;
    return &g_d3d;
}
inline HRESULT WINAPI create9ex_do_outro_mod(UINT, IDirect3D9Ex** saida) {
    *saida = &g_d3d;
    return D3D_OK;
}
