// O que o usuário escolhe nos efeitos. Zero deixa a imagem como o jogo fez.
#pragma once

namespace arc {

struct Ajustes {
    bool ligado = false;
    int nitidez = 40;  // de 0 a 100; os outros vão de -100 a 100
    int brilho = 5;
    int contraste = 10;
    int saturacao = 10;

    bool operator==(const Ajustes& o) const {
        return ligado == o.ligado && nitidez == o.nitidez && brilho == o.brilho && contraste == o.contraste &&
               saturacao == o.saturacao;
    }
    bool operator!=(const Ajustes& o) const { return !(*this == o); }
};

// Um por linha do menu e por linha da seção [efeitos] do arcspot.ini.
struct Controle {
    const char* nome;          // como aparece no menu
    const wchar_t* chave;      // como fica no arquivo
    int Ajustes::*valor;
    int minimo, maximo;
};
constexpr Controle kControles[] = {
    {"NITIDEZ", L"nitidez", &Ajustes::nitidez, 0, 100},
    {"BRILHO", L"brilho", &Ajustes::brilho, -100, 100},
    {"CONTRASTE", L"contraste", &Ajustes::contraste, -100, 100},
    {"SATURACAO", L"saturacao", &Ajustes::saturacao, -100, 100},
};

}  // namespace arc
