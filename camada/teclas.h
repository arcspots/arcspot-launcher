#pragma once
#include <windows.h>

#include <string>

namespace arc {

inline std::string nome_da_tecla(int codigo) {
    const bool funcao = codigo >= VK_F1 && codigo <= VK_F12;
    return funcao ? "F" + std::to_string(codigo - VK_F1 + 1) : "TECLA " + std::to_string(codigo);
}

// Uma tecla de função. Só vale com o jogo na frente.
class Tecla {
public:
    explicit Tecla(int codigo) : codigo_(codigo) {}

    std::string nome() const { return nome_da_tecla(codigo_); }

    // Verdadeiro no instante em que a tecla desce e, se `repete`, de novo enquanto ela fica
    // apertada: a primeira repetição depois de 400 ms e as outras a cada 60 ms.
    bool apertou(bool jogo_na_frente, double agora, bool repete = false) {
        const bool baixa = jogo_na_frente && (GetAsyncKeyState(codigo_) & 0x8000) != 0;
        const bool desceu = baixa && !abaixada_;
        abaixada_ = baixa;
        if (desceu) {
            proxima_ = agora + 400;
            return true;
        }
        if (!baixa || !repete || agora < proxima_) return false;
        proxima_ = agora + 60;
        return true;
    }

private:
    int codigo_;
    bool abaixada_ = false;
    double proxima_ = 0;
};

}  // namespace arc
