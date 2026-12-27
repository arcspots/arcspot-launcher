// O F9 com o PULAR REFLEXO ou o PULAR SOMBRAS ligado: a camada alterna blocos de quadros pulando e
// desenhando tudo, no mesmo lugar, e compara cada bloco com o vizinho. Duas medições separadas não servem para uma diferença
// pequena: a cena, o trânsito e o calor mudam mais que ela.
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

#include "quadros.h"

namespace arc {

constexpr unsigned kQuadrosDoBloco = 45;
constexpr size_t kSobraDaTroca = 10;     // os primeiros de cada bloco ainda têm a placa no trabalho do outro
constexpr size_t kMinimoDoBloco = 20;    // quadros que valem, depois da sobra
constexpr size_t kMinimoDeTrocas = 8;    // menos que isso pode ser sorte

struct Comparacao {
    size_t trocas = 0;            // blocos vizinhos comparados
    size_t pulando_mais_rapido = 0;   // em quantas o bloco que pulou foi o mais rápido
    float com_ms = 0, sem_ms = 0; // a mediana dos blocos de cada jeito
    float ganho_ms = 0;           // a mediana das diferenças; positivo se pular ajuda
    bool bastante() const { return trocas >= kMinimoDeTrocas; }
    // Oito em cada dez trocas para o mesmo lado.
    bool ajudou() const { return bastante() && ganho_ms > 0 && pulando_mais_rapido * 10 >= trocas * 8; }
    bool piorou() const { return bastante() && ganho_ms < 0 && pulando_mais_rapido * 10 <= trocas * 2; }
};

inline float mediana(std::vector<float> v) {
    if (v.empty()) return 0;
    const auto meio = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), meio, v.end());
    return *meio;
}

// Com `sem_espera`, só o que passou fora do Present. Com o vsync segurando, o tempo do quadro é o do
// monitor dos dois jeitos, e só ali a diferença aparece; o trabalho da placa fica de fora.
inline Comparacao comparar_blocos(const std::vector<Quadro>& q, bool sem_espera = false) {
    Comparacao c;
    std::vector<float> com, sem, ganhos;
    float antes = -1;  // a mediana do bloco vizinho; negativa se não há
    for (size_t i = 0; i < q.size();) {
        size_t fim = i;
        while (fim < q.size() && q[fim].podia_pular == q[i].podia_pular && q[fim].pulou == q[i].pulou) ++fim;
        std::vector<float> tempos;
        for (size_t k = i + kSobraDaTroca; k < fim; ++k) tempos.push_back(q[k].total_ms - (sem_espera ? q[k].espera_ms : 0));
        if (!q[i].podia_pular || tempos.size() < kMinimoDoBloco) {
            antes = -1;  // não havia o que pular, ou o bloco foi cortado
        } else {
            const float agora = mediana(tempos);
            const bool pulou = q[i].pulou;
            (pulou ? sem : com).push_back(agora);
            if (antes >= 0) ganhos.push_back(pulou ? antes - agora : agora - antes);
            antes = agora;
        }
        i = fim;
    }
    c.trocas = ganhos.size();
    c.pulando_mais_rapido = static_cast<size_t>(std::count_if(ganhos.begin(), ganhos.end(), [](float g) { return g > 0; }));
    c.com_ms = mediana(com);
    c.sem_ms = mediana(sem);
    c.ganho_ms = mediana(ganhos);
    return c;
}

}  // namespace arc
