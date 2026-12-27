// Pular o reflexo da água quando não há água na tela. O GTA IV desenha a cidade outra vez, num mapa
// pequeno, só para a água ler; e faz isso mesmo com a água escondida atrás dos prédios.
//
// Nada aqui conhece os shaders do jogo. A camada acha o mapa pelo formato, vê quais desenhos leem ele
// e pergunta para a placa quantos pontos desses desenhos apareceram. Só depois de meio segundo sem
// nenhum ponto é que os desenhos do mapa são pulados. Se a água volta, o reflexo volta uns dois ou
// três quadros depois, que é quanto a resposta da placa demora. Na dúvida, desenha.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "capa.h"

namespace arc {

// Quais dos 16 lugares de textura um shader de pontos lê, pelo código dele. Na dúvida, todos.
uint32_t lugares_lidos(const uint32_t* codigo, size_t palavras);

// Só para a thread que entrega os quadros; as funções da tabela conferem isso.
class Reflexo {
public:
    enum class Estado { desligado, procurando, desenhando, pulando };
    static constexpr uint32_t kSemVer = 30;           // quadros sem nenhum ponto antes de pular
    static constexpr uint32_t kDesenhosDoMapa = 50;   // menos que isso num alvo é um efeito, não a cidade
    static constexpr uint32_t kQuadrosDeProva = 10;   // seguidos desenhando nele, para não ser algo feito uma vez só
    static constexpr UINT kMenorLado = 128;           // no GTA IV, um alvo de 16x16 também recebe centenas de desenhos
    static constexpr size_t kConsultas = 16;          // perguntas sem resposta ao mesmo tempo

    void ligar(bool ligado);
    // Outra tabela de funções está no lugar, e não dá para ver o que o jogo faz.
    void pausar(bool pausado) { pausado_ = pausado; }
    // Para medir: mesmo sem água na tela, desenha o reflexo um bloco de quadros sim, outro não.
    void alternar(bool alternando) { alternando_ = alternando; }
    Estado estado() const;
    uint32_t pulados() const { return pulados_antes_; }  // no último quadro inteiro
    bool podia_pular() const { return podia_antes_; }

    void fim_do_quadro();                                // antes de qualquer desenho nosso
    void comeco_do_quadro(IDirect3DDevice9* d, UINT largura, UINT altura);  // depois deles
    void soltar();                                       // o Reset exige

    // O que o jogo faz.
    void alvo(DWORD i, IDirect3DSurface9* s);
    void textura(DWORD lugar, IDirect3DBaseTexture9* t);
    void shader(IDirect3DPixelShader9* s);
    void lido_por_copia(IDirect3DSurface9* s);
    void shader_criado() { esquecer_.store(true, std::memory_order_relaxed); }  // de qualquer thread
    // Antes de cada desenho. Verdadeiro: não desenhe.
    bool desenho(IDirect3DDevice9* d, bool da_para_pular);

private:
    struct Consulta {
        IDirect3DQuery9* q = nullptr;
        uint32_t quadro = 0;
        bool esperando = false;
    };
    bool e_do_mapa(const void* t) const { return t && (t == mapa_ || t == profundidade_); }
    void fechar_etapa();
    bool provado();
    void apareceu() { visto_em_ = quadro_; }
    void abrir_consulta(IDirect3DDevice9* d);
    void fechar_consulta();
    void ver_respostas();
    uint32_t lugares_do_shader(IDirect3DDevice9* d);

    bool ligado_ = false, pausado_ = false;
    uint32_t quadro_ = 0;
    uint32_t visto_em_ = 0;        // último quadro em que o mapa apareceu, ou pode ter aparecido
    uint32_t mapa_em_ = 0;         // último quadro em que o jogo usou o mapa como alvo
    const void* candidato_ = nullptr;  // com cara de mapa, mas ainda em prova
    uint32_t candidato_em_ = 0, provas_ = 0;
    uint64_t area_ = 0;            // da tela, em pontos
    // Só para comparar endereços: nada disso é nosso, e pode já não existir.
    const void* mapa_ = nullptr;
    const void* profundidade_ = nullptr;  // a textura de profundidade desenhada junto, se for uma
    const void* etapa_ = nullptr;         // o alvo de agora, se pode ser o mapa
    D3DSURFACE_DESC etapa_desc_ = {};
    uint32_t desenhos_da_etapa_ = 0;
    bool pular_ = false;
    uint32_t outros_alvos_ = 0;    // um bit por alvo além do primeiro
    uint32_t lugares_ = 0;         // onde o mapa está ligado: 16 dos pontos e 4 dos vértices
    const void* shader_ = nullptr;
    bool conferir_ = true, lendo_ = false;
    std::unordered_map<const void*, uint32_t> lidos_;
    std::atomic<bool> esquecer_{false};
    std::vector<uint32_t> codigo_;
    Consulta consultas_[kConsultas];
    Consulta* aberta_ = nullptr;
    uint32_t pulados_ = 0, pulados_antes_ = 0;
    bool alternando_ = false;
    bool podia_ = false, podia_antes_ = false;  // neste quadro e no último inteiro
    bool avisou_que_pulou_ = false;
};

Reflexo& reflexo();

// As funções da tabela. Com o raio-x ligado, elas seguem para as do raio-x em vez do device.
const std::vector<Nossa>& funcoes_do_reflexo();
extern std::atomic<bool> g_reflexo_com_raio_x;

}  // namespace arc
