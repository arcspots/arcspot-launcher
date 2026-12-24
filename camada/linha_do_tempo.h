// A linha do tempo: alguns segundos do jogo gravados quadro a quadro, etapa por etapa, num arquivo
// que o Perfetto (ui.perfetto.dev) abre. Mostra para onde vai cada milissegundo de um quadro.
//
// Uma "etapa" é o trecho entre duas trocas do alvo de desenho (SetRenderTarget): as sombras, a
// cidade, os reflexos e os efeitos de tela costumam ser desenhados cada um num alvo.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "diagnostico.h"
#include "raio_x.h"

namespace arc {

// As pontes do raio-x leem isto sem trava, de qualquer thread.
extern std::atomic<bool> g_gravando_linha;
// Ligado no começo de cada quadro gravado, até a primeira chamada com relógio do jogo.
extern std::atomic<bool> g_etapa_pendente;

class LinhaDoTempo {
public:
    static constexpr int kQuadrosMaximo = 300;
    static constexpr double kMsMaximo = 5000;
    static constexpr int kEtapasComPlaca = 128;     // por quadro, as que ganham o tempo da placa
    static constexpr int kVoltas = 6;               // quadros esperando a resposta da placa ao mesmo tempo
    static constexpr int kQuadrosParaColher = 60;   // depois de gravar, quanto esperar pelas respostas

    enum class Estado { parada, gravando, colhendo };

    // Tudo isto roda na thread que entrega os quadros.
    void comecar(IDirect3DDevice9* d, double agora);
    void nova_etapa(IDirect3DSurface9* alvo, double agora);
    // A primeira chamada com relógio do quadro, antes da primeira troca de alvo: o jogo começou a
    // desenhar no alvo que ficou do quadro anterior. Antes disso, era só a lógica do jogo.
    void primeira_chamada(double agora);
    void fim_do_jogo(double agora);  // o jogo terminou de pedir, a camada vai trabalhar
    void trecho(const char* nome, double inicio, double fim);
    // Depois do Present. Verdadeiro quando já dá para salvar.
    bool fim_do_quadro(double entrou, double saiu);
    std::string json(const std::string& titulo) const;
    // Os mesmos quadros, em números, para o diagnóstico.
    std::vector<QuadroMedido> medir() const;
    void soltar();  // antes do Reset, ou depois de salvar
    Estado estado() const { return estado_; }
    size_t quadros() const { return quadros_.size(); }

    // De qualquer thread.
    void outra_thread(int posicao, DWORD thread, double inicio, double fim);

private:
    struct Etapa {
        double inicio;
        UINT largura, altura;
        int formato;
        uint64_t chamadas, desenhos, ciclos;  // os contadores do raio-x quando ela começou
    };
    struct Trecho {
        const char* nome;
        double inicio, fim;
    };
    struct Quadro {
        double comeco = 0, fim_jogo = 0, entrou = 0, saiu = 0;
        uint64_t chamadas = 0, desenhos = 0, ciclos = 0;  // os contadores quando o jogo terminou
        uint64_t chamadas0 = 0, desenhos0 = 0, ciclos0 = 0;  // e quando o quadro começou
        std::vector<Etapa> etapas;
        std::vector<Trecho> trechos;
        int volta = -1;  // onde estão as consultas à placa; -1 se este quadro ficou sem
        std::vector<uint64_t> placa;  // marcas de tempo da placa: o começo de cada etapa e o fim
        uint64_t frequencia = 0;
    };
    struct Volta {
        IDirect3DQuery9 *disjunto = nullptr, *frequencia = nullptr;
        IDirect3DQuery9* marcas[kEtapasComPlaca + 1] = {};
        int quadro = -1;  // qual quadro está esperando resposta
        int marcadas = 0;
    };
    struct OutraChamada {
        int posicao;
        DWORD thread;
        double inicio, fim;
    };

    bool aberto() const { return estado_ == Estado::gravando && !quadros_.empty() && quadros_.back().saiu == 0; }
    // Começa uma etapa no alvo atual. Nunca sai vazia: a troca de alvo conta na etapa que abre,
    // e a primeira chamada do quadro também.
    void abrir_etapa(double agora);
    void sem_pendencia() { g_etapa_pendente.store(false, std::memory_order_relaxed); }
    void colher();
    double ciclos_por_ms() const;

    Estado estado_ = Estado::parada;
    std::vector<Quadro> quadros_;
    Volta voltas_[kVoltas];
    bool com_placa_ = false;
    UINT largura_ = 0, altura_ = 0;  // o alvo atual
    int formato_ = 0;
    double inicio_ = 0;
    uint64_t ciclo_inicial_ = 0, ciclo_final_ = 0;
    double ms_final_ = 0;
    int esperando_ = 0;  // quadros desde que parou de gravar
    Acumulador contadores_;
    mutable std::mutex trava_;
    std::vector<OutraChamada> outras_;
};

LinhaDoTempo& linha_do_tempo();

}  // namespace arc
