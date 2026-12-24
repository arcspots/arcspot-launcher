// O painel de FPS.
#pragma once
#include <cstdio>

#include "desenho.h"
#include "quadros.h"

namespace arc {

struct Painel {
    Resumo resumo;
    float camada_ms = 0;  // quanto tempo a nossa própria camada gasta por quadro
    float fps_agora = 0;    // o do último segundo; os outros números são dos últimos 5
    float efeitos_ms = -1;  // quanto os efeitos gastam na placa; negativo se estão desligados
    bool com_efeitos = true;  // com a escala, `efeitos_ms` é da ampliação, com ou sem os efeitos junto
    std::string escala;       // "1600x900 > 1920x1080"; vazio sem a escala
    bool raio_x = false;    // os números do raio-x estão em `resumo`
    std::string aviso;    // mensagem curta, some sozinha
    std::string versao;
};

inline uint32_t cor_do_tempo(float ms) {
    if (ms <= 17.5f) return paleta::kVerde;  // 60 FPS ou quase
    if (ms <= 34.0f) return paleta::kAmarelo;  // 30 FPS ou mais
    return paleta::kVermelho;
}

inline std::vector<Retangulo> montar_painel(const Painel& p, const std::vector<Quadro>& quadros, unsigned altura_tela) {
    const float z = escala(altura_tela);
    const float margem = 8 * z, x = 2 * margem, largura = 190 * z;
    const float topo = 30 * z;  // abaixo do contador de FPS do FusionFix, para ver os dois
    std::vector<Retangulo> r;
    r.reserve(1200);
    r.push_back({margem, topo, largura + 2 * margem, 0, paleta::kFundo});  // a altura entra no fim
    float y = topo + margem;
    char t[96];
    auto linha = [&](uint32_t tinta, float ponto) {
        escrever(r, x, y, ponto, tinta, t);
        y += 11 * ponto;
    };

    const float fps = p.fps_agora > 0 ? p.fps_agora : p.resumo.fps;
    std::snprintf(t, sizeof t, "%.0f FPS", fps);
    linha(cor_do_tempo(fps > 0 ? 1000 / fps : 0), 2 * z);
    std::snprintf(t, sizeof t, "1%% LOW %.0f FPS", p.resumo.um_porcento);
    linha(paleta::kTexto, z);
    std::snprintf(t, sizeof t, "QUADRO %.1f MS  ESPERA %.1f MS", p.resumo.total_ms, p.resumo.espera_ms);
    linha(paleta::kTexto, z);
    std::snprintf(t, sizeof t, "CAMADA ARCSPOT %s  %.2f MS", p.versao.c_str(), p.camada_ms);
    linha(paleta::kFraco, z);
    if (!p.escala.empty()) {
        std::string e = "ESCALA " + p.escala;
        for (char& c : e) c = c == 'x' ? 'X' : c;
        std::snprintf(t, sizeof t, "%s", e.c_str());
        linha(paleta::kFraco, z);
    }
    if (p.efeitos_ms >= 0) {
        const char* nome = p.escala.empty() ? "EFEITOS NA PLACA" : p.com_efeitos ? "AMPLIAR+EFEITOS" : "AMPLIAR NA PLACA";
        std::snprintf(t, sizeof t, "%s %.2f MS", nome, p.efeitos_ms);
        linha(paleta::kFraco, z);
    }
    if (p.raio_x) {
        // Em amarelo, para se ver que são do raio-x.
        std::snprintf(t, sizeof t, "CHAMADAS %.0f  DESENHOS %.0f", std::max(0.f, p.resumo.chamadas),
                      std::max(0.f, p.resumo.desenhos));
        linha(paleta::kAmarelo, z);
        if (p.resumo.dentro_ms >= 0 && p.resumo.total_ms > 0) {
            std::snprintf(t, sizeof t, "DENTRO DO DIRECTX %.1f MS  %.0f%%", p.resumo.dentro_ms,
                          100 * p.resumo.dentro_ms / p.resumo.total_ms);
        } else {
            std::snprintf(t, sizeof t, "DENTRO DO DIRECTX: MEDINDO");
        }
        linha(paleta::kAmarelo, z);
    }

    // Gráfico: um quadro por coluna, 50 ms de altura, riscos em 60 e 30 FPS.
    const float altura = 40 * z, teto = 50;
    constexpr size_t kColunas = 95;
    const size_t n = std::min(kColunas, quadros.size());
    for (size_t i = 0; i < n; ++i) {
        const float ms = quadros[quadros.size() - n + i].total_ms;
        const float h = std::max(z, altura * std::min(ms, teto) / teto);
        r.push_back({x + static_cast<float>(kColunas - n + i) * 2 * z, y + altura - h, 2 * z, h, cor_do_tempo(ms)});
    }
    for (float alvo : {1000.f / 60, 1000.f / 30}) r.push_back({x, y + altura * (1 - alvo / teto), largura, z, paleta::kLinha});
    y += altura + margem;

    if (!p.aviso.empty()) {
        escrever(r, x, y, z, paleta::kTexto, p.aviso);
        y += 11 * z;
    }
    r[0].a = y - topo;
    return r;
}

// Durante uma medição só aparece um quadradinho vermelho: medir não pode pesar no que está sendo medido.
inline std::vector<Retangulo> montar_sinal_de_medicao(unsigned altura_tela) {
    const float z = escala(altura_tela);
    return {{8 * z, 30 * z, 7 * z, 7 * z, 0xFFEF4444}};
}

}  // namespace arc
