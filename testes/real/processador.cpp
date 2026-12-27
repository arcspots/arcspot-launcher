// Confere no Windows de verdade quem o F9 diz que usou o processador: uma thread que não para, outra que
// trabalha metade do tempo e outro programa que não para. O Wine não serve: ele não separa os outros programas.
//   cl /std:c++17 /utf-8 /EHsc /DNOMINMAX /DWIN32_LEAN_AND_MEAN testes\real\processador.cpp camada\processador.cpp camada\arquivos.cpp
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "../../camada/processador.h"
#include "../../camada/quadro.h"

double arc::agora_ms() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) * 1000 / static_cast<double>(f.QuadPart);
}

namespace {

void trabalhar(double ms) {
    const double ate = arc::agora_ms() + ms;
    while (arc::agora_ms() < ate) {
    }
}
DWORD WINAPI meio_a_meio(void*) {
    for (;;) {
        trabalhar(50);
        Sleep(50);
    }
}

// O número antes de " %  <nome>" no relatório; negativo se o nome não está lá.
double porcentagem(const std::string& r, const std::string& nome) {
    const size_t onde = r.find("%  " + nome);
    return onde == std::string::npos ? -1 : std::atof(r.c_str() + r.rfind('\n', onde) + 1);
}
bool confere(const char* o_que, double veio, double menor, double maior) {
    const bool ok = veio >= menor && veio <= maior;
    std::printf("%s: %.1f%% (entre %.0f e %.0f) %s\n", o_que, veio, menor, maior, ok ? "ok" : "FALHOU");
    return ok;
}

}  // namespace

int main(int quantos, char**) {
    if (quantos > 1) return trabalhar(60000), 0;  // o outro programa
    SYSTEM_INFO s;
    GetSystemInfo(&s);
    const double um_nucleo = 100.0 / s.dwNumberOfProcessors;

    char eu[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, eu, MAX_PATH - 1);
    std::string comando = "\"" + std::string(eu) + "\" ocupar";
    STARTUPINFOA como = {};
    como.cb = sizeof como;
    PROCESS_INFORMATION outro = {};
    if (!CreateProcessA(nullptr, comando.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &como, &outro)) return 2;
    CreateThread(nullptr, 0, meio_a_meio, nullptr, 0, nullptr);
    Sleep(500);

    const double t = arc::agora_ms();
    const arc::FotoDoProcessador antes = arc::fotografar_processador();
    const double levou = arc::agora_ms() - t;
    trabalhar(5000);
    const arc::UsoDoProcessador uso = arc::comparar(antes, arc::fotografar_processador());
    TerminateProcess(outro.hProcess, 0);

    std::printf("%s\n%s\numa foto levou %.1f ms\n", uso.resumo.c_str(), uso.relatorio.c_str(), levou);
    const std::string& r = uso.relatorio;
    const size_t threads = r.find("Threads do jogo"), programas = r.find("Outros programas, em");
    if (threads == std::string::npos || programas == std::string::npos) return 1;
    const std::string das_threads = r.substr(threads, programas - threads), dos_programas = r.substr(programas);
    const size_t segunda = das_threads.find("a que desenha\r\n");
    bool ok = confere("a thread que nao para", porcentagem(das_threads, "processador"), 80, 100);
    ok = segunda != std::string::npos && confere("a que para metade do tempo", porcentagem(das_threads.substr(segunda), "processador"), 25, 65) && ok;
    ok = confere("o outro programa", porcentagem(dos_programas, "processador"), 0.7 * um_nucleo, 1.15 * um_nucleo) && ok;
    return ok ? 0 : 1;
}
