// Windows de mentira, só com o que a camada usa, para testar no Linux em 32 bits.
// O que o teste controla fica em `g_falso`.
#pragma once
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------- tipos

typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef unsigned int UINT;
typedef int INT;
typedef unsigned long long UINT64;
typedef long LONG;
typedef int BOOL;
typedef int32_t HRESULT;
typedef uintptr_t UINT_PTR;
typedef void *HANDLE, *HMODULE, *HINSTANCE, *HWND, *LPVOID, *FARPROC;
typedef const wchar_t* LPCWSTR;
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct RGNDATA;
struct GUID { uint32_t a; uint16_t b, c; uint8_t d[8]; };
typedef const GUID& REFIID;
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
union LARGE_INTEGER { long long QuadPart; };
struct FILETIME { DWORD dwLowDateTime, dwHighDateTime; };
typedef unsigned long ULONG;
typedef wchar_t* PWSTR;
#define MAX_PATH 260

#define WINAPI
#define CALLBACK
#define STDMETHODCALLTYPE
#define __declspec(x) __attribute__((visibility("default")))
#define TRUE 1
#define FALSE 0
#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define SUCCEEDED(h) ((HRESULT)(h) >= 0)
#define FAILED(h) ((HRESULT)(h) < 0)
#define _stricmp strcasecmp

#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INVALID_FILE_ATTRIBUTES (~0ul)
#define FILE_APPEND_DATA 4ul
#define GENERIC_READ 0x80000000ul
#define GENERIC_WRITE 0x40000000ul
enum {
    FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, CREATE_ALWAYS = 2, OPEN_EXISTING = 3, OPEN_ALWAYS = 4,
    FILE_ATTRIBUTE_NORMAL = 128, CP_UTF8 = 65001, DLL_PROCESS_ATTACH = 1,
    PAGE_READWRITE = 4, PAGE_EXECUTE_READ = 0x20, PAGE_EXECUTE_READWRITE = 0x40, MEM_COMMIT = 0x1000, MEM_RESERVE = 0x2000,
    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT = 2, GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS = 4,
    VK_F1 = 0x70, VK_F4 = 0x73, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F12 = 0x7B
};

// ---------------------------------------------------------------- o que o teste controla

struct Falso {
    std::string pasta = "/tmp/arcspot_teste";  // onde "mora" o GTAIV.exe
    double relogio_ms = 1000;
    std::map<int, bool> teclas;
    bool jogo_na_frente = true;
    bool sem_memoria = false;
    bool com_9on12 = false;
    std::wstring quem_desenha = L"C:\\Windows\\SysWOW64\\d3d9.dll";
    HMODULE exe = nullptr;
    std::map<std::wstring, std::wstring> ini;  // "secao/nome" -> valor
    int gravacoes_no_ini = 0;
    void* dll_do_motor = nullptr;  // o Direct3DCreate9 da arcspot_motor.dll, se ela existe
    int dlls_abertas = 0;
    DWORD thread = 4000;  // a thread que está "rodando" agora
    // Quem o Windows diz que trabalhou, em ms desde que nasceu. O jogo é o programa 42.
    struct Quem { DWORD numero; const wchar_t* nome; double ms; double nasceu = 0; bool protegido = false; };
    std::vector<Quem> threads, programas;
    double livre_ms = 0, total_ms = 0, jogo_ms = 0;
};
inline Falso g_falso;

// ---------------------------------------------------------------- arquivos

inline std::string caminho_linux(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c == L'\\' ? '/' : static_cast<char>(c);
    return s;
}
inline BOOL CreateDirectoryW(LPCWSTR p, void*) { return mkdir(caminho_linux(p).c_str(), 0755) == 0; }
inline HANDLE CreateFileW(LPCWSTR p, DWORD acesso, DWORD, void*, DWORD modo, DWORD, void*) {
    const char* como = modo == OPEN_EXISTING ? "rb" : acesso == FILE_APPEND_DATA ? "ab" : "wb";
    FILE* f = fopen(caminho_linux(p).c_str(), como);
    return f ? static_cast<HANDLE>(f) : INVALID_HANDLE_VALUE;
}
inline bool g_disco_cheio = false;
inline BOOL WriteFile(HANDLE h, const void* dados, DWORD n, DWORD* foi, void*) {
    *foi = g_disco_cheio ? 0 : fwrite(dados, 1, n, static_cast<FILE*>(h));
    return *foi == n;
}
inline BOOL ReadFile(HANDLE h, void* dados, DWORD n, DWORD* foi, void*) {
    *foi = fread(dados, 1, n, static_cast<FILE*>(h));
    return TRUE;
}
inline BOOL CloseHandle(HANDLE h) { return fclose(static_cast<FILE*>(h)) == 0; }
#define MOVEFILE_REPLACE_EXISTING 1ul
#define MOVEFILE_WRITE_THROUGH 8ul
inline bool g_nega_troca_de_arquivo = false;
inline BOOL MoveFileExW(LPCWSTR de, LPCWSTR para, DWORD) {
    return !g_nega_troca_de_arquivo && rename(caminho_linux(de).c_str(), caminho_linux(para).c_str()) == 0;
}
inline BOOL DeleteFileW(LPCWSTR p) { return unlink(caminho_linux(p).c_str()) == 0; }
inline DWORD GetFileAttributesW(LPCWSTR p) {
    struct stat s;
    return stat(caminho_linux(p).c_str(), &s) == 0 ? 0 : INVALID_FILE_ATTRIBUTES;
}
inline DWORD GetPrivateProfileStringW(LPCWSTR secao, LPCWSTR nome, LPCWSTR padrao, wchar_t* saida, DWORD n, LPCWSTR) {
    const auto achou = g_falso.ini.find(std::wstring(secao) + L"/" + nome);
    const std::wstring v = achou == g_falso.ini.end() ? padrao : achou->second;
    wcsncpy(saida, v.c_str(), n);
    return v.size();
}
inline BOOL WritePrivateProfileStringW(LPCWSTR secao, LPCWSTR nome, LPCWSTR valor, LPCWSTR) {
    g_falso.ini[std::wstring(secao) + L"/" + nome] = valor;
    ++g_falso.gravacoes_no_ini;
    return TRUE;
}
inline int WideCharToMultiByte(UINT, DWORD, LPCWSTR w, int n, char* saida, int maximo, void*, void*) {
    if (saida) for (int i = 0; i < n && i < maximo; ++i) saida[i] = static_cast<char>(w[i]);
    return n;
}

// ---------------------------------------------------------------- tempo e teclado

inline void GetLocalTime(SYSTEMTIME* s) {
    *s = {2026, 12, 4, 17, 2, 30, static_cast<WORD>(static_cast<long>(g_falso.relogio_ms / 1000) % 60), 0};
}
inline BOOL QueryPerformanceFrequency(LARGE_INTEGER* f) { f->QuadPart = 10000000; return TRUE; }
inline BOOL QueryPerformanceCounter(LARGE_INTEGER* t) {
    g_falso.relogio_ms += 0.001;
    t->QuadPart = static_cast<long long>(g_falso.relogio_ms * 10000);
    return TRUE;
}
inline short GetAsyncKeyState(int k) { return g_falso.teclas[k] ? static_cast<short>(0x8000) : 0; }
inline HWND GetForegroundWindow() { return reinterpret_cast<HWND>(1); }
inline DWORD GetCurrentProcessId() { return 42; }
inline DWORD GetCurrentThreadId() { return g_falso.thread; }
inline DWORD GetWindowThreadProcessId(HWND, DWORD* dono) { *dono = g_falso.jogo_na_frente ? 42 : 13; return 1; }

// ---------------------------------------------------------------- relógios do processador

#define THREAD_QUERY_INFORMATION 0x40ul
#define PROCESS_QUERY_LIMITED_INFORMATION 0x1000ul
inline FILETIME tempo_falso(double ms) {
    const unsigned long long v = static_cast<unsigned long long>(ms * 10000);
    return {static_cast<DWORD>(v), static_cast<DWORD>(v >> 32)};
}
inline BOOL GetSystemTimes(FILETIME* livre, FILETIME* nucleo, FILETIME* programa) {
    *livre = *nucleo = tempo_falso(g_falso.livre_ms);  // o do núcleo inclui o livre
    *programa = tempo_falso(g_falso.total_ms - g_falso.livre_ms);
    return TRUE;
}
inline BOOL tempos_de(const Falso::Quem& q, FILETIME* nasceu, FILETIME* nucleo, FILETIME* programa) {
    *nasceu = tempo_falso(q.nasceu);
    *nucleo = tempo_falso(q.ms / 4);
    *programa = tempo_falso(q.ms - q.ms / 4);
    return TRUE;
}
// O "handle" é um arquivo vazio com o endereço de quem ele abriu, para o CloseHandle daqui servir.
inline std::map<HANDLE, const Falso::Quem*> g_abertos;
inline HANDLE abrir_falso(const std::vector<Falso::Quem>& lista, DWORD numero) {
    for (const Falso::Quem& q : lista) {
        if (q.numero != numero || q.protegido) continue;
        const HANDLE h = fopen("/dev/null", "rb");
        g_abertos[h] = &q;
        return h;
    }
    return nullptr;
}
inline HANDLE OpenThread(DWORD, BOOL, DWORD n) { return abrir_falso(g_falso.threads, n); }
inline HANDLE OpenProcess(DWORD, BOOL, DWORD n) { return abrir_falso(g_falso.programas, n); }
inline BOOL GetThreadTimes(HANDLE h, FILETIME* nasceu, FILETIME*, FILETIME* nucleo, FILETIME* programa) {
    return tempos_de(*g_abertos.at(h), nasceu, nucleo, programa);
}
inline BOOL GetProcessTimes(HANDLE h, FILETIME* nasceu, FILETIME*, FILETIME* nucleo, FILETIME* programa) {
    if (h == INVALID_HANDLE_VALUE) return tempos_de({42, L"", g_falso.jogo_ms}, nasceu, nucleo, programa);
    return tempos_de(*g_abertos.at(h), nasceu, nucleo, programa);
}
inline HRESULT WINAPI descricao_falsa(HANDLE h, PWSTR* texto) {
    *texto = wcsdup(g_abertos.at(h)->nome);
    return S_OK;
}
inline void* LocalFree(void* p) { free(p); return nullptr; }

// ---------------------------------------------------------------- memória

inline BOOL VirtualProtect(void* p, size_t n, DWORD modo, DWORD* antes) {
    *antes = PAGE_READWRITE;
    const uintptr_t pagina = sysconf(_SC_PAGESIZE), a = reinterpret_cast<uintptr_t>(p) & ~(pagina - 1);
    const int prot = modo == PAGE_EXECUTE_READ ? PROT_READ | PROT_EXEC
                     : modo == PAGE_READWRITE  ? PROT_READ | PROT_WRITE
                                               : PROT_READ | PROT_WRITE | PROT_EXEC;
    return mprotect(reinterpret_cast<void*>(a), reinterpret_cast<uintptr_t>(p) + n - a, prot) == 0;
}
inline void* VirtualAlloc(void*, size_t n, DWORD, DWORD) {
    if (g_falso.sem_memoria) return nullptr;
    void* p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}
inline void* InterlockedExchangePointer(void* volatile* alvo, void* valor) {
    return __atomic_exchange_n(alvo, valor, __ATOMIC_SEQ_CST);
}
inline HANDLE GetCurrentProcess() { return INVALID_HANDLE_VALUE; }
inline BOOL FlushInstructionCache(HANDLE, const void*, size_t) { return TRUE; }

// ---------------------------------------------------------------- módulos

#define MODULO_QUE_DESENHA (reinterpret_cast<HMODULE>(7))
inline DWORD GetModuleFileNameW(HMODULE m, wchar_t* saida, DWORD n) {
    const std::wstring exe = std::wstring(g_falso.pasta.begin(), g_falso.pasta.end()) + L"\\GTAIV.exe";
    const std::wstring s = m == MODULO_QUE_DESENHA ? g_falso.quem_desenha : exe;
    wcsncpy(saida, s.c_str(), n);
    return s.size();
}
inline DWORD GetModuleFileNameA(HMODULE, char* saida, DWORD n) { return snprintf(saida, n, "C:\\jogo\\outro.dll"); }
inline BOOL GetModuleHandleExW(DWORD, LPCWSTR, HMODULE* m) { *m = MODULO_QUE_DESENHA; return TRUE; }
inline HMODULE GetModuleHandleW(LPCWSTR nome) {
    if (!nome) return g_falso.exe;
    if (!wcscmp(nome, L"kernel32.dll")) return reinterpret_cast<HMODULE>(9);
    return g_falso.com_9on12 && !wcscmp(nome, L"d3d9on12.dll") ? reinterpret_cast<HMODULE>(8) : nullptr;
}

#define DLL_DO_MOTOR (reinterpret_cast<HMODULE>(6))
inline HMODULE LoadLibraryW(LPCWSTR) { ++g_falso.dlls_abertas; return g_falso.dll_do_motor ? DLL_DO_MOTOR : nullptr; }
inline FARPROC GetProcAddress(HMODULE m, const char* nome) {
    if (m == DLL_DO_MOTOR) return !strcmp(nome, "Direct3DCreate9") ? reinterpret_cast<FARPROC>(g_falso.dll_do_motor) : nullptr;
    return !strcmp(nome, "GetThreadDescription") ? reinterpret_cast<FARPROC>(&descricao_falsa) : nullptr;
}

// ---------------------------------------------------------------- formato dos programas (PE de 32 bits)

#define IMAGE_DOS_SIGNATURE 0x5A4D
#define IMAGE_NT_SIGNATURE 0x00004550
#define IMAGE_DIRECTORY_ENTRY_IMPORT 1
#define IMAGE_SNAP_BY_ORDINAL(o) (((o) & 0x80000000u) != 0)
struct IMAGE_DOS_HEADER { WORD e_magic, meio[29]; LONG e_lfanew; };
struct IMAGE_DATA_DIRECTORY { DWORD VirtualAddress, Size; };
struct IMAGE_OPTIONAL_HEADER { BYTE antes[56]; DWORD SizeOfImage; BYTE meio[36]; IMAGE_DATA_DIRECTORY DataDirectory[16]; };
struct IMAGE_NT_HEADERS { DWORD Signature; BYTE arquivo[20]; IMAGE_OPTIONAL_HEADER OptionalHeader; };
struct IMAGE_IMPORT_DESCRIPTOR { DWORD OriginalFirstThunk, TimeDateStamp, ForwarderChain, Name, FirstThunk; };
struct IMAGE_THUNK_DATA { union { DWORD Function, Ordinal, AddressOfData; } u1; };
struct IMAGE_IMPORT_BY_NAME { WORD Hint; char Name[1]; };
static_assert(sizeof(void*) == 4, "compile com -m32: o GTA IV e de 32 bits");
static_assert(sizeof(IMAGE_DOS_HEADER) == 64 && sizeof(IMAGE_NT_HEADERS) == 248 && sizeof(IMAGE_IMPORT_DESCRIPTOR) == 20,
              "tem que bater com o formato real");

// ---------------------------------------------------------------- janelas

#define WS_POPUP 0x80000000u
#define MB_OK 0u
#define MB_ICONWARNING 0x30u
#define MB_TOPMOST 0x40000u
#define MB_SETFOREGROUND 0x10000u
inline HWND CreateWindowExW(DWORD, LPCWSTR, LPCWSTR, DWORD, int, int, int, int, HWND, void*, void*, void*) { return reinterpret_cast<HWND>(3); }
inline BOOL DestroyWindow(HWND) { return TRUE; }
inline int MessageBoxW(HWND, LPCWSTR, LPCWSTR, UINT) { return 1; }
inline BOOL TerminateProcess(HANDLE, UINT) { return TRUE; }

// ---------------------------------------------------------------- erros do programa

#define EXCEPTION_ACCESS_VIOLATION 0xC0000005u
#define EXCEPTION_ILLEGAL_INSTRUCTION 0xC000001Du
#define EXCEPTION_INT_DIVIDE_BY_ZERO 0xC0000094u
#define EXCEPTION_PRIV_INSTRUCTION 0xC0000096u
#define EXCEPTION_STACK_OVERFLOW 0xC00000FDu
#define EXCEPTION_CONTINUE_SEARCH 0
struct EXCEPTION_RECORD { DWORD ExceptionCode; void* ExceptionAddress; };
struct EXCEPTION_POINTERS { EXCEPTION_RECORD* ExceptionRecord; };
typedef LONG (*VigiaDeErros)(EXCEPTION_POINTERS*);
inline VigiaDeErros g_vigia_de_erros = nullptr;
inline void* AddVectoredExceptionHandler(DWORD, VigiaDeErros f) { g_vigia_de_erros = f; return &g_vigia_de_erros; }
