// O menu dos efeitos dentro do jogo. Só a lógica e o desenho; as teclas chegam de fora.
#pragma once
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "ajustes.h"
#include "desenho.h"

namespace arc {

class Menu {
public:
    static constexpr int kPasso = 5;
    // A primeira liga e desliga os efeitos; depois dos ajustes vêm o raio-x, a linha do tempo, gravar um quadro
    // pular o reflexo e pular as sombras.
    static constexpr int kLinhas = 6 + static_cast<int>(std::size(kControles));
    static constexpr int kLinhaRaioX = kLinhas - 5;
    static constexpr int kLinhaDoTempo = kLinhas - 4;
    static constexpr int kLinhaQuadro = kLinhas - 3;
    static constexpr int kLinhaReflexo = kLinhas - 2;
    static constexpr int kLinhaSombras = kLinhas - 1;

    bool aberto = false;
    int linha = 0;

    void proxima() { linha = (linha + 1) % kLinhas; }
    bool linha_liga_desliga() const { return linha == 0 || linha >= kLinhaRaioX; }

    // `sentido` é -1 ou 1. Mexer em um controle com os efeitos desligados liga os efeitos, senão
    // o usuário mexe e não vê nada.
    void mudar(Ajustes& a, int sentido) const {
        if (linha >= kLinhaRaioX) return;  // não são ajustes dos efeitos; quem cuida é a camada
        if (linha == 0) {
            a.ligado = !a.ligado;
            return;
        }
        const Controle& c = kControles[linha - 1];
        a.*c.valor = std::min(std::max(a.*c.valor + sentido * kPasso, c.minimo), c.maximo);
        a.ligado = true;
    }
};

// `linha_do_tempo` e `quadro` são o que mostrar nas linhas de gravar ("F5 GRAVA", "GRAVANDO"...), e `reflexo` e
// `sombras`, nas de pular. `rodape` é a última linha: as teclas ou um erro. `topo` é onde o menu começa, embaixo do painel.
inline std::vector<Retangulo> montar_menu(const Menu& m, const Ajustes& a, bool raio_x, const std::string& linha_do_tempo,
                                          const std::string& quadro, const std::string& reflexo, const std::string& sombras,
                                          const std::string& rodape, float topo, unsigned altura_tela) {
    const float z = escala(altura_tela);
    const float margem = 8 * z, x = 2 * margem, largura = 190 * z, passo = 13 * z;
    std::vector<Retangulo> r;
    r.reserve(900);
    r.push_back({margem, topo, largura + 2 * margem, 0, paleta::kFundo});  // a altura entra no fim
    float y = topo + margem;
    escrever(r, x, y, z, paleta::kAmarelo, "ARCSPOT");
    y += passo + 2 * z;

    for (int i = 0; i < Menu::kLinhas; ++i, y += passo) {
        const bool escolhida = i == m.linha;
        if (escolhida) r.push_back({margem + 2 * z, y - 3 * z, largura + 2 * margem - 4 * z, passo, paleta::kTrilho});
        const uint32_t tinta = escolhida ? paleta::kTexto : paleta::kFraco;
        if (i >= Menu::kLinhaDoTempo) {
            static constexpr const char* kNomes[] = {"LINHA DO TEMPO", "GRAVAR QUADRO", "PULAR REFLEXO", "PULAR SOMBRAS"};
            const std::string* const estados[] = {&linha_do_tempo, &quadro, &reflexo, &sombras};
            const std::string& estado = *estados[i - Menu::kLinhaDoTempo];
            escrever(r, x, y, z, tinta, kNomes[i - Menu::kLinhaDoTempo]);
            const uint32_t cor = estado.compare(0, 7, "PULANDO") == 0 ? paleta::kVerde : estado == "F5 GRAVA" || estado == "DESLIGADO" ? paleta::kFraco : paleta::kAmarelo;
            escrever(r, x + 96 * z, y, z, cor, estado);
            continue;
        }
        if (i == 0 || i == Menu::kLinhaRaioX) {
            const bool ligado = i == 0 ? a.ligado : raio_x;
            escrever(r, x, y, z, tinta, i == 0 ? "EFEITOS" : "RAIO-X");
            escrever(r, x + 66 * z, y, z, ligado ? paleta::kVerde : paleta::kFraco, ligado ? "LIGADO" : "DESLIGADO");
            continue;
        }
        const Controle& c = kControles[i - 1];
        const int valor = a.*c.valor;
        escrever(r, x, y, z, tinta, c.nome);
        // Barra de 88 pontos. Nos que vão de -100 a 100, ela cresce a partir do meio.
        const float barra = x + 66 * z, comprimento = 88 * z, faixa = static_cast<float>(c.maximo - c.minimo);
        const float zero = barra + comprimento * static_cast<float>(-c.minimo) / faixa;
        const float ponta = barra + comprimento * static_cast<float>(valor - c.minimo) / faixa;
        r.push_back({barra, y + 2 * z, comprimento, 3 * z, escolhida ? paleta::kFundo : paleta::kTrilho});
        r.push_back({std::min(zero, ponta), y + 2 * z, std::max(zero, ponta) - std::min(zero, ponta), 3 * z,
                     a.ligado ? paleta::kAmarelo : paleta::kFraco});
        r.push_back({ponta - z, y, 2 * z, 7 * z, tinta});
        char t[16];
        std::snprintf(t, sizeof t, "%d", valor);
        escrever(r, barra + comprimento + 8 * z, y, z, tinta, t);
    }
    y += 2 * z;
    // O rodapé quebra nos espaços duplos quando não cabe numa linha (teclas com nome comprido).
    const size_t cabe = static_cast<size_t>(largura / (6 * z));
    std::string linha;
    for (size_t inicio = 0; inicio <= rodape.size();) {
        size_t fim = rodape.find("  ", inicio);
        if (fim == std::string::npos) fim = rodape.size();
        const std::string pedaco = rodape.substr(inicio, fim - inicio);
        if (!linha.empty() && linha.size() + 2 + pedaco.size() > cabe) {
            escrever(r, x, y, z, paleta::kFraco, linha);
            y += 11 * z;
            linha.clear();
        }
        linha += (linha.empty() ? "" : "  ") + pedaco;
        inicio = fim + 2;
    }
    escrever(r, x, y, z, paleta::kFraco, linha);
    y += 7 * z + margem;
    r[0].a = y - topo;
    return r;
}

}  // namespace arc
