// Acha os quadros que demoraram bem mais que os vizinhos, e diz o que o motor fez neles. Só conta.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace arc {

class Ritmo {
public:
    // Sempre somando, desde o começo.
    struct Contas {
        uint32_t materiais = 0, us_materiais = 0;  // preparados na hora
        uint32_t us_de_espera = 0;                 // a thread do jogo parada até a placa acabar, fora do fim do quadro
        uint32_t blocos = 0, us_blocos = 0;        // memória pedida ao driver
        uint32_t kb = 0;                           // conteúdo novo mandado para a placa
    };
    // Um quadro acabou: quanto levou, quanto disso foi à espera da placa no fim, e as contas até aqui.
    void quadro(double ms, double fim, const Contas& c) {
        const std::array<uint32_t, 6> agora = {c.materiais, c.us_materiais, c.us_de_espera, c.blocos, c.us_blocos, c.kb};
        const std::array<uint32_t, 6> antes = tres_atras_[quantos_ % 3];  // o atraso de um quadro aparece até dois depois
        tres_atras_[quantos_ % 3] = ultimas_ = agora;
        ++quantos_;
        if (quantos_ <= 60) {
            normal_ = quantos_ == 1 ? ms : normal_ + (ms - normal_) / 8;
            return;
        }
        const bool lento = ms > normal_ * 1.6 && ms > normal_ + 8;
        // Um quadro lento puxa pouco a média; muitos seguidos viram o normal.
        const double era = normal_;
        normal_ += (std::min(ms, normal_ * 2) - normal_) / (lento ? 32 : 8);
        if (!lento) return;
        const auto d = [&](size_t i) { return agora[i] - antes[i]; };
        ++lentos;
        com_material += d(0) != 0;
        if (linhas.size() + escritas_ >= 400) return;
        char t[320];
        std::snprintf(t, sizeof t, "quadro %u lento: %.0f ms (o normal aqui: %.0f), %.0f no fim a espera da placa. Nele e nos 2 antes: %u materiais novos (%.0f ms), espera no meio %.0f ms, %u blocos de memoria (%.0f ms), %u KB novos",
                      quantos_, ms, era, fim, d(0), d(1) / 1000., d(2) / 1000., d(3), d(4) / 1000., d(5));
        linhas.push_back(t);
    }
    std::vector<std::string> tirar() {
        std::vector<std::string> l;
        l.swap(linhas);
        escritas_ += l.size();
        return l;
    }
    std::string resumo() const {
        char t[240];
        std::snprintf(t, sizeof t, "ritmo ate aqui: %u quadros, %u lentos, %u deles com material novo por perto; %u materiais preparados na hora (%.0f ms), %u blocos de memoria (%.0f ms)",
                      quantos_, lentos, com_material, ultimas_[0], ultimas_[1] / 1000., ultimas_[3], ultimas_[4] / 1000.);
        return t;
    }
    uint32_t lentos = 0, com_material = 0;

private:
    std::vector<std::string> linhas;
    std::array<std::array<uint32_t, 6>, 3> tres_atras_ = {};
    std::array<uint32_t, 6> ultimas_ = {};
    double normal_ = 0;
    uint32_t quantos_ = 0;
    size_t escritas_ = 0;
};

}  // namespace arc
