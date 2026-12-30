// O livro de materiais: os pipelines que o jogo já usou, para o motor preparar antes de precisar deles outra vez.
//
// É um arquivo só do computador de quem joga (arcspot\motor_materiais.bin): dentro dele há shaders do jogo. Cada
// registro entra no fim, com a sua soma. Se o jogo fechar no meio de uma escrita, só o último se perde.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace arc {

using Palavras = std::vector<uint32_t>;

inline uint64_t marca_de(const uint32_t* p, size_t n, uint64_t h = 14695981039346656037ull) {  // FNV-1a
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 1099511628211ull;
    return h ^ h >> 32;
}

class Livro {
public:
    static constexpr size_t kReceitas = 3000;  // mais do que isso pesa na memória do jogo, que tem 32 bits
    Livro() = default;
    Livro(const Livro&) = delete;
    Livro& operator=(const Livro&) = delete;
    ~Livro() { fechar(); }

    // Fica com o arquivo, já aberto para ler e escrever. `dono` diz de que placa e de que motor ele é: o de outro não
    // serve, e recomeça. Falso se o que havia foi jogado fora.
    bool abrir(FILE* f, const Palavras& dono) {
        f_ = f;
        const uint64_t de_quem = marca_de(dono.data(), dono.size());
        uint32_t comeco[4] = {};  // o nome, a edição, quem é o dono, e se caiu preparando
        const bool havia = std::fread(comeco, 4, 4, f_) == 4;
        const bool serve = havia && comeco[0] == kNome && comeco[2] == uint32_t(de_quem) && !comeco[3];
        semente_ = marca_de(&comeco[1], 1, de_quem);
        long em = 16;
        while (serve) {
            uint32_t c[4];  // o que é, quantas palavras, e a soma
            if (std::fread(c, 4, 4, f_) != 4 || c[1] > (1u << 20)) break;
            Palavras p(c[1]);
            if (!p.empty() && std::fread(p.data(), 4, p.size(), f_) != p.size()) break;
            const uint64_t s = soma(c[0], p);
            if (c[2] != uint32_t(s) || c[3] != uint32_t(s >> 32)) break;
            em += 16 + 4 * static_cast<long>(p.size());
            if (c[0] == kConteudo) conteudos.emplace(marca_de(p.data(), p.size()), std::move(p));
            else receitas.push_back(std::move(p));
        }
        const bool cheio = receitas.size() >= kReceitas;
        if (!serve || cheio) {
            // Outra edição: o que sobrar da antiga, depois do fim da nova, tem a soma errada e não é lido.
            const uint32_t edicao = std::max(static_cast<uint32_t>(std::time(nullptr)), comeco[1] + 1);
            const uint32_t novo[4] = {kNome, edicao, uint32_t(de_quem), 0};
            semente_ = marca_de(&edicao, 1, de_quem);
            std::rewind(f_);
            std::fwrite(novo, 4, 4, f_);
            if (cheio) receitas.erase(receitas.begin(), receitas.end() - kReceitas / 2);  // ficam as mais novas
            for (const auto& c : conteudos) por(kConteudo, c.second);
            for (const Palavras& r : receitas) por(kReceita, r);
        } else {
            std::fseek(f_, em, SEEK_SET);
        }
        std::fflush(f_);
        for (const auto& c : conteudos) escritos_.insert(c.first);
        for (const Palavras& r : receitas) escritos_.insert(marca_de(r.data(), r.size()));
        quantas_ = receitas.size();
        return serve || !havia;
    }
    // Um shader ou um formato de vértice. A marca dele é a marca_de() destas palavras.
    void conteudo(const Palavras& p) {
        if (f_ && quantas_ < kReceitas && escritos_.insert(marca_de(p.data(), p.size())).second) por(kConteudo, p);
    }
    void receita(const Palavras& p) {
        if (!f_ || quantas_ >= kReceitas || !escritos_.insert(marca_de(p.data(), p.size())).second) return;
        ++quantas_;
        por(kReceita, p);
        std::fflush(f_);
    }
    // Enquanto as receitas do livro são preparadas. Se o programa cair aí, a próxima vez começa um livro novo.
    void preparando(bool sim) {
        if (!f_) return;
        const long em = std::ftell(f_);
        const uint32_t n = sim;
        std::fseek(f_, 12, SEEK_SET);
        std::fwrite(&n, 4, 1, f_);
        std::fseek(f_, em, SEEK_SET);
        std::fflush(f_);
    }
    void fechar() {
        if (f_) std::fclose(f_);
        f_ = nullptr;
    }

    std::unordered_map<uint64_t, Palavras> conteudos;  // o que havia ao abrir; quem usa pode esvaziar depois
    std::vector<Palavras> receitas;

private:
    static constexpr uint32_t kNome = 0x4D435241, kConteudo = 1, kReceita = 2;  // "ARCM"
    uint64_t soma(uint32_t tipo, const Palavras& p) const { return marca_de(p.data(), p.size(), semente_ + tipo); }
    void por(uint32_t tipo, const Palavras& p) {
        const uint64_t s = soma(tipo, p);
        const uint32_t c[4] = {tipo, static_cast<uint32_t>(p.size()), uint32_t(s), uint32_t(s >> 32)};
        std::fwrite(c, 4, 4, f_);
        if (!p.empty()) std::fwrite(p.data(), 4, p.size(), f_);
    }
    FILE* f_ = nullptr;
    uint64_t semente_ = 0;
    size_t quantas_ = 0;
    std::unordered_set<uint64_t> escritos_;
};

}  // namespace arc
