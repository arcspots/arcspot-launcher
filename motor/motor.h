// O motor próprio: desenha um quadro gravado direto no Vulkan, sem nenhum Direct3D no caminho.
//
// Lê a mesma gravação que o Repetidor e entrega a mesma imagem. O que o quadro pede e o motor ainda não
// sabe fazer aparece em problemas(), com nome, em vez de sair errado em silêncio.
#pragma once
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "../repetidor/leitura.h"
#include "../repetidor/relatorio.h"

namespace arc {

struct Numeros {  // de um quadro repetido
    uint32_t desenhos = 0, etapas = 0, pipelines = 0, trocas_de_pipeline = 0, trocas_de_textura = 0, fatias = 0;
    size_t enviados = 0;  // bytes de ajustes e vértices mandados no meio do quadro
};

class Motor {
public:
    Motor();
    ~Motor();
    // Vazio se deu certo; senão, o motivo. `validar` liga a camada de conferência do Vulkan.
    std::string abrir(bool validar = false);
    std::string carregar(std::FILE* f);
    // Do mesmo ponto de partida, sempre. `ate` para depois de tantos desenhos; 0 é o quadro inteiro.
    // `nucleos`: quantos gravam os comandos ao mesmo tempo, contando com este.
    std::string repetir(Tempo& t, uint32_t ate = 0, unsigned nucleos = 1);
    static unsigned nucleos_bons();
    // Faz a conta do quadro sem chamar o Vulkan, para separar o custo do motor do custo do driver.
    std::string ensaiar(double& ms, unsigned nucleos = 1);
    // A tela, ou o alvo em que o desenho parou, nos bytes do Direct3D 9.
    quadro_gravado::ImagemGravada imagem(bool do_alvo_atual = false);

    std::string placa() const;
    size_t memoria() const;
    const Numeros& numeros() const;
    const quadro_gravado::Gravacao& gravacao() const;
    std::vector<std::string> problemas() const;
    const std::vector<std::string>& conferencia() const;  // as reclamações da camada de conferência

private:
    struct Interno;
    std::unique_ptr<Interno> i_;
};

}  // namespace arc
