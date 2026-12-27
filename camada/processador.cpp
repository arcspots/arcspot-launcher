#include "processador.h"

#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "arquivos.h"
#include "quadro.h"

namespace arc {

namespace {

constexpr double kCheia = 90;  // % do tempo; acima disso, a thread quase não parou
constexpr size_t kThreadsNoRelatorio = 12, kProgramasNoRelatorio = 6;

unsigned long long inteiro(const FILETIME& f) { return static_cast<unsigned long long>(f.dwHighDateTime) << 32 | f.dwLowDateTime; }
double em_ms(const FILETIME& f) { return static_cast<double>(inteiro(f)) / 10000; }  // de 100 em 100 ns

template <class F>
F funcao_de(const wchar_t* dll, const char* nome) {
    const HMODULE m = GetModuleHandleW(dll);
    F f = nullptr;
    if (!m) return f;
    const auto achada = GetProcAddress(m, nome);
    static_assert(sizeof f == sizeof achada, "ponteiros de função têm o mesmo tamanho");
    std::memcpy(&f, &achada, sizeof f);
    return f;
}

// O nome que o programa deu à thread (Windows 10 em diante) e o arquivo onde ela começou.
std::string nome_da_thread(HANDLE t) {
    using Descricao = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    using Consulta = LONG(WINAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto descricao = funcao_de<Descricao>(L"kernel32.dll", "GetThreadDescription");
    static const auto consulta = funcao_de<Consulta>(L"ntdll.dll", "NtQueryInformationThread");
    std::string nome, arquivo;
    PWSTR texto = nullptr;
    if (descricao && SUCCEEDED(descricao(t, &texto)) && texto) {
        nome = estreito(texto);
        LocalFree(texto);
    }
    void* comeco = nullptr;
    HMODULE m = nullptr;
    wchar_t caminho[MAX_PATH] = {};
    constexpr int kOndeComecou = 9;  // ThreadQuerySetWin32StartAddress
    if (consulta && consulta(t, kOndeComecou, &comeco, sizeof comeco, nullptr) >= 0 && comeco &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(comeco), &m) &&
        GetModuleFileNameW(m, caminho, MAX_PATH - 1)) {
        const std::wstring todo = caminho;
        arquivo = estreito(todo.substr(todo.find_last_of(L'\\') + 1));  // sem a barra, vale o texto todo
    }
    if (nome.empty()) return arquivo.empty() ? "sem nome" : arquivo;
    return arquivo.empty() ? nome : nome + " (" + arquivo + ")";
}

struct Linha {
    DWORD numero;
    double ms;
    std::string nome;
};
// Quanto cada um trabalhou entre as fotos, do que mais trabalhou para o que menos. Quem nasceu no meio conta do zero.
std::vector<Linha> diferenca(const std::map<Dono, Trabalho>& antes, const std::map<Dono, Trabalho>& depois) {
    std::vector<Linha> linhas;
    for (const auto& [dono, t] : depois) {
        const auto achou = antes.find(dono);
        linhas.push_back({dono.first, t.ms - (achou == antes.end() ? 0 : achou->second.ms), t.nome});
    }
    std::stable_sort(linhas.begin(), linhas.end(), [](const Linha& a, const Linha& b) { return a.ms > b.ms; });
    return linhas;
}

}  // namespace

FotoDoProcessador fotografar_processador() {
    FotoDoProcessador f;
    f.quando_ms = agora_ms();
    f.thread_do_quadro = GetCurrentThreadId();
    FILETIME nasceu, morreu, nucleo, programa, livre;
    if (GetSystemTimes(&livre, &nucleo, &programa)) {
        f.livre_ms = em_ms(livre);
        f.total_ms = em_ms(nucleo) + em_ms(programa);  // o tempo do núcleo do Windows já inclui o livre
    }
    if (GetProcessTimes(GetCurrentProcess(), &nasceu, &morreu, &nucleo, &programa)) f.jogo_ms = em_ms(nucleo) + em_ms(programa);

    const DWORD jogo = GetCurrentProcessId();
    const HANDLE lista = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD | TH32CS_SNAPPROCESS, 0);
    if (lista == INVALID_HANDLE_VALUE) return f;
    THREADENTRY32 t = {};
    t.dwSize = sizeof t;
    for (BOOL tem = Thread32First(lista, &t); tem; tem = Thread32Next(lista, &t)) {
        if (t.th32OwnerProcessID != jogo) continue;
        const HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, t.th32ThreadID);
        if (!h) continue;
        if (GetThreadTimes(h, &nasceu, &morreu, &nucleo, &programa)) {
            f.threads[{t.th32ThreadID, inteiro(nasceu)}] = {em_ms(nucleo) + em_ms(programa), nome_da_thread(h)};
        }
        CloseHandle(h);
    }
    PROCESSENTRY32W p = {};
    p.dwSize = sizeof p;
    for (BOOL tem = Process32FirstW(lista, &p); tem; tem = Process32NextW(lista, &p)) {
        if (p.th32ProcessID == jogo || p.th32ProcessID == 0) continue;  // o zero é o tempo livre
        const HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.th32ProcessID);
        if (!h) continue;
        if (GetProcessTimes(h, &nasceu, &morreu, &nucleo, &programa)) {
            f.programas[{p.th32ProcessID, inteiro(nasceu)}] = {em_ms(nucleo) + em_ms(programa), estreito(p.szExeFile)};
        }
        CloseHandle(h);
    }
    CloseHandle(lista);
    return f;
}

UsoDoProcessador comparar(const FotoDoProcessador& antes, const FotoDoProcessador& depois) {
    const double durou = depois.quando_ms - antes.quando_ms, total = depois.total_ms - antes.total_ms;
    if (durou <= 0 || total <= 0) return {};
    const auto do_total = [&](double ms) { return std::clamp(100 * ms / total, 0.0, 100.0); };
    const auto de_um_nucleo = [&](double ms) { return std::clamp(100 * ms / durou, 0.0, 100.0); };

    const double ocupado = do_total(total - (depois.livre_ms - antes.livre_ms)), jogo = do_total(depois.jogo_ms - antes.jogo_ms);
    const double outros = std::max(0.0, ocupado - jogo);
    const std::vector<Linha> threads = diferenca(antes.threads, depois.threads);
    const auto desenha = std::find_if(threads.begin(), threads.end(), [&](const Linha& l) { return l.numero == depois.thread_do_quadro; });

    UsoDoProcessador uso;
    uso.resumo = formatar("processador: %.0f%% ocupado (jogo %.0f%%, outros programas %.0f%%)", ocupado, jogo, outros);
    std::string& r = uso.relatorio;
    r = formatar("Processador durante %.1f s de medicao\r\n\r\n", durou / 1000);
    r += formatar("Ocupado: %.0f%% de todos os nucleos\r\n  o jogo: %.0f%%\r\n  outros programas e o Windows: %.0f%%\r\n\r\n", ocupado, jogo, outros);
    if (desenha != threads.end()) {
        const double usou = de_um_nucleo(desenha->ms);
        uso.resumo += formatar("; a thread que desenha trabalhou %.0f%% do tempo", usou);
        r += formatar("A thread que desenha trabalhou %.0f%% do tempo.\r\n", usou);
        r += usou >= kCheia ? "Ela quase nao parou: o que segura o FPS e o trabalho dela, num nucleo so.\r\n\r\n"
                            : "No resto ela esperou: a placa de video, outra thread do jogo ou um nucleo livre.\r\n\r\n";
    }
    r += "Threads do jogo, em % de um nucleo:\r\n";
    for (size_t i = 0; i < std::min(threads.size(), kThreadsNoRelatorio); ++i) {
        const Linha& l = threads[i];
        r += formatar("  %5.1f%%  %s%s\r\n", de_um_nucleo(l.ms), l.nome.c_str(), l.numero == depois.thread_do_quadro ? "  <- a que desenha" : "");
    }
    // Um navegador, por exemplo, são vários processos com o mesmo nome.
    std::map<std::string, double> por_nome;
    for (const Linha& l : diferenca(antes.programas, depois.programas)) por_nome[l.nome] += l.ms;
    std::vector<std::pair<double, std::string>> programas;
    for (const auto& [nome, ms] : por_nome) programas.push_back({ms, nome});
    std::sort(programas.rbegin(), programas.rend());
    r += "\r\nOutros programas, em % de todos os nucleos:\r\n";
    for (size_t i = 0; i < std::min(programas.size(), kProgramasNoRelatorio); ++i) {
        r += formatar("  %5.1f%%  %s\r\n", do_total(programas[i].first), programas[i].second.c_str());
    }
    r += "Os que o Windows protege nao aparecem na lista, mas entram na conta de cima.\r\n";
    return uso;
}

}  // namespace arc
