// O diagnóstico da linha do tempo: quem segura o quadro, e onde vai o tempo.
//
// Para cada quadro: se a placa de vídeo ocupou quase o quadro inteiro, quem segura é ela. Se não, e
// a thread que desenha trabalhou quase o quadro inteiro, é o processador. Se nenhum dos dois estava
// cheio, o quadro esperou a tela (o vsync ou um limitador de FPS). Sem o tempo da placa, uma espera
// no Present pode ser a placa ou a tela, e o relatório diz que não dá para separar.
//
// Quando os dois parecem cheios, o quadro sozinho não resolve: o tempo da placa vai da primeira marca
// à última e inclui o que ela esperou por pedidos do processador. Aí quem decide é a gravação inteira:
//   - se a thread que desenha costuma esperar no Present, a placa está atrasada, e é ela;
//   - se nunca espera e a placa anda no ritmo dos pedidos, é o processador;
//   - se nunca espera e o ritmo não confirma, o relatório diz que são os dois.
//
// Só conta: não sabe de Direct3D nem de arquivos, e os testes rodam com quadros de verdade.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace arc {

struct EtapaMedida {
    std::string alvo;      // "1920x1080 A8R8G8B8"
    double cpu_ms = 0;     // na thread que desenha
    double placa_ms = -1;  // na placa; negativo se não tem
    uint64_t desenhos = 0;
};

struct QuadroMedido {
    double total_ms = 0;   // de um Present ao outro
    double espera_ms = 0;  // dentro do Present
    double logica_ms = 0;  // antes de o jogo pedir qualquer coisa ao DirectX
    double camada_ms = 0;  // a nossa camada
    double placa_ms = -1;  // a placa no quadro do jogo; negativo se não tem
    std::vector<EtapaMedida> etapas;
};

// espera: no Present, sem o tempo da placa. os_dois: placa e processador cheios.
enum class Limite { placa, processador, tela, espera, os_dois };
constexpr int kLimites = 5;

// O que uma etapa num alvo custa, em média por quadro.
struct PesoDoAlvo {
    std::string alvo;
    double etapas = 0, cpu_ms = 0, placa_ms = 0, desenhos = 0;
};

struct Diagnostico {
    size_t quadros = 0, com_placa = 0;
    double fps = 0;
    // Medianas.
    double quadro_ms = 0, trabalho_ms = 0, placa_ms = -1, espera_ms = 0, logica_ms = 0, camada_ms = 0;
    double etapas = 0, desenhos = 0;  // por quadro
    // O que a placa precisa por quadro sem esperar pedidos, estimado; negativo se não deu para estimar.
    double placa_sem_espera_ms = -1;
    // De -1 a 1: quanto o tempo da placa segue o ritmo dos pedidos do processador.
    double ritmo_dos_pedidos = 0;
    size_t por_limite[kLimites] = {};
    Limite limite = Limite::tela;  // o mais comum
    // Engasgos: quadros com mais de 1,5 vez a mediana, e onde o tempo a mais foi parar.
    size_t engasgos = 0, engasgos_logica = 0, engasgos_etapas = 0, engasgos_espera = 0, engasgos_camada = 0;
    std::vector<PesoDoAlvo> alvos;  // do mais pesado para o mais leve
};

// Olhando só este quadro; diagnosticar decide os que saem como os_dois.
Limite limite_do_quadro(const QuadroMedido& q);
Diagnostico diagnosticar(const std::vector<QuadroMedido>& quadros);
std::string relatorio(const Diagnostico& d, const std::string& titulo);
// Curto, em maiúsculas, para o aviso do painel.
std::string veredito(const Diagnostico& d);

}  // namespace arc
