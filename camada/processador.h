// Quem usa o processador enquanto o jogo roda. Duas fotos dos relógios que o Windows guarda, uma no começo e
// outra no fim da medição, dizem quanto cada thread do jogo e cada programa trabalhou entre elas.
//
// Serve para saber o que segura o FPS quando a placa de vídeo está folgada: a thread que desenha pode estar
// trabalhando o tempo todo, esperando outra thread, ou disputando o processador com outro programa.
#pragma once
#include <windows.h>

#include <map>
#include <string>
#include <utility>

namespace arc {

struct Trabalho {
    double ms = 0;     // de processador, desde que nasceu
    std::string nome;
};
using Dono = std::pair<DWORD, unsigned long long>;  // o número e quando nasceu: o Windows reaproveita os números

struct FotoDoProcessador {
    double quando_ms = 0;
    double livre_ms = 0, total_ms = 0;  // somando todos os núcleos
    double jogo_ms = 0;
    DWORD thread_do_quadro = 0;
    std::map<Dono, Trabalho> threads;    // só as do jogo
    std::map<Dono, Trabalho> programas;  // os outros, menos os que o Windows não deixa consultar
};

// Leva alguns milésimos: só no começo e no fim da medição.
FotoDoProcessador fotografar_processador();

struct UsoDoProcessador {
    std::string resumo;     // uma linha, para o camada.log; vazio se não deu para medir
    std::string relatorio;  // o processador.txt
};
UsoDoProcessador comparar(const FotoDoProcessador& antes, const FotoDoProcessador& depois);

}  // namespace arc
