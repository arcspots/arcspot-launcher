// O raio-x: quantas vezes o jogo chama cada função do device e quanto tempo passa dentro das
// mais usadas. É o mapa do que um motor próprio teria que traduzir, e de onde vai o processador.
//
// Desligado, não custa nada: o jogo usa a tabela de sempre. Ligado, a capa passa a usar outra
// tabela, em que cada ponte soma 1 num contador e as funções mais usadas passam por um relógio.
#pragma once
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "capa.h"
#include "funcoes_d3d9.h"

namespace arc {

// Crescem sem parar, de qualquer thread do jogo; quem lê faz a diferença entre duas leituras.
struct ContadoresDoRaioX {
    std::atomic<uint32_t> vezes[kFuncoesDoDevice];
    std::atomic<uint32_t> ciclos[kFuncoesDoDevice];  // do processador, dentro da função
    std::atomic<uint32_t> outras_threads;            // chamadas com relógio vindas de outra thread
};
extern ContadoresDoRaioX g_contadores;

// A thread que entrega os quadros; as chamadas de qualquer outra são contadas à parte.
extern std::atomic<DWORD> g_thread_do_quadro;

struct FotoDosContadores {
    uint64_t chamadas = 0, desenhos = 0, ciclos = 0;
};

// Soma os contadores sem perder nada quando um deles dá a volta (32 bits de ciclos são uns 2 s).
// Só para uma thread de cada vez.
class Acumulador {
public:
    void zerar();
    FotoDosContadores ler();

private:
    uint32_t vezes_[kFuncoesDoDevice] = {}, ciclos_[kFuncoesDoDevice] = {};
    FotoDosContadores soma_;
};

bool e_desenho(int posicao);

// As funções com relógio, já na posição certa da tabela.
const std::vector<Nossa>& funcoes_cronometradas();
bool tem_relogio(int posicao);

// O que um quadro teve. Negativo quando o raio-x estava desligado.
struct FotoDoQuadro {
    float chamadas = -1;
    float desenhos = -1;
    float dentro_ms = -1;  // também negativo enquanto o relógio ainda não foi acertado
};

// Junta os contadores quadro a quadro. Roda só na thread que entrega os quadros.
class RaioX {
public:
    // Liga do zero. O primeiro quadro fica de fora: o jogo já tinha feito parte dele sem contar.
    void comecar(double agora_ms);
    // Zera as somas para começar uma medição, sem perder o quadro que está em andamento.
    void zerar();
    FotoDoQuadro fechar_quadro(double agora_ms, float quadro_ms, float espera_ms);
    void pular_quadro() { primeiro_ = true; fechar_quadro(0, 0, 0); }  // este não entra nas contas
    std::string relatorio(const std::string& titulo) const;
    uint64_t quadros() const { return quadros_; }

private:
    double ciclos_por_ms(double agora_ms) const;

    uint32_t vezes_antes_[kFuncoesDoDevice] = {}, ciclos_antes_[kFuncoesDoDevice] = {};
    uint64_t vezes_[kFuncoesDoDevice] = {}, ciclos_[kFuncoesDoDevice] = {};
    uint64_t quadros_ = 0;
    double tempo_ms_ = 0, espera_ms_ = 0;
    uint32_t outras_antes_ = 0;
    uint64_t outras_ = 0;
    uint64_t ciclo_inicial_ = 0;
    double ms_inicial_ = 0;
    double velocidade_ = 0;  // ciclos do processador por ms, acertado a cada quadro
    bool primeiro_ = false;
};

}  // namespace arc
