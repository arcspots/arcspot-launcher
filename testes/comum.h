// Uma biblioteca de testes mínima: TESTE("nome") { EXIGE(condicao); }
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#define EXIGE(condicao)                                                             \
    do {                                                                            \
        if (!(condicao)) {                                                          \
            std::printf("\n  FALHOU %s:%d: %s\n", __FILE__, __LINE__, #condicao); \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

struct Teste {
    const char* nome;
    void (*rodar)();
};
inline std::vector<Teste>& testes() {
    static std::vector<Teste> lista;
    return lista;
}
struct Registrar {
    Registrar(const char* nome, void (*f)()) { testes().push_back({nome, f}); }
};
#define JUNTAR2(a, b) a##b
#define JUNTAR(a, b) JUNTAR2(a, b)
#define TESTE(nome)                                                   \
    static void JUNTAR(teste_, __LINE__)();                          \
    static const Registrar JUNTAR(registro_, __LINE__)(nome, &JUNTAR(teste_, __LINE__)); \
    static void JUNTAR(teste_, __LINE__)()

inline int rodar_testes() {
    for (const Teste& t : testes()) {
        std::printf("  %-92s", t.nome);
        std::fflush(stdout);
        t.rodar();
        std::printf("ok\n");
    }
    return 0;
}

inline bool perto(double a, double b, double folga) { return std::fabs(a - b) <= folga; }
inline std::string ler_arquivo(const std::string& caminho) {
    std::ifstream f(caminho, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
inline bool contem(const std::string& texto, const std::string& trecho) { return texto.find(trecho) != std::string::npos; }
