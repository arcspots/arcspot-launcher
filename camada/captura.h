// Gravar um quadro inteiro do jogo: cada pedido ao Direct3D, na ordem, e tudo que eles usam
// (texturas, vértices, shaders e o que já estava na placa). O ArcspotRepetir redesenha esse quadro
// sem o jogo, sempre igual, para medir e conferir cada mudança nossa na mesma cena.
//
// Como funciona: entre um Present e o seguinte, a capa usa uma terceira tabela de funções. Cada
// função dela faz o pedido de verdade e o anota. O conteúdo de cada recurso é lido na primeira vez
// que um desenho o usa. O jogo para por alguns segundos, só nesse quadro.
#pragma once
#include <windows.h>
#include <d3d9.h>

#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "capa.h"
#include "gravacao.h"

namespace arc {

// Escreve o arquivo aos poucos, com outro nome até ficar pronto.
class EscritorDeQuadro {
public:
    ~EscritorDeQuadro() { desistir(); }
    bool abrir(const std::wstring& caminho);
    void bloco(uint32_t tipo, size_t tamanho);
    void bytes(const void* p, size_t n);
    bool terminar();  // falso se algo não foi gravado; aí não sobra arquivo pela metade
    void desistir();
    uint64_t escritos() const { return escritos_; }
    bool aberto() const { return arquivo_ != nullptr; }

private:
    void descarregar();
    HANDLE arquivo_ = nullptr;
    std::wstring caminho_;
    std::vector<uint8_t> espera_;
    uint64_t escritos_ = 0;
    bool ok_ = true;
};

class Captura {
public:
    // Tudo na thread que entrega os quadros. `tela` é onde o jogo desenha o quadro pronto.
    bool comecar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const std::string& textos);
    // O quadro acabou: guarda a imagem que o jogo fez e fecha o arquivo. Falso se não deu.
    bool terminar();
    void cancelar(const char* motivo);
    bool gravando() const { return gravando_.load(std::memory_order_acquire); }

    // O último quadro gravado.
    uint32_t desenhos() const { return desenhos_; }
    uint64_t bytes() const { return bytes_; }
    size_t avisos() const { return avisos_.size(); }

    // ---- usado pelas funções da tabela
    bool minha();  // este pedido é para gravar?
    // Roda `f` sem deixar uma falha nossa (falta de memória) chegar ao jogo.
    template <class F>
    void tentar(F f) {
        if (!gravando()) return;
        try {
            f();
        } catch (...) {
            cancelar("faltou memoria");
        }
    }
    template <class... A>
    void anotar(int funcao, A... a) {
        pacote_.limpar();
        pacote_.por(a...);
        soltar_pacote(static_cast<uint32_t>(funcao));
    }
    quadro_gravado::Pacote& novo_pacote() {
        pacote_.limpar();
        return pacote_;
    }
    void soltar_pacote(uint32_t tipo);
    void anotar_alvo(DWORD i, const quadro_gravado::Superficie& s);
    void avisar(const std::string& o_que) { ++avisos_[o_que]; }

    uint32_t id_de(IDirect3DBaseTexture9* t);
    uint32_t id_de(IDirect3DVertexBuffer9* b);
    uint32_t id_de(IDirect3DIndexBuffer9* b);
    uint32_t id_de(IDirect3DVertexDeclaration9* f);
    uint32_t id_de(IDirect3DVertexShader9* s);
    uint32_t id_de(IDirect3DPixelShader9* s);
    quadro_gravado::Superficie superficie(IDirect3DSurface9* s);

    // Antes de um desenho: o que ele lê e onde ele escreve precisa estar gravado.
    void antes_de_desenhar();
    void ler_vertices(int64_t primeiro, uint32_t quantos, bool com_indices);
    void ler_indices(uint32_t primeiro, uint32_t quantos);
    void contar_desenho() { ++desenhos_; }
    void antes_de_limpar(DWORD quantos, DWORD o_que);
    // A superfície vai ser lida, ou escrita. Escrita por inteiro, o que havia antes não importa.
    void vai_usar(const quadro_gravado::Superficie& s, bool apaga_tudo);
    void textura_trocada(DWORD lugar, uint32_t id);
    void alvo_trocado(DWORD i, const quadro_gravado::Superficie& s);
    void profundidade_trocada(const quadro_gravado::Superficie& s);
    void conteudo_trocado(void* recurso);
    void estado(uint32_t qual, DWORD valor);
    void vista_trocada();
    void buffers_soltos(bool indices_tambem);
    quadro_gravado::Ligacoes ligacoes;

private:
    struct Registro {
        uint32_t id = 0;
        quadro_gravado::Recurso r = {};
        IUnknown* objeto = nullptr;
        std::vector<bool> gravada;     // por face e nível
        bool toda = false;             // nada mais a gravar
        std::vector<uint8_t> copia;    // de um buffer que o jogo reescreve no meio do quadro
    };
    using Alvo = quadro_gravado::Superficie;

    Registro* novo(void* chave, IUnknown* objeto, quadro_gravado::Recurso r, const void* extra, size_t n);
    Registro* achar(uint32_t id) { return id ? &registros_[id - 1] : nullptr; }
    void gravar_textura(Registro& r);
    void gravar_volume(Registro& r);
    void gravar_parte(Registro& r, uint32_t face, uint32_t nivel);
    bool gravar_pontos(Registro& r, uint32_t face, uint32_t nivel, IDirect3DSurface9* s);
    IDirect3DSurface9* parte(Registro& r, uint32_t face, uint32_t nivel);
    IDirect3DSurface9* folha(UINT largura, UINT altura, D3DFORMAT formato);
    IDirect3DTexture9* molde(const quadro_gravado::Recurso& r);
    bool le_comprimidas();
    void conteudo(uint32_t id, uint32_t face, uint32_t nivel, uint32_t linhas, uint32_t por_linha, const void* p, size_t passo);
    template <class B>
    uint32_t buffer(B* b, quadro_gravado::Recurso r);
    void comparar_faixa(uint32_t id, uint64_t de, uint64_t ate);
    bool lembrar(uint32_t tipo);
    void gravar_alvos();
    void gravar_ajustes();
    void conferir_ajustes();
    void gravar_imagem();
    void soltar();

    std::atomic<bool> gravando_{false};
    DWORD thread_ = 0;
    IDirect3DDevice9* d_ = nullptr;
    IDirect3DSurface9* tela_ = nullptr;
    EscritorDeQuadro escritor_;
    quadro_gravado::Pacote pacote_;
    std::deque<Registro> registros_;              // o id é a posição mais um
    std::unordered_map<void*, uint32_t> ids_;
    std::unordered_map<void*, Alvo> superficies_;
    std::vector<IUnknown*> seguros_;              // superfícies seguras até o fim, para o endereço não ser reusado
    IDirect3DSurface9* folha_ = nullptr;
    D3DSURFACE_DESC folha_desc_ = {};
    IDirect3DTexture9* molde_ = nullptr;
    quadro_gravado::Recurso molde_de_ = {};
    int le_comprimidas_ = -1;                     // -1 enquanto não provou
    uint32_t texturas_[20] = {};
    Alvo alvos_[4] = {}, profundidade_ = {};
    bool conferir_texturas_ = true, conferir_alvos_ = true;
    std::map<std::string, uint32_t> avisos_;
    std::map<uint32_t, DWORD> estados_;           // o que o jogo ajustou, para conferir no fim
    std::unordered_map<uint64_t, std::vector<uint8_t>> espelho_;  // todos os ajustes, como a gravação os conhece
    uint32_t fvf_ = 0;                            // o do último SetFVF, se nada o trocou
    bool conferindo_ = false;                     // só o que não bate com o espelho vai para o arquivo
    uint32_t por_fora_ = 0;                       // ajustes que mudaram sem o jogo pedir ao device
    std::string textos_;
    uint32_t desenhos_ = 0;
    uint64_t bytes_ = 0;
    std::atomic<uint32_t> outras_{0};             // pedidos de outras threads, que não são gravados
};

Captura& captura();

// As funções da tabela da captura. As que não estão aqui só são contadas.
const std::vector<Nossa>& funcoes_da_captura();
extern std::atomic<uint32_t> g_passaram_direto[kFuncoesDoDevice];

const std::wstring& arquivo_do_quadro();

}  // namespace arc
