// A capa: um objeto nosso que o jogo usa no lugar do verdadeiro.
//
// Nada que outros programas enxergam é alterado. Steam, FusionFix e gravadores de tela também se
// penduram no Present. Quando trocávamos a tabela de funções que todos compartilham, um deles
// encontrou a nossa função, pendurou-se nela e as duas passaram a se chamar sem fim.
#pragma once
#include <windows.h>

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <vector>

namespace arc {

// O jogo usa a capa achando que é o objeto do Direct3D. As funções que interessam são nossas;
// todas as outras são pontes que põem o verdadeiro no lugar da capa e seguem para ele.
struct Capa {
    void** tabela;     // primeiro: é onde quem chama procura as funções
    void* verdadeiro;  // segundo: as pontes buscam aqui
    void** base;       // a tabela com que foi feita; `tabela` pode estar trocada pela do raio-x
};
static_assert(sizeof(void*) == 4 && offsetof(Capa, verdadeiro) == 4, "as pontes sao codigo de 32 bits");

struct Nossa {
    int posicao;
    void* funcao;
};

// Uma tabela cheia de pontes, com as nossas funções por cima. Nula se faltar memória.
// Com `contar`, cada ponte soma 1 em contar[posição] antes de seguir: é a tabela do raio-x.
void** fazer_tabela(int total, const std::vector<Nossa>& nossas, std::atomic<uint32_t>* contar = nullptr);

// Faz todas as capas feitas com `base` usarem `nova` (ou voltarem a `base`, se nula). Quem está
// no meio de uma chamada termina normalmente: as duas tabelas continuam existindo.
void trocar_tabelas(void** base, void** nova);

// Devolve sempre a mesma capa para o mesmo objeto. Se não der para fazer uma, devolve o próprio
// objeto: o jogo segue normal, só sem a camada.
void* vestir(void* verdadeiro, void** tabela);

template <class T>
T* vestir_como(T* verdadeiro, void** tabela) {
    return static_cast<T*>(vestir(verdadeiro, tabela));
}

template <class T>
T* dentro(Capa* capa) {
    return static_cast<T*>(capa->verdadeiro);
}

}  // namespace arc
