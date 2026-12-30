// O que o ArcspotRepetir conclui: se a imagem é a mesma, quanto custa o quadro e o que ele pediu à toa.
// Só conta e texto, para poder testar sozinho.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "leitura.h"

namespace arc {

struct Tempo {
    double cpu_ms = 0;    // fazer todos os pedidos
    double placa_ms = -1; // da primeira à última marca da placa; negativo se ela não informa
    double total_ms = 0;  // do primeiro pedido até a placa terminar
};

struct Imagem32 {  // B, G, R, X
    uint32_t largura = 0, altura = 0;
    std::vector<uint8_t> px;
    bool vazia() const { return px.empty(); }
};
// De um formato do Direct3D 9; vazia se não dá para mostrar.
Imagem32 abrir_pontos(uint32_t largura, uint32_t altura, uint32_t formato, const uint8_t* p, size_t passo);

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

// O mesmo quadro pelo motor próprio, sem Direct3D.
struct MedidaDoMotor {
    bool tentou = false;
    std::string erro;  // vazio se ele desenhou o quadro
    Diferenca com_o_jogo, com_o_d3d9, um_e_varios;
    Medidas d3d9, motor, varios;  // alternados; `varios` é o motor com mais de um núcleo gravando
    unsigned nucleos = 1;
    double conta_ms = 0;  // do processador, quanto é a conta do motor; o resto é o driver
    double enviados_mb = 0;
    uint32_t desenhos = 0, etapas = 0, pipelines = 0;
    std::vector<std::string> problemas;
};

struct Resultado {
    std::string placa, dll, nota;
    std::string quando;  // a versão do ArcspotRepetir e a hora
    std::string parou;   // em que parte está; vazio quando chega ao fim
    Diferenca com_o_jogo, entre_repeticoes, sem_repetidos;
    Medidas inteiro, enxuto;  // todos os pedidos, e sem os repetidos
    Medidas base_dos_cortes;  // o quadro inteiro, medido alternando com eles
    std::vector<MedidaDoCorte> cortes;
    MedidaDoMotor motor;
    std::vector<std::string> problemas;
};
std::string relatorio(const quadro_gravado::Gravacao& g, const Resultado& r);

}  // namespace arc
