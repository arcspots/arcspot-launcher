// O caso que derrubava o jogo até a 0.2.1 (estouro de pilha, c00000fd).
//
// Programas que desenham por cima do jogo, como gravadores e contadores de FPS, criam uma placa
// só deles, acham a função Present e escrevem um desvio no começo dela. Muitos guardam um único
// "original". Se a tabela do Windows apontar para a nossa função, ele se pendura nela também,
// perde o primeiro original, e as duas passam a se chamar sem fim.
#include <filesystem>

#include <sys/resource.h>
#include <sys/wait.h>

#include "falso/jogo_falso.h"

namespace {

using Present = HRESULT (*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
Present g_original = nullptr;
int g_passou = 0;
std::vector<void*> g_pendurados;

HRESULT espiao(IDirect3DDevice9* d, const RECT* a, const RECT* b, HWND c, const RGNDATA* r) {
    ++g_passou;
    return g_original(d, a, b, c, r);
}

// Tamanho das instruções com que as funções costumam começar.
size_t tamanho_da_instrucao(const BYTE* f) {
    const BYTE o = f[0], m = f[1];
    if (o >= 0x50 && o <= 0x57) return 1;                                       // push
    if ((o == 0x89 || o == 0x8B || o == 0x31 || o == 0x33) && m >= 0xC0) return 2;  // mov, xor
    if (o == 0x83 && m >= 0xC0) return 3;                                       // sub esp, pequeno
    if (o == 0x81 && m >= 0xC0) return 6;                                       // sub esp, grande
    if ((o == 0x8B || o == 0x89) && (m & 0xC7) == 0x45) return 3;                // mov reg, [ebp+n]
    if ((o == 0x8B || o == 0x89) && (m & 0xC7) == 0x44) return 4;                // mov reg, [esp+n]
    std::printf("comeco de funcao desconhecido: %02x %02x\n", o, m);
    std::exit(1);
}

void pendurar(BYTE* f) {
    size_t n = 0;
    while (n < 5) n += tamanho_da_instrucao(f + n);
    static BYTE* livre = static_cast<BYTE*>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    BYTE* copia = livre;
    livre += 64;
    const auto pular = [](BYTE* onde, const void* para) {
        const int distancia = static_cast<int>(static_cast<const BYTE*>(para) - (onde + 5));
        onde[0] = 0xE9;
        memcpy(onde + 1, &distancia, 4);
    };
    memcpy(copia, f, n);
    pular(copia + n, f + n);
    DWORD antes;
    EXIGE(VirtualProtect(f, 8, PAGE_EXECUTE_READWRITE, &antes));
    pular(f, reinterpret_cast<const void*>(&espiao));
    g_original = reinterpret_cast<Present>(copia);  // o "original" anterior se perde aqui
}

void vigiar(IDirect3DDevice9* d) {
    void* f = (*reinterpret_cast<void***>(d))[17];
    for (void* p : g_pendurados) {
        if (p == f) return;
    }
    g_pendurados.push_back(f);
    pendurar(static_cast<BYTE*>(f));
}

// A mesma ordem do registro real: uma criação que falha, a placa em 1080p, Reset para janela, a
// telinha do outro programa e os quadros.
void partida(bool vigia_desde_o_comeco, bool telinha, bool vigia_so_na_telinha) {
    ProgramaFalso programa;
    programa.importar({{"Direct3DCreate9", reinterpret_cast<void*>(&create9_do_outro_mod)}});
    programa.abrir();
    if (vigia_desde_o_comeco) g_d3d.ao_criar = &vigiar;
    IDirect3D9* d3d = reinterpret_cast<decltype(&create9_do_outro_mod)>(*programa.lista(1))(32);
    D3DPRESENT_PARAMETERS pp = {};
    IDirect3DDevice9 *d = nullptr, *outra = nullptr;
    g_d3d.nega = true;
    EXIGE(d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &pp, &d) != D3D_OK);
    g_d3d.nega = false;
    EXIGE(d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &pp, &d) == D3D_OK);
    Placa* placa = g_d3d.ultima;
    EXIGE(d->Reset(&pp) == D3D_OK);
    if (vigia_so_na_telinha) g_d3d.ao_criar = &vigiar;
    if (telinha) EXIGE(create9_do_outro_mod(32)->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x20, &pp, &outra) == D3D_OK);
    g_passou = 0;
    for (int i = 0; i < 50; ++i) {
        g_falso.relogio_ms += 16;
        EXIGE(d->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK);
        if (i == 20) EXIGE(d->Reset(&pp) == D3D_OK);
    }
    EXIGE(placa->entregues == 50 && placa->copias == 50);
    if (g_d3d.ao_criar) EXIGE(g_passou == 50);  // o outro programa continua vendo todos os quadros
}

// Cada caso roda em um processo separado, para uma queda virar "FALHOU" e não derrubar o teste.
void em_separado(void (*caso)()) {
    std::fflush(stdout);
    const pid_t filho = fork();
    if (filho == 0) {
        const rlimit pilha = {1 << 20, 1 << 20};  // 1 MB, como no Windows
        setrlimit(RLIMIT_STACK, &pilha);
        caso();
        std::fflush(stdout);
        _exit(0);
    }
    int fim = 0;
    waitpid(filho, &fim, 0);
    EXIGE(WIFEXITED(fim) && "derrubou o jogo");
    EXIGE(WEXITSTATUS(fim) == 0);
}

}  // namespace

TESTE("so a nossa camada") { em_separado([] { partida(false, false, false); }); }
TESTE("outro programa abre uma telinha, sem vigiar nada") { em_separado([] { partida(false, true, false); }); }
TESTE("vigia desde o comeco") { em_separado([] { partida(true, false, false); }); }
TESTE("vigia so a partir da telinha") { em_separado([] { partida(false, true, true); }); }
TESTE("vigia desde o comeco e ainda abre uma telinha (o caso que derrubava)") { em_separado([] { partida(true, true, true); }); }

int main() {
    std::filesystem::create_directories(g_falso.pasta);
    return rodar_testes();
}
