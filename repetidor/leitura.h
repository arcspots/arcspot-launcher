// Ler um quadro.arcq e preparar os pedidos dele para serem repetidos. Nada de Direct3D aqui.
#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../camada/gravacao.h"

namespace arc {
namespace quadro_gravado {

struct Pedido {
    uint32_t tipo;
    uint32_t inicio, tamanho;  // onde estão os números dele, em Gravacao::numeros
    bool nosso = false;        // posto por nós: trocar de versão de um buffer
    bool repetido = false;     // só repete o que já estava na placa: tirar não muda a imagem
};

struct ImagemGravada {
    uint32_t largura = 0, altura = 0, formato = 0, por_linha = 0;
    std::vector<uint8_t> bytes;
};

// Um buffer como ele ficou depois de o jogo escrever nele no meio do quadro. `id` é o próprio
// original, ou um número daqui em diante quando um desenho anterior ainda usa o conteúdo antigo.
constexpr uint32_t kPrimeiraVersao = 1u << 20;
struct Versao {
    uint32_t id, original;
    std::vector<uint8_t> bytes;
};

struct Gravacao {
    std::vector<Recurso> recursos;  // o id é a posição mais um
    std::vector<uint8_t> numeros;
    std::vector<Pedido> ajustes;    // o que já estava na placa
    std::vector<Pedido> quadro;     // o que o jogo pediu
    std::vector<Versao> versoes;
    ImagemGravada imagem;
    std::map<std::string, std::string> textos;
    std::vector<std::string> avisos;

    const Recurso* recurso(uint32_t id) const { return id && id <= recursos.size() ? &recursos[id - 1] : nullptr; }
};

// Quem recebe os recursos enquanto o arquivo é lido, para eles não passarem todos juntos na memória.
struct Receptor {
    std::function<void(const Recurso&, const uint8_t* extra, size_t n)> recurso;
    std::function<void(const Conteudo&, const uint8_t* p)> conteudo;
};

// Vazio se deu certo; senão, o motivo. Um arquivo estragado nunca passa daqui.
std::string ler_gravacao(std::FILE* f, Gravacao& g, const Receptor& quem);

// O que cada função pediu, e quanto disso foi repetido à toa.
struct Contagem {
    uint32_t vezes = 0, repetidos = 0;
};
std::map<uint32_t, Contagem> contar(const Gravacao& g);

// Uma etapa: o trecho entre duas trocas do alvo principal.
struct EtapaGravada {
    uint32_t largura = 0, altura = 0, formato = 0, desenhos = 0, pedidos = 0, repetidos = 0;
    size_t inicio = 0, fim = 0;  // os pedidos dela, em Gravacao::quadro
};
std::vector<EtapaGravada> etapas(const Gravacao& g);

// O quadro sem os desenhos de algumas etapas, para saber quanto elas custam. Limpar o alvo continua.
struct Corte {
    std::string nome;
    std::vector<size_t> quais;  // posições em etapas()
    uint32_t desenhos = 0;
};
// As etapas que valem a pena medir: muitos desenhos num alvo bem menor que a tela, como as sombras e os
// reflexos. Primeiro cada uma, depois as que desenham no mesmo tipo de alvo juntas, e por fim todas.
std::vector<Corte> cortes(const Gravacao& g);
// Um por pedido do quadro: o que pular nesse corte. Além dos desenhos, saem os ajustes que só eles usavam.
std::vector<uint8_t> o_que_pular(const Gravacao& g, const Corte& c);

std::string nome_do_formato(uint32_t formato);

bool e_um_desenho(uint32_t tipo);

}  // namespace quadro_gravado
}  // namespace arc
