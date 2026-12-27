// Conta de tempo dos quadros. Não depende do Windows, então dá para testar em qualquer lugar.
#pragma once
#include <algorithm>
#include <cstddef>
#include <vector>

namespace arc {

struct Quadro {
    float total_ms;          // de um quadro pronto até o próximo
    float espera_ms;         // parado dentro do Present: placa de vídeo ou vsync
    float camada_ms = 0;     // o que a nossa camada gastou do processador
    float efeitos_ms = -1;   // o que os efeitos gastaram da placa; negativo se ainda não há resposta
    bool com_efeitos = false;
    bool com_escala = false;  // o jogo desenhou menor e a camada ampliou
    // Do que o F9 está comparando: o reflexo da água ou as sombras fora do mapa.
    bool podia_pular = false;  // havia o que pular, mesmo se foi desenhado para comparar
    bool pulou = false;
    // Do raio-x; negativos quando ele estava desligado.
    float chamadas = -1;     // chamadas do jogo ao device
    float desenhos = -1;
    float dentro_ms = -1;    // tempo do processador dentro do DirectX, nas funções com relógio
};

struct Resumo {
    float fps = 0;        // quadros dividido pelo tempo (não é média de FPS)
    float total_ms = 0;
    float espera_ms = 0;
    float um_porcento = 0;  // "1% low": 99% dos quadros foram pelo menos rápidos assim
    float camada_ms = 0;
    float efeitos_ms = -1;  // média só dos quadros com efeitos; negativo se não houve nenhum
    float chamadas = -1, desenhos = -1, dentro_ms = -1;  // média só dos quadros com raio-x
    float duracao_s = 0;
    size_t quadros = 0;
};

inline Resumo resumir(const std::vector<Quadro>& q) {
    Resumo r;
    r.quadros = q.size();
    if (q.empty()) return r;
    double total = 0, espera = 0, camada = 0, efeitos = 0, chamadas = 0, desenhos = 0, dentro = 0;
    size_t com_efeitos = 0, com_raio_x = 0, com_relogio = 0;
    std::vector<float> tempos;
    tempos.reserve(q.size());
    for (const Quadro& x : q) {
        total += x.total_ms;
        espera += x.espera_ms;
        camada += x.camada_ms;
        if (x.efeitos_ms >= 0) {
            efeitos += x.efeitos_ms;
            ++com_efeitos;
        }
        if (x.chamadas >= 0) {
            chamadas += x.chamadas;
            desenhos += x.desenhos;
            ++com_raio_x;
        }
        if (x.dentro_ms >= 0) {
            dentro += x.dentro_ms;
            ++com_relogio;
        }
        tempos.push_back(x.total_ms);
    }
    if (total <= 0) return r;
    const double n = static_cast<double>(q.size());
    r.duracao_s = static_cast<float>(total / 1000);
    r.total_ms = static_cast<float>(total / n);
    r.espera_ms = static_cast<float>(espera / n);
    r.camada_ms = static_cast<float>(camada / n);
    if (com_efeitos) r.efeitos_ms = static_cast<float>(efeitos / static_cast<double>(com_efeitos));
    if (com_raio_x) {
        r.chamadas = static_cast<float>(chamadas / static_cast<double>(com_raio_x));
        r.desenhos = static_cast<float>(desenhos / static_cast<double>(com_raio_x));
    }
    if (com_relogio) r.dentro_ms = static_cast<float>(dentro / static_cast<double>(com_relogio));
    r.fps = static_cast<float>(1000 * n / total);
    const size_t p = std::min(q.size() - 1, q.size() * 99 / 100);
    std::nth_element(tempos.begin(), tempos.begin() + static_cast<std::ptrdiff_t>(p), tempos.end());
    if (tempos[p] > 0) r.um_porcento = 1000 / tempos[p];
    return r;
}

// Guarda os últimos quadros para o painel e todos eles enquanto uma medição roda.
class Medidor {
public:
    static constexpr float kJanelaMs = 5000;    // o 1% low e o gráfico do painel olham os últimos 5 s,
    static constexpr float kAgoraMs = 1000;     // o FPS grande só o último segundo, para reagir rápido,
    static constexpr float kAtualizaMs = 250;   // e os números trocam 4 vezes por segundo
    static constexpr size_t kMaximo = 1000000;  // horas de medição; só para não crescer sem fim

    void quadro(Quadro q) {
        janela_.push_back(q);
        soma_ += q.total_ms;
        while (janela_.size() > 1 && soma_ - janela_.front().total_ms >= kJanelaMs) {
            soma_ -= janela_.front().total_ms;
            janela_.erase(janela_.begin());
        }
        desde_ += q.total_ms;
        if (desde_ >= kAtualizaMs || resumo_.quadros == 0) {
            resumo_ = resumir(janela_);
            fps_agora_ = fps_dos_ultimos(kAgoraMs);
            desde_ = 0;
        }
        if (gravando_ && gravados_.size() < kMaximo) {
            gravados_.push_back(q);
        }
    }

    const Resumo& resumo() const { return resumo_; }
    float fps_agora() const { return fps_agora_; }
    const std::vector<Quadro>& janela() const { return janela_; }

    bool gravando() const { return gravando_; }
    void comecar() {
        gravados_.clear();
        gravando_ = true;
    }
    std::vector<Quadro> parar() {
        gravando_ = false;
        return std::move(gravados_);
    }

private:
    float fps_dos_ultimos(float ms) const {
        double soma = 0;
        size_t n = 0;
        for (auto q = janela_.rbegin(); q != janela_.rend() && soma < ms; ++q, ++n) soma += q->total_ms;
        return soma > 0 ? static_cast<float>(1000 * static_cast<double>(n) / soma) : 0;
    }

    std::vector<Quadro> janela_, gravados_;
    double soma_ = 0;
    float desde_ = 0, fps_agora_ = 0;
    Resumo resumo_;
    bool gravando_ = false;
};

}  // namespace arc
