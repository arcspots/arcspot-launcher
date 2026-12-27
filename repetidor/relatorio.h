// O que o ArcspotRepetir conclui: se a imagem é a mesma, quanto custa o quadro e o que ele pediu à toa.
// Só conta e texto, para poder testar sozinho.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "leitura.h"

namespace arc {

struct Diferenca {
    bool comparou = false;
    double iguais = 0;    // % dos pontos exatamente iguais
    double proximos = 0;  // % com diferença de até 2 em 255, que é arredondamento
    int maior = 0;        // a maior diferença, em qualquer cor
    double psnr = 0;      // em dB; 99 quando não há diferença
};
// Duas imagens B, G, R, X do mesmo tamanho. `mapa`, se não for nulo, recebe a diferença aumentada 8 vezes.
Diferenca comparar(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, std::vector<uint8_t>* mapa);
std::string veredito(const Diferenca& d);
bool aceitavel(const Diferenca& d);

struct Medidas {
    double cpu_ms = 0, placa_ms = -1, total_ms = 0;  // medianas
    unsigned vezes = 0;
};
double mediana(std::vector<double> v);

struct MedidaDoCorte {
    std::string nome;
    uint32_t desenhos = 0;
    Medidas tempo;
    Diferenca imagem;  // com o quadro inteiro: até onde o que falta aparece
};

struct Resultado {
    std::string placa, dll, nota;
    Diferenca com_o_jogo, entre_repeticoes, sem_repetidos;
    Medidas inteiro, enxuto;  // todos os pedidos, e sem os repetidos
    Medidas base_dos_cortes;  // o quadro inteiro, medido alternando com eles
    std::vector<MedidaDoCorte> cortes;
    std::vector<std::string> problemas;
};
std::string relatorio(const quadro_gravado::Gravacao& g, const Resultado& r);

}  // namespace arc
