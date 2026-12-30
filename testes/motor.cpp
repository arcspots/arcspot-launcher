// Repete um quadro gravado no motor próprio, fora do Windows, e compara com outra imagem.
//   motor quadro.arcq [-validar] [-ate N] [-vezes N] [-nucleos N] [-minimo %] [-saida imagem.ppm] [-contra imagem.ppm]
// Sem -contra, compara com a imagem que o jogo entregou.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../motor/motor.h"

namespace {

bool salvar(const char* arquivo, const arc::Imagem32& i) {
    std::FILE* f = std::fopen(arquivo, "wb");
    if (!f) return false;
    std::fprintf(f, "P6 %u %u 255\n", i.largura, i.altura);
    for (size_t p = 0; p < i.px.size(); p += 4) {
        const uint8_t t[] = {i.px[p + 2], i.px[p + 1], i.px[p]};
        std::fwrite(t, 1, 3, f);
    }
    return std::fclose(f) == 0;
}
arc::Imagem32 abrir(const char* arquivo) {
    arc::Imagem32 i;
    std::FILE* f = std::fopen(arquivo, "rb");
    if (!f) return i;
    if (std::fscanf(f, "P6 %u %u 255", &i.largura, &i.altura) == 2 && i.largura <= 16384 && i.altura <= 16384) {
        std::fgetc(f);
        i.px.resize(static_cast<size_t>(i.largura) * i.altura * 4);
        for (size_t p = 0; p < i.px.size(); p += 4) {
            uint8_t t[3] = {};
            if (std::fread(t, 1, 3, f) != 3) break;
            i.px[p] = t[2], i.px[p + 1] = t[1], i.px[p + 2] = t[0], i.px[p + 3] = 255;
        }
    }
    std::fclose(f);
    return i;
}
arc::Imagem32 mostrar(const arc::quadro_gravado::ImagemGravada& i) {
    return arc::abrir_pontos(i.largura, i.altura, i.formato, i.bytes.data(), i.por_linha);
}

}  // namespace

int main(int n, char** a) {
    const char *quadro = nullptr, *saida = nullptr, *contra = nullptr;
    bool validar = false;
    unsigned ate = 0, vezes = 1, nucleos = 1;
    double minimo = 0;
    for (int i = 1; i < n; ++i) {
        const std::string t = a[i];
        if (t == "-validar") validar = true;
        else if (t == "-ate" && i + 1 < n) ate = static_cast<unsigned>(std::atoi(a[++i]));
        else if (t == "-vezes" && i + 1 < n) vezes = static_cast<unsigned>(std::atoi(a[++i]));
        else if (t == "-nucleos" && i + 1 < n) nucleos = static_cast<unsigned>(std::atoi(a[++i]));
        else if (t == "-minimo" && i + 1 < n) minimo = std::atof(a[++i]);
        else if (t == "-saida" && i + 1 < n) saida = a[++i];
        else if (t == "-contra" && i + 1 < n) contra = a[++i];
        else quadro = a[i];
    }
    std::FILE* f = quadro ? std::fopen(quadro, "rb") : nullptr;
    if (!f) return std::printf("ERRO: sem o quadro\n"), 1;
    arc::Motor m;
    std::string erro = m.abrir(validar);
    if (erro.empty()) erro = m.carregar(f);
    std::fclose(f);
    if (!erro.empty()) return std::printf("ERRO: %s\n", erro.c_str()), 1;
    std::printf("Placa: %s, %.0f MB\n", m.placa().c_str(), static_cast<double>(m.memoria()) / 1048576);
    for (unsigned i = 0; i < vezes && erro.empty(); ++i) {
        arc::Tempo t;
        erro = m.repetir(t, ate, nucleos);
        std::printf("cpu %.2f ms, placa %.2f ms, total %.2f ms\n", t.cpu_ms, t.placa_ms, t.total_ms);
    }
    double conta = 0;
    for (const unsigned usa : {1u, nucleos}) {
        std::vector<double> contas(15);
        for (double& ms : contas) {
            if (erro.empty() && !ate) erro = m.ensaiar(ms, usa);
        }
        conta = arc::mediana(contas);
        std::printf("so a conta do motor, sem o driver, com %u nucleos: %.2f ms\n", usa, conta);
    }
    const arc::Numeros& q = m.numeros();
    std::printf("%u desenhos, %u etapas, %u pipelines, %u trocas de pipeline, %u de textura, %zu KB enviados, %u fatias\n", q.desenhos, q.etapas, q.pipelines,
                q.trocas_de_pipeline, q.trocas_de_textura, q.enviados / 1024, q.fatias);
    for (const std::string& p : m.problemas()) std::printf("PROBLEMA: %s\n", p.c_str());
    for (const std::string& p : m.conferencia()) std::printf("VULKAN: %s\n", p.c_str());
    if (!erro.empty()) return std::printf("ERRO: %s\n", erro.c_str()), 1;
    const arc::Imagem32 feita = mostrar(m.imagem(ate != 0));
    if (saida && !salvar(saida, feita)) return std::printf("ERRO: nao salvou a imagem\n"), 1;
    if (ate) return 0;
    const arc::Imagem32 certa = contra ? abrir(contra) : mostrar(m.gravacao().imagem);
    const arc::Diferenca d = arc::comparar(certa.px, feita.px, nullptr);
    std::printf("Imagem: %.3f%% iguais, %.3f%% ate 2, maior %d, %.1f dB\n", d.iguais, d.proximos, d.maior, d.psnr);
    return d.comparou && d.proximos >= minimo && m.problemas().empty() && m.conferencia().empty() ? 0 : 3;
}
