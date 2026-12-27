// Redesenhar um quadro gravado, num device nosso, sem o jogo.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <string>
#include <unordered_map>
#include <vector>

#include "leitura.h"

namespace arc {

struct Tempo {
    double cpu_ms = 0;    // fazer todos os pedidos
    double placa_ms = -1; // da primeira à última marca da placa; negativo se ela não informa
    double total_ms = 0;  // do primeiro pedido até a placa terminar
};

struct Imagem32 {  // B, G, R, X
    uint32_t largura = 0, altura = 0;
    std::vector<uint8_t> px;
    bool vazia() const { return px.empty(); }
};
Imagem32 abrir_pontos(uint32_t largura, uint32_t altura, uint32_t formato, const uint8_t* p, size_t passo);

class Repetidor {
public:
    ~Repetidor();
    // `dll`: a d3d9.dll a usar (a do Windows, ou a vulkan.dll do FusionFix).
    std::string abrir(const std::wstring& dll);
    std::string carregar(const std::wstring& arquivo);
    // Desenha o quadro uma vez, do mesmo ponto de partida. `sem_repetidos` pula os pedidos à toa;
    // `ate` para depois de tantos desenhos (0 é o quadro inteiro); `pular` diz, por pedido, o que deixar de fora.
    Tempo repetir(bool sem_repetidos, uint32_t ate = 0, const std::vector<uint8_t>* pular = nullptr);
    Imagem32 imagem(bool do_alvo_atual = false);

    const quadro_gravado::Gravacao& gravacao() const { return g_; }
    const std::string& placa() const { return placa_; }
    const std::vector<std::string>& problemas() const { return problemas_; }
    size_t memoria() const { return memoria_; }

private:
    struct Objeto {
        IUnknown* p = nullptr;
        std::vector<IDirect3DSurface9*> partes;  // por face e nível
    };
    // Como estava um alvo quando o quadro começou.
    struct Antes {
        IDirect3DSurface9 *folha, *alvo;
    };

    std::string criar_device(const quadro_gravado::Recurso& tela);
    void criar(const quadro_gravado::Recurso& r, const uint8_t* extra, size_t n);
    void encher(const quadro_gravado::Conteudo& c, const uint8_t* p);
    void terminar_textura();
    void criar_versoes();
    IUnknown* objeto(uint32_t id) const;
    template <class T>
    T* como(uint32_t id) const { return static_cast<T*>(objeto(id)); }
    IDirect3DSurface9* superficie(const uint8_t* p) const;
    void executar(const std::vector<quadro_gravado::Pedido>& lista, bool sem_repetidos, uint32_t ate, const std::vector<uint8_t>* pular);
    void esperar(IDirect3DQuery9* q, void* resposta, DWORD tamanho);
    void problema(const std::string& t);

    HMODULE dll_ = nullptr;
    HWND janela_ = nullptr;
    IDirect3D9* d3d_ = nullptr;
    IDirect3DDevice9* d_ = nullptr;
    std::string placa_;
    quadro_gravado::Gravacao g_;
    std::vector<Objeto> objetos_;
    std::unordered_map<uint32_t, IUnknown*> versoes_;
    std::vector<Antes> antes_;
    IDirect3DBaseTexture9* enchendo_ = nullptr;  // na memória comum, até todos os níveis chegarem
    uint32_t enchendo_id_ = 0;
    IDirect3DSurface9* tela_ = nullptr;
    IDirect3DQuery9 *acabou_ = nullptr, *inicio_ = nullptr, *fim_ = nullptr, *frequencia_ = nullptr, *disjunto_ = nullptr;
    std::vector<std::string> problemas_;
    size_t memoria_ = 0;
};

}  // namespace arc
