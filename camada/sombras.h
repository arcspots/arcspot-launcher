// Pular os desenhos de sombra que não pintam nenhum ponto do mapa. O GTA IV manda para os mapas de sombra
// muitos objetos que não chegam a pintar nem um ponto deles, e cada um custa tempo do processador.
//
// Como sabemos antes de desenhar: cada malha tem uma caixa em volta dela, lida do buffer de vértices
// uma vez só. Com as matrizes que o próprio jogo ajustou para o desenho, a caixa diz onde a malha cai.
// Se a caixa inteira está para fora de um lado do mapa, a placa não pintaria nada. E nem se ela cabe
// entre um ponto e o vizinho: a placa só pinta um ponto quando o objeto passa pelo centro dele.
//
// Só vale para o shader de vértices que faz exatamente essa conta: a camada executa o código dele com
// números sorteados e confere. Bonecos, folhagem e o que mais for diferente são sempre desenhados.
// Na dúvida, desenha.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "capa.h"

namespace arc {

// Uma caixa em volta de uma malha: o meio e a metade do tamanho.
struct Caixa {
    float meio[3], metade[3];
};
constexpr size_t kFloatsPorMatriz = 16;  // quatro ajustes do shader, de quatro números

// A parte do alvo onde a placa desenha, em pontos.
struct Janela {
    float inicio[2], tamanho[2];
    bool por_centro;  // um ponto só é pintado pelo centro; não vale com várias amostras por ponto
};

// Verdadeiro se nada dentro da caixa pode pintar um ponto. `mundo` são os ajustes c0 a c3, e `vista`, c60 a c63.
bool nao_pinta(const Caixa& c, const float* mundo, const float* vista, const Janela& j);

// Verdadeiro se o código é o de um shader que leva o vértice ao alvo só com essas duas matrizes.
bool so_duas_matrizes(const uint32_t* codigo, size_t palavras);

// Só para a thread que entrega os quadros, menos as três de recurso criado.
class Sombras {
public:
    enum class Estado { desligado, procurando, ligado };
    static constexpr UINT kMenorLado = 128;
    static constexpr uint32_t kLeiturasPorQuadro = 32;     // malhas lidas da placa num quadro, para não engasgar
    static constexpr uint32_t kReler = 300;                // quadros até conferir se a malha ainda é a mesma
    static constexpr uint32_t kConferirACada = 256;        // desenhos pulados entre uma conferência e outra
    static constexpr size_t kMalhasPorBuffer = 64, kMaximoDeBuffers = 20000;

    void ligar(bool ligado);
    void pausar(bool pausado);   // outra tabela está no lugar: o que passar não será visto
    void alternar(bool alternando) { alternando_ = alternando; }
    Estado estado() const { return !ligado_ ? Estado::desligado : havia_mapa_ ? Estado::ligado : Estado::procurando; }
    uint32_t pulados() const { return pulados_antes_; }    // no último quadro inteiro
    bool podia_pular() const { return havia_mapa_; }

    void fim_do_quadro();
    void comeco_do_quadro(UINT largura, UINT altura) { area_ = uint64_t{largura} * altura; }
    void soltar();

    // O que o jogo faz. As de ajuste só importam enquanto ele desenha um mapa de sombra.
    bool no_mapa() const { return no_mapa_; }
    void alvo(IDirect3DDevice9* d, IDirect3DSurface9* s);
    void shader(IDirect3DVertexShader9* s);
    void formato(IDirect3DVertexDeclaration9* f);
    void vertices(IDirect3DVertexBuffer9* b, UINT inicio, UINT passo);
    void constantes(UINT primeira, const float* v, UINT quantas);
    void janela(const D3DVIEWPORT9& v);
    void frequencia(UINT f) { frequencia_ = f; }
    void perder_de_vista() { no_mapa_ = false; }           // até o próximo alvo
    // Antes de cada desenho com índices. Verdadeiro: não desenhe.
    bool desenho(IDirect3DDevice9* d, D3DPRIMITIVETYPE tipo, INT base, UINT menor, UINT quantos);

    // De qualquer thread. O endereço de um objeto solto pode voltar em outro.
    void buffer_criado(const void* b);
    void shader_ou_formato_criado() { esquecer_.store(true, std::memory_order_release); }

private:
    struct Malha {
        uint64_t inicio;           // em bytes, da posição do primeiro vértice
        UINT passo, quantos;
        Caixa caixa;
        bool serve;
        uint32_t marca;            // de alguns vértices, para notar se o jogo escreveu por cima
        uint32_t conferida_em;
    };
    struct Buffer {
        UINT tamanho = 0;
        bool serve = false;
        std::vector<Malha> malhas;
    };
    Buffer& buffer(IDirect3DVertexBuffer9* b);
    const Malha* malha(uint64_t inicio, UINT quantos);
    bool ler(Malha& m, bool so_a_marca);
    bool bate_com_a_placa(IDirect3DDevice9* d);
    void esquecer_os_novos();

    bool ligado_ = false, pausado_ = false, alternando_ = false;
    uint32_t quadro_ = 0;
    uint64_t area_ = 0;            // da tela, em pontos
    bool no_mapa_ = false;
    Janela janela_ = {};
    bool viu_mapa_ = false, havia_mapa_ = false;  // neste quadro e no último inteiro
    uint32_t pulados_ = 0, pulados_antes_ = 0, total_ = 0, leituras_ = 0;
    bool avisou_que_pulou_ = false, avisou_da_malha_ = false, desistiu_ = false;

    // O que o jogo ajustou, enquanto está no mapa. Os endereços são só para comparar, menos o do
    // buffer ligado, que o device segura vivo.
    const void* shader_ = nullptr;
    const void* formato_ = nullptr;
    bool shader_serve_ = false;
    int posicao_ = -1;             // onde ela fica dentro do vértice; negativo se não serve
    IDirect3DVertexBuffer9* vertices_ = nullptr;
    Buffer* dono_ = nullptr;       // o registro dele, se já procurado
    UINT inicio_ = 0, passo_ = 0, frequencia_ = 1;
    float mundo_[kFloatsPorMatriz] = {}, vista_[kFloatsPorMatriz] = {};

    std::unordered_map<const void*, bool> shaders_;
    std::unordered_map<const void*, int> formatos_;
    std::unordered_map<const void*, Buffer> buffers_;
    std::vector<uint32_t> codigo_;
    std::atomic<bool> esquecer_{false}, ha_novos_{false};
    std::mutex trava_;
    std::vector<const void*> novos_;
};

Sombras& sombras();

// As funções da tabela. Cada uma segue para a que estava embaixo: a do reflexo, a do raio-x ou a de sempre.
const std::vector<Nossa>& funcoes_das_sombras();
extern std::atomic<void**> g_embaixo_das_sombras;

}  // namespace arc
