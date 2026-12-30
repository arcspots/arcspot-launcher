// A camada inteira, do jeito que o jogo usa: entra no programa, cria a placa e entrega quadros.
// O jogo, o Windows e a placa são de mentira (pasta falso).
#include <algorithm>
#include <cmath>
#include <deque>
#include <filesystem>
#include <set>

#include "../camada/ajustes.h"
#include "../camada/capa.h"
#include "../camada/captura.h"
#include "../camada/escala.h"
#include "../camada/funcoes_d3d9.h"
#include "../camada/raio_x.h"
#include "../camada/reflexo.h"
#include "../camada/processador.h"
#include "../camada/sombras.h"
#include "../camada/versao.h"
#include "falso/jogo_falso.h"

namespace fs = std::filesystem;

namespace {

std::string pasta() { return g_falso.pasta + "/arcspot/"; }
std::string registro() { return ler_arquivo(pasta() + "camada.log"); }
std::string ultima_medicao() {
    std::istringstream f(ler_arquivo(pasta() + "medicoes.csv"));
    std::string linha, ultima;
    while (std::getline(f, linha)) ultima = linha;
    if (!ultima.empty() && ultima.back() == '\r') ultima.pop_back();
    return ultima;
}

// O jogo já com a camada dentro.
struct Jogo {
    ProgramaFalso programa;
    IDirect3D9* d3d = nullptr;
    IDirect3DDevice9* device = nullptr;
    D3DPRESENT_PARAMETERS pp = {};
    Placa* placa = nullptr;
    int desenhos = 0, ajustes = 0;  // o que o "jogo" pede à placa em cada quadro
    bool etapas = false;            // metade dos desenhos num alvo de sombra, metade na tela
    int no_mapa = 0, na_agua = 0, em_dois_alvos = 0;   // desenhos da cidade no mapa do reflexo, e da água que lê ele
    int antes_de_trocar = 0;        // desenhos no começo do quadro, antes da primeira troca de alvo

    Jogo() {
        programa.importar({{"Direct3DCreate9", reinterpret_cast<void*>(&create9_do_outro_mod)},
                           {"Direct3DCreate9Ex", reinterpret_cast<void*>(&create9ex_do_outro_mod)}});
        programa.abrir();
        d3d = reinterpret_cast<decltype(&create9_do_outro_mod)>(*programa.lista(1))(32);
    }
    void criar(UINT largura = 1920, UINT altura = 1080) {
        g_d3d.largura = largura;
        g_d3d.altura = altura;
        pp.PresentationInterval = 1;
        EXIGE(d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &pp, &device) == D3D_OK);
        placa = g_d3d.ultima;
    }
    // Entrega quadros e confere, em cada um, que o jogo recebeu a placa exatamente como deixou.
    void quadros(int n, double ms = 16) {
        for (int i = 0; i < n; ++i) {
            g_falso.relogio_ms += ms;
            for (int k = 0; k < ajustes; ++k) device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(200), 1200);
            for (int k = 0; k < antes_de_trocar; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
            if (no_mapa) {
                device->SetRenderTarget(0, &placa->mapa.face);
                if (em_dois_alvos) device->SetRenderTarget(1, &placa->outro_alvo);
                for (int k = 0; k < em_dois_alvos; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
                if (em_dois_alvos) device->SetRenderTarget(1, nullptr);
                for (int k = em_dois_alvos; k < no_mapa; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
                device->SetRenderTarget(0, &placa->tela);
                device->SetTexture(1, &placa->mapa);  // e fica ligado o resto do quadro, como no GTA IV
                device->SetPixelShader(&placa->ps_seco);
                device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
                device->SetPixelShader(&placa->ps_da_agua);
                for (int k = 0; k < na_agua; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
                device->SetPixelShader(&placa->ps_seco);
                device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
            }
            if (etapas) device->SetRenderTarget(0, &placa->sombra);
            for (int k = 0; k < desenhos / 2; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
            if (etapas) device->SetRenderTarget(0, &placa->tela);
            for (int k = desenhos / 2; k < desenhos; ++k) device->DrawIndexedPrimitive(D3DPRIMITIVETYPE_ZERO, 0, 0, 3, 0, 1);
            const Ajuste antes = placa->ajuste;
            const int refs = placa->refs;
            EXIGE(device->Present(nullptr, nullptr, nullptr, nullptr) == placa->resposta);
            // Durante a gravação de um quadro, a camada segura o que o jogo usa, só até o próximo Present.
            const bool segurando = arc::captura().gravando();
            EXIGE(placa->ajuste == antes && (segurando || placa->referencias_em_dia()) && placa->refs == refs);
        }
    }
    void apertar(int tecla, int vezes = 1) {
        for (int i = 0; i < vezes; ++i) {
            g_falso.teclas[tecla] = true;
            quadros(1);
            g_falso.teclas[tecla] = false;
            quadros(1);
        }
    }
    void reset(UINT largura, UINT altura) {
        pp.BackBufferWidth = largura;
        pp.BackBufferHeight = altura;
        EXIGE(device->Reset(&pp) == D3D_OK);
        EXIGE(g_na_placa == 0);
    }
};
Jogo& jogo() {
    static Jogo j;
    return j;
}

arc::Capa* capa_de(IDirect3DDevice9* d) { return reinterpret_cast<arc::Capa*>(d); }

uint32_t vezes(const char* nome) { return arc::g_contadores.vezes[arc::posicao_de(nome)].load(); }
uint32_t todas_as_vezes() {
    uint32_t soma = 0;
    for (auto& v : arc::g_contadores.vezes) soma += v.load();
    return soma;
}

// Uma placa que só anota qual função foi chamada, e que cada chamada demora 0,5 ms.
struct Espiao : Placa {
    using Placa::Placa;
    std::string ouviu;
    HRESULT ouvir(const char* nome) {
        ouviu = nome;
        g_falso.relogio_ms += 0.5;
        return D3D_OK;
    }
#define ESPIAR(nome, ...) \
    HRESULT nome(__VA_ARGS__) override { return ouvir(#nome); }
    ESPIAR(DrawPrimitive, D3DPRIMITIVETYPE, UINT, UINT)
    ESPIAR(DrawIndexedPrimitive, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT)
    ESPIAR(DrawPrimitiveUP, D3DPRIMITIVETYPE, UINT, const void*, UINT)
    ESPIAR(DrawIndexedPrimitiveUP, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT)
    ESPIAR(SetRenderState, D3DRENDERSTATETYPE, DWORD)
    ESPIAR(SetSamplerState, DWORD, D3DSAMPLERSTATETYPE, DWORD)
    ESPIAR(SetTextureStageState, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD)
    ESPIAR(SetTexture, DWORD, IDirect3DBaseTexture9*)
    ESPIAR(SetVertexShader, IDirect3DVertexShader9*)
    ESPIAR(SetPixelShader, IDirect3DPixelShader9*)
    ESPIAR(SetVertexShaderConstantF, UINT, const float*, UINT)
    ESPIAR(SetVertexShaderConstantI, UINT, const int*, UINT)
    ESPIAR(SetVertexShaderConstantB, UINT, const BOOL*, UINT)
    ESPIAR(SetPixelShaderConstantF, UINT, const float*, UINT)
    ESPIAR(SetPixelShaderConstantI, UINT, const int*, UINT)
    ESPIAR(SetPixelShaderConstantB, UINT, const BOOL*, UINT)
    ESPIAR(SetVertexDeclaration, IDirect3DVertexDeclaration9*)
    ESPIAR(SetFVF, DWORD)
    ESPIAR(SetStreamSource, UINT, IDirect3DVertexBuffer9*, UINT, UINT)
    ESPIAR(SetStreamSourceFreq, UINT, UINT)
    ESPIAR(SetIndices, IDirect3DIndexBuffer9*)
    ESPIAR(SetTransform, D3DTRANSFORMSTATETYPE, const D3DMATRIX*)
    ESPIAR(SetDepthStencilSurface, IDirect3DSurface9*)
    ESPIAR(SetViewport, const D3DVIEWPORT9*)
    ESPIAR(SetScissorRect, const RECT*)
    ESPIAR(Clear, DWORD, const D3DRECT*, DWORD, D3DCOLOR, float, DWORD)
    ESPIAR(BeginScene)
    ESPIAR(EndScene)
    ESPIAR(StretchRect, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const RECT*, D3DTEXTUREFILTERTYPE)
    ESPIAR(UpdateSurface, IDirect3DSurface9*, const RECT*, IDirect3DSurface9*, const POINT*)
    ESPIAR(UpdateTexture, IDirect3DBaseTexture9*, IDirect3DBaseTexture9*)
    ESPIAR(CreateTexture, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DTexture9**, HANDLE*)
    ESPIAR(CreateCubeTexture, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DCubeTexture9**, HANDLE*)
    ESPIAR(CreateVertexBuffer, UINT, DWORD, DWORD, D3DPOOL, IDirect3DVertexBuffer9**, HANDLE*)
    ESPIAR(CreateIndexBuffer, UINT, DWORD, D3DFORMAT, D3DPOOL, IDirect3DIndexBuffer9**, HANDLE*)
    ESPIAR(CreateVertexDeclaration, const D3DVERTEXELEMENT9*, IDirect3DVertexDeclaration9**)
    ESPIAR(CreateVertexShader, const DWORD*, IDirect3DVertexShader9**)
    ESPIAR(CreatePixelShader, const DWORD*, IDirect3DPixelShader9**)
    ESPIAR(SetRenderTarget, DWORD, IDirect3DSurface9*)
#undef ESPIAR
};

template <int I>
__attribute__((stdcall)) int alvo(void** eu, int a, int b, int c) {
    return eu[1] == reinterpret_cast<void*>(0xC0FFEE) ? I * 1000 + a * 100 + b * 10 + c : -1;
}
template <int... I>
void encher(void** t, std::integer_sequence<int, I...>) {
    ((t[I] = reinterpret_cast<void*>(&alvo<I>)), ...);
}

}  // namespace

// ---------------------------------------------------------------- entrar no jogo

TESTE("um programa estranho ou estragado nao derruba nada") {
    ProgramaFalso vazio;
    vazio.abrir();
    ProgramaFalso fora;
    fora.cabecalho->DataDirectory[1].VirtualAddress = 0x7fffffff;
    fora.abrir();
    ProgramaFalso outra;
    outra.importar({{"OutraCoisa", reinterpret_cast<void*>(0x77)}});
    outra.abrir();
    EXIGE(*outra.lista(1) == reinterpret_cast<void*>(0x77));
    ProgramaFalso quebrado;
    quebrado.base[0] = 'X';
    quebrado.abrir();
    g_falso.exe = nullptr;
    DllMain(nullptr, DLL_PROCESS_ATTACH, nullptr);
    EXIGE(contem(registro(), "ERRO: nao achei por onde entrar"));
}

TESTE("as 134 funcoes passam direto, com o objeto e os argumentos certos") {
    static void* tabela[134];
    encher(tabela, std::make_integer_sequence<int, 134>());
    void* verdadeiro[2] = {tabela, reinterpret_cast<void*>(0xC0FFEE)};
    for (int total : {22, 134, 13}) {
        void** pontes = arc::fazer_tabela(total, {});
        void* capa = arc::vestir(verdadeiro, pontes);
        EXIGE(capa != verdadeiro && arc::vestir(verdadeiro, pontes) == capa);
        for (int i = 0; i < total; ++i) {
            using Funcao = int(__attribute__((stdcall))*)(void*, int, int, int);
            EXIGE(reinterpret_cast<Funcao>((*static_cast<void***>(capa))[i])(capa, 1, 2, 3) == i * 1000 + 123);
        }
    }
}

TESTE("sem memoria para a capa, o jogo recebe o objeto verdadeiro e segue") {
    g_falso.sem_memoria = true;
    EXIGE(!arc::fazer_tabela(3, {}));
    g_falso.sem_memoria = false;
    int objeto = 0;
    EXIGE(arc::vestir(&objeto, nullptr) == &objeto);
}

TESTE("entra na frente do outro mod sem tirar ele do caminho") {
    Jogo& j = jogo();
    EXIGE(*j.programa.lista(0) == reinterpret_cast<void*>(0x1234));  // o que nao e nosso fica igual
    EXIGE(g_pelo_outro_mod == 1 && j.d3d != &g_d3d && contem(registro(), "Direct3DCreate9: ok"));
}

TESTE("se o jogo nao consegue criar a placa, o erro dele passa sem mudanca") {
    g_d3d.nega = true;
    IDirect3DDevice9* nada = nullptr;
    EXIGE(jogo().d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0, &jogo().pp, &nada) == D3DERR_INVALIDCALL && !nada);
    g_d3d.nega = false;
}

TESTE("o que os outros programas enxergam continua como o Windows deixou") {
    jogo().criar();
    const Placa intocada(16, 16);
    EXIGE(*reinterpret_cast<void**>(jogo().placa) == *reinterpret_cast<void* const*>(&intocada) && jogo().device != jogo().placa);
}

// ---------------------------------------------------------------- painel

TESTE("painel: aparece, e nao muda nenhum ajuste da placa") {
    Jogo& j = jogo();
    j.quadros(300);
    EXIGE(j.placa->entregues == 300 && j.placa->copias == 300 && j.placa->mudancas == 0 && j.placa->desenhos == 0 && g_na_placa == 0);
}

TESTE("painel: F8 esconde e mostra, so com o jogo na frente") {
    Jogo& j = jogo();
    j.apertar(VK_F8);
    const int antes = j.placa->copias;
    j.quadros(5);
    g_falso.jogo_na_frente = false;
    j.apertar(VK_F8);
    g_falso.jogo_na_frente = true;
    EXIGE(j.placa->copias == antes);
    j.apertar(VK_F8);
    EXIGE(j.placa->copias == antes + 2);
}

TESTE("painel: tambem aparece com a tela em 10 bits por cor") {
    Jogo& j = jogo();
    j.placa->tela.formato = D3DFMT_A2R10G10B10;
    j.placa->tela.px.assign(j.placa->tela.px.size(), 0);
    j.quadros(10);
    const uint32_t fundo = j.placa->tela.px[62 * 1920 + 18];  // 0x0E1116 espalhado em 10 bits
    EXIGE(fundo == (3u << 30 | 0x38u << 20 | 0x44u << 10 | 0x58u));
    j.placa->tela.formato = D3DFMT_X8R8G8B8;
    j.placa->tela.ajustar(1920, 1080);
}

TESTE("painel: a folha fica guardada entre quadros e so e reescrita quando a imagem muda") {
    Jogo& j = jogo();
    const int criadas = g_folhas_criadas, escritas = g_folhas_escritas, copias = j.placa->copias;
    j.quadros(300);
    EXIGE(j.placa->copias == copias + 300);
    EXIGE(g_folhas_criadas - criadas <= 2 && g_folhas >= 1 && g_folhas <= 2);
    EXIGE(g_folhas_escritas - escritas <= 300 / 4 + 2);  // no maximo uma por repintura, umas 15 por segundo
}

TESTE("painel: o que muda aparece na hora, e so fica folha do que esta na tela") {
    Jogo& j = jogo();
    j.apertar(VK_F7);
    j.quadros(5);
    const int com_menu = g_folhas;
    const std::vector<uint32_t> antes = j.placa->tela.px;
    j.apertar(VK_F6);  // a linha marcada desce: o menu muda
    j.quadros(5);
    EXIGE(j.placa->tela.px != antes);
    j.apertar(VK_F6, 9);  // volta para a primeira linha
    j.apertar(VK_F7);
    j.quadros(5);
    EXIGE(g_folhas < com_menu && g_folhas > 0);
    j.apertar(VK_F8);
    EXIGE(g_folhas == 0);
    j.apertar(VK_F8);
}

TESTE("medicao: a tabela de uma versao antiga ganha as colunas novas sem perder nada") {
    std::ofstream(pasta() + "medicoes.csv") << "data;mods;api;resolucao;duracao_s;quadros;fps;um_porcento_low;quadro_ms;espera_ms\r\n"
                                               "2026-12-17 13:37;Carros reais;DirectX 9;1920x1080;10.1;354;35.1;19.0;28.51;0.67\r\n";
}

TESTE("medicao: 250 quadros de 25 ms viram 40 FPS na tabela, e so o quadrado fica na tela") {
    Jogo& j = jogo();
    std::ofstream(pasta() + "rotulo.txt") << "Carros reais; teste\r\nlixo";
    j.quadros(1, 21);
    g_falso.teclas[VK_F9] = true;
    j.quadros(1, 21);
    g_falso.teclas[VK_F9] = false;
    j.placa->tela.ajustar(1920, 1080);
    j.quadros(250, 21);  // o primeiro nao conta: nele a camada olha quem usa o processador
    const auto ponto = [&](int x, int y) { return j.placa->tela.px[static_cast<size_t>(y * 1920 + x)]; };
    EXIGE(ponto(16, 60) == 0xFFEF4444 && ponto(29, 73) == 0xFFEF4444 && ponto(15, 60) == 0xFF102030 && ponto(30, 73) == 0xFF102030);
    g_falso.teclas[VK_F9] = true;
    j.quadros(1, 21);
    g_falso.teclas[VK_F9] = false;
    const std::string linha = ultima_medicao();
    EXIGE(contem(linha, ";Carros reais, teste;DirectX 9;1920x1080;") && contem(linha, ";250;40.0;40.0;25.00;4.00;"));
    EXIGE(linha.back() == ';');  // sem efeitos, a coluna do custo deles fica vazia
    const std::string tabela = ler_arquivo(pasta() + "medicoes.csv");
    EXIGE(tabela.rfind("data;mods;api;resolucao;duracao_s;quadros;fps;um_porcento_low;quadro_ms;espera_ms;camada_ms;efeitos_ms;"
                       "chamadas;desenhos;dentro_dx_ms\r\n"
                       "2026-12-17 13:37;Carros reais;DirectX 9;1920x1080;10.1;354;35.1;19.0;28.51;0.67\r\n2026-12-17", 0) == 0);
    int arquivos = 0;
    for (const auto& a : fs::directory_iterator(pasta())) {
        if (a.path().filename().string().rfind("quadros_", 0) != 0) continue;
        const std::string t = ler_arquivo(a.path());
        ++arquivos;
        EXIGE(std::count(t.begin(), t.end(), '\n') == 251 && t.rfind("quadro;total_ms;espera_ms;camada_ms;efeitos_ms;chamadas;desenhos;dentro_dx_ms\r\n1;25.", 0) == 0);
    }
    EXIGE(arquivos == 1);
}

TESTE("placa perdida (alt+tab): nao desenha nada ate ela voltar") {
    Jogo& j = jogo();
    const int antes = j.placa->copias;
    j.placa->situacao = D3DERR_DEVICELOST;
    j.quadros(5);
    EXIGE(j.placa->copias == antes);
    j.placa->situacao = D3D_OK;
    j.placa->resposta = D3DERR_WASSTILLDRAWING;
    j.quadros(3);
    j.placa->resposta = D3D_OK;
    j.quadros(3);
}

// ---------------------------------------------------------------- efeitos e menu

TESTE("efeitos: de fabrica vem desligados e nada nosso fica na placa") {
    EXIGE(jogo().placa->desenhos == 0 && g_na_placa == 0);
}

TESTE("menu: F7 abre, e as teclas dele nao fazem nada com ele fechado") {
    Jogo& j = jogo();
    j.apertar(VK_F5, 3);
    j.apertar(VK_F6, 2);
    EXIGE(j.placa->desenhos == 0);
    const int antes = j.placa->copias;
    j.apertar(VK_F7);
    EXIGE(j.placa->copias == antes + 4);  // painel e menu, em dois quadros
}

TESTE("efeitos: ligam pelo menu e o jogo recebe a placa exatamente como deixou") {
    Jogo& j = jogo();
    j.apertar(VK_F5);  // a primeira linha liga
    const int antes = j.placa->desenhos;
    j.quadros(50);  // quadros() compara todos os ajustes a cada quadro
    EXIGE(j.placa->desenhos == antes + 50 && g_na_placa > 0);
    for (int i = 0; i < 4; ++i) EXIGE(perto(j.placa->ultimos_ajustes[i], arc::Ajustes().*arc::kControles[i].valor / 100.0, 1e-6));
}

TESTE("efeitos: so muda os ajustes que estao diferentes do que precisa") {
    Jogo& j = jogo();
    const auto mudancas_em_um_quadro = [&] {
        const int antes = j.placa->mudancas;
        j.quadros(1);
        return j.placa->mudancas - antes;
    };
    const int tudo_diferente = mudancas_em_um_quadro();
    const Ajuste guardado = j.placa->ajuste;
    for (unsigned q : {D3DRS_ZENABLE, D3DRS_FOGENABLE, D3DRS_STENCILENABLE}) j.placa->ajuste.estados[q] = 0;
    EXIGE(mudancas_em_um_quadro() == tudo_diferente - 6);  // tres a menos na ida e tres na volta
    j.placa->ajuste = guardado;
}

TESTE("efeitos: funcionam com formato antigo de vertice e com a cena deixada aberta") {
    Jogo& j = jogo();
    j.placa->ajuste.fvf = 0x152;
    j.placa->ajuste.formato = nullptr;
    j.quadros(3);
    j.placa->ajuste.fvf = 0;
    j.placa->ajuste.formato = &j.placa->formato;
    j.quadros(3);
}

TESTE("efeitos: o painel mostra o tempo na placa, que a propria placa informa") {
    // O texto vira pontos, entao confere pelo tamanho: com a linha dos efeitos o painel fica mais alto.
    Jogo& j = jogo();
    const auto altura = [&] {
        j.placa->tela.ajustar(1920, 1080);
        j.quadros(10);
        int y = 61;
        while (j.placa->tela.px[static_cast<size_t>(y) * 1920 + 17] == 0xFF0E1116) ++y;
        return y - 60;
    };
    g_falso.relogio_ms += 6000;  // deixa o aviso da medicao sumir
    j.apertar(VK_F5);
    const int sem = altura();
    j.apertar(VK_F5);
    EXIGE(altura() == sem + 22);
}

TESTE("menu: ajusta, para no limite e grava no arcspot.ini um segundo depois") {
    Jogo& j = jogo();
    j.quadros(80);
    g_falso.gravacoes_no_ini = 0;
    j.apertar(VK_F6);       // nitidez
    j.apertar(VK_F4, 3);    // 40 - 15
    j.apertar(VK_F6);       // brilho
    j.apertar(VK_F5, 2);    // 5 + 10
    EXIGE(g_falso.gravacoes_no_ini == 0);
    j.quadros(80);
    EXIGE(g_falso.ini[L"efeitos/ligado"] == L"1" && g_falso.ini[L"efeitos/nitidez"] == L"25" && g_falso.ini[L"efeitos/brilho"] == L"15");
    const int gravou = g_falso.gravacoes_no_ini;
    j.quadros(200);
    EXIGE(g_falso.gravacoes_no_ini == gravou);  // sem mexer, nao grava de novo
    EXIGE(perto(j.placa->ultimos_ajustes[0], 0.25, 1e-6) && perto(j.placa->ultimos_ajustes[1], 0.15, 1e-6));
}

TESTE("menu: segurar a tecla anda rapido, mas nao fica ligando e desligando") {
    Jogo& j = jogo();
    g_falso.teclas[VK_F5] = true;
    j.quadros(60);  // 1,2 segundo em brilho
    g_falso.teclas[VK_F5] = false;
    j.quadros(1);
    EXIGE(j.placa->ultimos_ajustes[1] > 0.5f);
    j.apertar(VK_F6, 8);  // volta para a linha que liga e desliga, passando pelas outras
    const int antes = j.placa->desenhos;
    g_falso.teclas[VK_F5] = true;
    j.quadros(100);
    g_falso.teclas[VK_F5] = false;
    EXIGE(j.placa->desenhos == antes && g_na_placa == 0);  // desligou uma vez e ficou
    j.quadros(1);
    j.apertar(VK_F5);
}

TESTE("medicao: diz quem usou o processador, e quanto a thread que desenha trabalhou") {
    Jogo& j = jogo();
    const Falso antes = g_falso;
    g_falso.threads = {{1, L"de outro programa", 0}, {4000, L"", 500}, {4001, L"dxvk-cs", 100}, {4002, L"parada", 50}, {4003, L"velha", 9000, 1}};
    g_falso.programas = {{0, L"[System Process]", 0}, {42, L"GTAIV.exe", 0}, {50, L"navegador.exe", 10}, {51, L"navegador.exe", 0},
                         {52, L"servico.exe", 0}, {60, L"protegido.exe", 0, 0, true}};
    const double comeco = g_falso.relogio_ms;
    j.apertar(VK_F9);
    j.quadros(100, 10);
    const double durou = g_falso.relogio_ms - comeco;
    g_falso.total_ms += 4 * durou;  // quatro nucleos, um quarto livre
    g_falso.livre_ms += durou;
    g_falso.jogo_ms += 2 * durou;
    g_falso.threads[0].ms += durou;
    g_falso.threads[1].ms += 0.95 * durou;
    g_falso.threads[2].ms += 0.5 * durou;
    g_falso.threads[4] = {4003, L"nova", 0.2 * durou, 2};  // o Windows deu o mesmo numero a outra
    g_falso.programas[2].ms += 0.2 * durou;
    g_falso.programas[3].ms += 0.2 * durou;
    j.apertar(VK_F9);
    EXIGE(contem(registro(), "processador: 75% ocupado (jogo 50%, outros programas 25%); a thread que desenha trabalhou 95% do tempo"));
    const std::string r = ler_arquivo(g_falso.pasta + "/arcspot/processador.txt");
    EXIGE(contem(r, "num nucleo so.") && contem(r, "<- a que desenha") && !contem(r, "de outro programa") && !contem(r, "GTAIV.exe"));
    EXIGE(r.find("a que desenha\r\n") < r.find("dxvk-cs") && r.find("dxvk-cs") < r.find("nova") && r.find("nova") < r.find("parada") && !contem(r, "velha"));
    EXIGE(r.find("navegador.exe") == r.rfind("navegador.exe") && r.find("navegador.exe") < r.find("servico.exe") && !contem(r, "protegido.exe"));

    arc::FotoDoProcessador a, d;  // esperando a metade do tempo, e sem relogio nenhum
    EXIGE(arc::comparar(a, d).resumo.empty() && arc::comparar(a, d).relatorio.empty());
    d.quando_ms = 1000;
    d.total_ms = 4000;
    d.livre_ms = 2000;
    d.jogo_ms = 1000;
    d.thread_do_quadro = 7;
    d.threads[{7, 0}] = {500, "x"};
    EXIGE(arc::comparar(a, d).resumo == "processador: 50% ocupado (jogo 25%, outros programas 25%); a thread que desenha trabalhou 50% do tempo");
    EXIGE(contem(arc::comparar(a, d).relatorio, "No resto ela esperou"));
    g_falso.threads = antes.threads;
    g_falso.programas = antes.programas;
    g_falso.total_ms = g_falso.livre_ms = g_falso.jogo_ms = 0;
}

TESTE("medicao feita com os efeitos sai marcada, com o custo deles na placa") {
    Jogo& j = jogo();
    j.apertar(VK_F9);
    j.quadros(20);
    j.apertar(VK_F9);
    const std::string linha = ultima_medicao();
    EXIGE(contem(linha, ";Carros reais, teste + Efeitos;") && linha.size() > 8 && linha.substr(linha.size() - 8) == ";0.80;;;");
}

TESTE("medicao em que os efeitos foram desligados no meio diz isso") {
    Jogo& j = jogo();
    j.apertar(VK_F9);
    j.quadros(5);
    j.apertar(VK_F5);  // o menu esta na linha que liga e desliga
    j.quadros(5);
    j.apertar(VK_F9);
    EXIGE(contem(ultima_medicao(), ";Carros reais, teste + Efeitos em parte;"));
    j.apertar(VK_F5);
}

TESTE("se nao der para trocar a tabela antiga, ela fica intacta e o erro aparece") {
    Jogo& j = jogo();
    const std::string antiga = "data;mods;api;resolucao;duracao_s;quadros;fps;um_porcento_low;quadro_ms;espera_ms\r\nlinha velha\r\n";
    const std::string atual = ler_arquivo(pasta() + "medicoes.csv");
    std::ofstream(pasta() + "medicoes.csv", std::ios::binary) << antiga;
    g_nega_troca_de_arquivo = true;
    j.apertar(VK_F9);
    j.quadros(5);
    j.apertar(VK_F9);
    g_nega_troca_de_arquivo = false;
    EXIGE(ler_arquivo(pasta() + "medicoes.csv") == antiga && contem(registro(), "(ERRO ao gravar)"));
    std::ofstream(pasta() + "medicoes.csv", std::ios::binary) << atual;
}

TESTE("trocar a resolucao com os efeitos ligados funciona: nada nosso prende a placa") {
    Jogo& j = jogo();
    EXIGE(g_na_placa > 0);
    for (auto [l, a] : {std::pair{1280u, 720u}, {1366u, 768u}, {1920u, 1080u}}) {
        j.reset(l, a);
        const int antes = j.placa->desenhos;
        j.quadros(5);
        EXIGE(j.placa->desenhos == antes + 5);
    }
}

TESTE("se a placa negar a copia ou a leitura, o jogo segue sem efeito e o erro vai para o registro") {
    Jogo& j = jogo();
    for (bool Placa::*negar : {&Placa::nega_textura, &Placa::nega_leitura}) {
        j.reset(1920, 1080);
        j.placa->*negar = true;
        const int antes = j.placa->desenhos, mudancas = j.placa->mudancas;
        j.quadros(30);
        EXIGE(j.placa->desenhos == antes && j.placa->mudancas == mudancas && g_na_placa == 0);
        j.placa->*negar = false;
    }
    const std::string r = registro();
    const std::string erro = "ERRO nos efeitos: ";
    int vezes = 0;
    for (size_t i = r.find(erro); i != std::string::npos; i = r.find(erro, i + 1)) ++vezes;
    EXIGE(vezes == 2);  // um por tentativa, e nao um por quadro
    j.reset(1920, 1080);
    j.quadros(2);
    EXIGE(g_na_placa > 0);
}

TESTE("sem relogio na placa, os efeitos funcionam igual") {
    Jogo& j = jogo();
    j.reset(1920, 1080);
    j.placa->nega_relogio = true;
    const int antes = j.placa->desenhos;
    j.quadros(5);
    EXIGE(j.placa->desenhos == antes + 5);
    j.placa->nega_relogio = false;
}

TESTE("a imagem final e a conta do efeitos.hlsl, ponto a ponto, sem deslocar nem borrar") {
    Jogo& j = jogo();
    j.apertar(VK_F7);  // fecha o menu,
    j.apertar(VK_F8);  // o painel
    g_falso.relogio_ms += 6000;  // e espera sumir o aviso da medicao
    j.reset(97, 41);   // numeros impares, onde meio ponto de erro apareceria
    j.placa->calcular = true;
    unsigned sorte = 7;
    for (uint32_t& p : j.placa->tela.px) p = (sorte = sorte * 1103515245 + 12345) >> 4 | 0xFF000000;
    const std::vector<uint32_t> antes = j.placa->tela.px;
    j.quadros(1);
    EXIGE(j.placa->tela.px != antes);
    const float* v = j.placa->ultimos_ajustes;
    const auto cor = [&](int x, int y) {
        const uint32_t p = antes[static_cast<size_t>(std::min(std::max(y, 0), 40) * 97 + std::min(std::max(x, 0), 96))];
        return hlsl::float3(static_cast<float>(p >> 16 & 0xFF) / 255, static_cast<float>(p >> 8 & 0xFF) / 255, static_cast<float>(p & 0xFF) / 255);
    };
    for (int y = 0; y < 41; ++y) {
        for (int x = 0; x < 97; ++x) {
            const hlsl::float3 c = hlsl::colorir(hlsl::realcar(cor(x, y), cor(x, y - 1), cor(x, y + 1), cor(x - 1, y), cor(x + 1, y), v[0]), v[1], v[2], v[3]);
            const uint32_t p = j.placa->tela.px[static_cast<size_t>(y * 97 + x)];
            EXIGE(perto(p >> 16 & 0xFF, c.r * 255, 0.6) && perto(p >> 8 & 0xFF, c.g * 255, 0.6) && perto(p & 0xFF, c.b * 255, 0.6));
        }
    }
    j.placa->calcular = false;
    j.reset(1920, 1080);
    j.apertar(VK_F8);
}

// ---------------------------------------------------------------- raio-x

TESTE("raio-x: desligado, o jogo usa a tabela de sempre e nada e contado") {
    Jogo& j = jogo();
    j.desenhos = 100;
    j.ajustes = 300;
    j.placa->custo_do_desenho_ms = 0.01;
    j.quadros(20);
    EXIGE(todas_as_vezes() == 0 && capa_de(j.device)->tabela == capa_de(j.device)->base);
    EXIGE(j.placa->do_jogo["DrawIndexedPrimitive"] == 2000);
}

TESTE("raio-x: liga pela ultima linha do menu, e o painel ganha duas linhas") {
    Jogo& j = jogo();
    const auto altura = [&] {
        j.placa->tela.ajustar(1920, 1080);
        j.quadros(10);
        int y = 61;
        while (j.placa->tela.px[static_cast<size_t>(y) * 1920 + 17] == 0xFF0E1116) ++y;
        return y - 60;
    };
    g_falso.relogio_ms += 6000;  // deixa o aviso anterior sumir
    j.apertar(VK_F7);
    const int sem = altura();
    j.apertar(VK_F6, 5);
    j.apertar(VK_F5);
    EXIGE(capa_de(j.device)->tabela != capa_de(j.device)->base && contem(registro(), "raio-x ligado"));
    EXIGE(altura() == sem + 44);
    EXIGE(vezes("DrawIndexedPrimitive") > 0 && vezes("SetRenderState") == 3 * vezes("DrawIndexedPrimitive"));
}

TESTE("raio-x: conta as chamadas do jogo, e nao as nossas, e mede o tempo dentro do DirectX") {
    Jogo& j = jogo();
    j.quadros(30);
    j.apertar(VK_F9);
    j.quadros(20);
    j.apertar(VK_F9);
    // 100 desenhos de 0,01 ms e 300 ajustes por quadro, em todos os quadros da medicao
    const std::string linha = ultima_medicao();
    EXIGE(contem(linha, " + Raio-X;") && linha.size() > 13 && linha.substr(linha.size() - 13) == ";400;100;1.00");
    const std::string r = ler_arquivo(pasta() + "raio_x.txt");
    EXIGE(contem(r, "raio-x do device, DirectX 9, 1920x1080, Carros reais, teste") && contem(r, "21 quadros"));
    EXIGE(contem(r, "  chamadas ao device         400\r\n") && contem(r, "  desenhos                   100\r\n"));
    EXIGE(contem(r, "  dentro do DirectX         1.00 ms"));
    EXIGE(contem(r, "DrawIndexedPrimitive                     100.0       1.000        10.00\r\n"));
    EXIGE(contem(r, "SetRenderState                           300.0       0.000         0.00\r\n"));
    EXIGE(contem(r, "2 funcoes diferentes foram chamadas"));
}

TESTE("raio-x: o quadro em que ele liga fica de fora, pois o jogo ja tinha feito parte") {
    arc::RaioX r;
    r.comecar(g_falso.relogio_ms);
    arc::g_contadores.vezes[82] += 7;  // o que sobrou do quadro em andamento
    EXIGE(r.fechar_quadro(g_falso.relogio_ms, 16, 1).chamadas < 0 && r.quadros() == 0);
    arc::g_contadores.vezes[82] += 5;
    const arc::FotoDoQuadro f = r.fechar_quadro(g_falso.relogio_ms, 16, 1);
    EXIGE(f.chamadas == 5 && f.desenhos == 5 && r.quadros() == 1);
    EXIGE(contem(r.relatorio("x"), "  chamadas ao device           5\r\n"));  // nada do quadro parcial nas somas
    r.zerar();  // comecar uma medicao nao perde o quadro em andamento
    arc::g_contadores.vezes[57] += 3;
    EXIGE(r.fechar_quadro(g_falso.relogio_ms, 16, 1).chamadas == 3 && r.quadros() == 1);
    arc::g_contadores.vezes[57] += 9;
    r.pular_quadro();
    arc::g_contadores.vezes[57] += 2;
    EXIGE(r.fechar_quadro(g_falso.relogio_ms, 16, 1).chamadas == 2 && r.quadros() == 2);
}

TESTE("raio-x: a camada continua sendo a mesma capa para o jogo") {
    Jogo& j = jogo();
    IDirect3DSwapChain9* s = nullptr;
    IDirect3DDevice9* volta = nullptr;
    EXIGE(j.device->GetSwapChain(0, &s) == D3D_OK && s->GetDevice(&volta) == D3D_OK && volta == j.device);
    volta->Release();
    s->Release();
    void* mesmo = nullptr;
    j.placa->tem_ex = true;
    EXIGE(j.device->QueryInterface({0xb18b10ce, 0, 0, {}}, &mesmo) == D3D_OK && mesmo == j.device);
    j.device->Release();
    j.placa->tem_ex = false;
}

TESTE("raio-x: cada funcao com relogio chega na funcao certa, e o tempo dela e dela") {
    // Um device novo, de uma placa que so anota o nome. Como o raio-x esta ligado, ja nasce com ele.
    g_d3d.fabrica = [](UINT l, UINT a) -> Placa* { return new Espiao(l, a); };
    IDirect3DDevice9* d = nullptr;
    D3DPRESENT_PARAMETERS pp = {};
    EXIGE(jogo().d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0, &pp, &d) == D3D_OK);
    g_d3d.fabrica = nullptr;
    auto* espiao = static_cast<Espiao*>(g_d3d.ultima);
    EXIGE(capa_de(d)->tabela != capa_de(d)->base);
    using Qualquer = HRESULT (*)(void*, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
    for (const arc::Nossa& n : arc::funcoes_cronometradas()) {
        const uint32_t vezes_antes = arc::g_contadores.vezes[n.posicao], ciclos_antes = arc::g_contadores.ciclos[n.posicao];
        espiao->ouviu.clear();
        EXIGE(reinterpret_cast<Qualquer>(capa_de(d)->tabela[n.posicao])(d, 0, 0, 0, 0, 0, 0, 0, 0) == D3D_OK);
        EXIGE(espiao->ouviu == arc::kNomesDoDevice[n.posicao]);
        EXIGE(arc::g_contadores.vezes[n.posicao] == vezes_antes + 1 && arc::g_contadores.ciclos[n.posicao] == ciclos_antes + 500000);
    }
    std::set<int> posicoes;
    for (const arc::Nossa& n : arc::funcoes_cronometradas()) posicoes.insert(n.posicao);
    EXIGE(arc::funcoes_cronometradas().size() == 39 && posicoes.size() == 39);  // nenhuma repetida
    // As que nao tem relogio passam pela ponte que so conta.
    const uint32_t antes = vezes("TestCooperativeLevel");
    EXIGE(d->TestCooperativeLevel() == D3D_OK && vezes("TestCooperativeLevel") == antes + 1);
}

TESTE("raio-x: desliga pelo menu, volta a tabela de sempre e grava o relatorio") {
    Jogo& j = jogo();
    std::remove((pasta() + "raio_x.txt").c_str());
    j.apertar(VK_F5);
    EXIGE(capa_de(j.device)->tabela == capa_de(j.device)->base && contem(registro(), "raio-x desligado"));
    EXIGE(contem(ler_arquivo(pasta() + "raio_x.txt"), "DrawIndexedPrimitive"));
    const uint32_t antes = todas_as_vezes();
    j.quadros(10);
    EXIGE(todas_as_vezes() == antes);
    j.apertar(VK_F6, 5);  // volta para a linha dos efeitos
    j.apertar(VK_F7);
    j.desenhos = j.ajustes = 0;
    j.placa->custo_do_desenho_ms = 0;
}

TESTE("raio-x: conta as chamadas que vem de outras threads do jogo") {
    Jogo& j = jogo();
    j.apertar(VK_F7);
    j.apertar(VK_F6, 5);  // raio-x
    j.apertar(VK_F5);
    for (int i = 0; i < 10; ++i) {
        g_falso.thread = 7777;  // outra thread do jogo, carregando a cidade
        j.device->CreateVertexBuffer(64, 0, 0, D3DPOOL_DEFAULT, nullptr, nullptr);
        g_falso.thread = 4000;
        j.quadros(1);
    }
    j.apertar(VK_F5);
    const std::string r = ler_arquivo(pasta() + "raio_x.txt");
    // 10 chamadas em 11 quadros (o do F5 que desliga também conta).
    EXIGE(contem(r, "11 quadros") && contem(r, "  de outras threads          0.9 chamadas") && contem(r, "  espera no Present         4.00 ms"));
    EXIGE(contem(r, "CreateVertexBuffer                         0.9"));
    j.apertar(VK_F6, 5);
    j.apertar(VK_F7);
}

// ---------------------------------------------------------------- linha do tempo

// Abre o menu, vai até a linha do tempo, aperta F5 e deixa o jogo rodar até ela ser salva.
void gravar_linha(Jogo& j, double ms = 16) {
    std::remove((pasta() + "linha_do_tempo.json").c_str());
    j.apertar(VK_F7);
    j.apertar(VK_F6, 6);
    j.apertar(VK_F5);
    for (int i = 0; i < 400 && !contem(registro(), "linha do tempo salva"); ++i) {
        if (i == 5) {
            g_falso.thread = 7777;
            j.device->CreateVertexBuffer(64, 0, 0, D3DPOOL_DEFAULT, nullptr, nullptr);
            g_falso.thread = 4000;
        }
        j.quadros(1, ms);
    }
    j.apertar(VK_F6, 4);
    j.apertar(VK_F7);
}

TESTE("linha do tempo: sem as consultas de tempo da placa, sai so com o processador") {
    Jogo& j = jogo();
    j.desenhos = 100;
    j.etapas = true;
    j.placa->custo_do_desenho_ms = 0.01;
    j.placa->nega_relogio = true;
    gravar_linha(j);
    j.placa->nega_relogio = false;
    const std::string t = ler_arquivo(pasta() + "linha_do_tempo.json");
    EXIGE(contem(registro(), "sai so com o processador") && contem(t, "etapa 1: 1024x1024 R32F (50 desenhos)"));
    // Quadros de 21 ms: quem para a gravação são os 5 segundos, não os 300 quadros.
    EXIGE(contem(registro(), "linha do tempo salva: 238 quadros") && contem(t, "\"quadro 238\"") && !contem(t, "\"quadro 239\""));
    EXIGE(!contem(t, "na placa") && !contem(t, "placa_ms"));
    std::filesystem::remove(pasta() + "linha_do_tempo.json");
    std::filesystem::remove(pasta() + "camada.log");  // para o proximo teste achar so o que ele fizer
}

TESTE("linha do tempo: trocar a resolucao no meio cancela, solta tudo da placa e devolve o raio-x") {
    Jogo& j = jogo();
    j.apertar(VK_F7);
    j.apertar(VK_F6, 6);
    j.apertar(VK_F5);
    j.quadros(10);
    EXIGE(capa_de(j.device)->tabela != capa_de(j.device)->base && g_na_placa > 0);
    j.reset(1920, 1080);  // falharia se sobrasse alguma consulta nossa
    EXIGE(contem(registro(), "linha do tempo cancelada") && capa_de(j.device)->tabela == capa_de(j.device)->base);
    j.quadros(5);
    j.apertar(VK_F6, 4);
    j.apertar(VK_F7);
    EXIGE(!contem(registro(), "linha do tempo salva"));
}

TESTE("linha do tempo: grava 300 quadros etapa por etapa, com a placa e as outras threads") {
    Jogo& j = jogo();
    j.antes_de_trocar = 10;  // estes caem no alvo que ficou do quadro anterior
    gravar_linha(j, 10);  // quadros de 15 ms: os 300 chegam antes dos 5 segundos
    const std::string t = ler_arquivo(pasta() + "linha_do_tempo.json");
    EXIGE(contem(registro(), "linha do tempo salva: 300 quadros"));
    EXIGE(contem(t, "\"thread que desenha\"") && contem(t, "\"placa de video (posicao aproximada)\""));
    EXIGE(contem(t, "\"quadro 300\"") && !contem(t, "\"quadro 301\""));
    EXIGE(contem(t, "etapa 1: 1920x1080 X8R8G8B8 (10 desenhos)") && contem(t, "etapa 2: 1024x1024 R32F (50 desenhos)") &&
          contem(t, "etapa 3: 1920x1080 X8R8G8B8 (50 desenhos)") && !contem(t, "etapa 4"));
    EXIGE(contem(t, "\"desenhos\":110,"));  // o quadro inteiro, contando os de antes da troca
    EXIGE(contem(t, "\"camada ARCSPOT\"") && contem(t, "\"teclas e ajustes\"") && contem(t, "\"efeitos\"") &&
          contem(t, "\"painel e menu\"") && contem(t, "\"Present (espera)\""));
    EXIGE(contem(t, "outra thread do jogo (7777)") && contem(t, "CreateVertexBuffer"));
    // A placa: todo quadro (o último também, que responde depois) e toda etapa, até a última.
    EXIGE(contem(t, "\"quadro 1 na placa\"") && contem(t, "\"quadro 300 na placa\"") &&
          contem(t, "\"etapa 3: 1920x1080 X8R8G8B8\""));
    // O diagnóstico ao lado: o jogo falso espera 4 ms a tela em todo quadro, e ninguém fica cheio.
    const std::string d = ler_arquivo(pasta() + "linha_do_tempo.txt");
    EXIGE(contem(d, "QUEM SEGURA O QUADRO\n  Ninguem esta cheio: o quadro espera a tela") && contem(d, "espera no Present 4.00 ms"));
    EXIGE(contem(d, "300 quadros,") && contem(d, "logica antes de desenhar 10.0") && contem(d, "placa 1.10 ms"));
    EXIGE(contem(d, "1024x1024 R32F                 1.0        50    0.50ms    0.50ms"));  // cada etapa com a sua placa
    EXIGE(contem(registro(), "linha do tempo salva: 300 quadros; limite na tela") && contem(registro(), "aviso: SALVA. LIMITE NA TELA"));
    // O raio-x estava desligado: a linha do tempo ligou so para ela e desligou depois.
    EXIGE(capa_de(j.device)->tabela == capa_de(j.device)->base);
    j.etapas = false;
    j.antes_de_trocar = 0;
    j.desenhos = 0;
    j.placa->custo_do_desenho_ms = 0;
}

// ---------------------------------------------------------------- gravar um quadro

// O conteúdo do que foi gravado é conferido em teste_quadro.cpp e, com um Direct3D de verdade, em
// testar_real.sh. Aqui: o jogo recebe tudo de volta, dê certo ou não.
void pedir_quadro(Jogo& j) {
    j.apertar(VK_F7);
    j.apertar(VK_F6, 7);
    g_falso.teclas[VK_F5] = true;
}
void fechar_menu(Jogo& j) {
    g_falso.teclas[VK_F5] = false;
    j.quadros(1);
    j.apertar(VK_F6, 3);
    j.apertar(VK_F7);
}

TESTE("gravar quadro: um quadro so vai para o arquivo, e o jogo volta a tabela de sempre") {
    Jogo& j = jogo();
    j.desenhos = 40;
    j.etapas = true;
    pedir_quadro(j);
    const int pedindo = j.placa->do_jogo["DrawIndexedPrimitive"];
    j.quadros(1);  // o que apertou a tecla: a gravação começa no fim dele
    EXIGE(arc::captura().gravando() && capa_de(j.device)->tabela != capa_de(j.device)->base && !fs::exists(pasta() + "quadro.arcq"));
    j.quadros(1);
    EXIGE(!arc::captura().gravando() && capa_de(j.device)->tabela == capa_de(j.device)->base && j.placa->referencias_em_dia());
    EXIGE(contem(registro(), "quadro salvo: " + std::to_string(j.desenhos) + " desenhos"));
    EXIGE(j.placa->do_jogo["DrawIndexedPrimitive"] - pedindo == 2 * j.desenhos);
    const std::string t = ler_arquivo(pasta() + "quadro.arcq");
    EXIGE(t.substr(0, 8) == "ARCQUADR" && contem(t, "resolucao=1920x1080\n") && contem(t, "api=DirectX 9\n") && contem(t, "d3d9.dll\n"));
    EXIGE(t.size() > 1920u * 1080 * 4 && !fs::exists(pasta() + "quadro.arcq.parte"));
    j.desenhos = 0;
    j.etapas = false;
    fechar_menu(j);
    fs::remove(pasta() + "quadro.arcq");
}

TESTE("gravar quadro: trocar a resolucao no meio cancela e solta tudo") {
    Jogo& j = jogo();
    pedir_quadro(j);
    j.quadros(1);
    EXIGE(arc::captura().gravando());
    j.reset(1920, 1080);  // falharia com qualquer coisa ainda segura
    EXIGE(!arc::captura().gravando() && capa_de(j.device)->tabela == capa_de(j.device)->base);
    EXIGE(contem(registro(), "gravacao cancelada, a tela mudou no meio"));
    EXIGE(!fs::exists(pasta() + "quadro.arcq") && !fs::exists(pasta() + "quadro.arcq.parte"));
    fechar_menu(j);
}

TESTE("gravar quadro: com o disco cheio, avisa, nao deixa arquivo pela metade e o jogo segue") {
    Jogo& j = jogo();
    pedir_quadro(j);
    j.quadros(1);
    g_disco_cheio = true;
    j.quadros(1);
    g_disco_cheio = false;
    EXIGE(!arc::captura().gravando() && capa_de(j.device)->tabela == capa_de(j.device)->base && j.placa->referencias_em_dia());
    EXIGE(!fs::exists(pasta() + "quadro.arcq") && !fs::exists(pasta() + "quadro.arcq.parte"));
    fechar_menu(j);
}

TESTE("gravar quadro: pedidos de outra thread passam, e ficam anotados") {
    Jogo& j = jogo();
    pedir_quadro(j);
    j.quadros(1);
    g_falso.thread = 7777;
    j.device->SetRenderState(static_cast<D3DRENDERSTATETYPE>(200), 1200);
    g_falso.thread = 4000;
    j.quadros(1);
    EXIGE(contem(ler_arquivo(pasta() + "quadro.arcq"), "aviso=pedidos de outras threads, que ficaram de fora (1)\n"));
    fechar_menu(j);
    fs::remove(pasta() + "quadro.arcq");
}

TESTE("gravar quadro: espera a medicao acabar, e nao entra nas contas dela") {
    Jogo& j = jogo();
    j.apertar(VK_F9);
    pedir_quadro(j);
    j.quadros(3);
    EXIGE(!arc::captura().gravando() && !fs::exists(pasta() + "quadro.arcq") && contem(registro(), "ESPERE A OUTRA GRAVACAO ACABAR"));
    fechar_menu(j);
    j.apertar(VK_F9);
    j.reset(1920, 1080);
}

TESTE("os nomes das funcoes batem com as posicoes que a camada usa") {
    EXIGE(arc::posicao_de("Present") == 17 && arc::posicao_de("Reset") == 16 && arc::posicao_de("PresentEx") == 121);
    EXIGE(arc::posicao_de("DrawIndexedPrimitive") == 82 && arc::posicao_de("CreateQuery") == 118 && arc::posicao_de("Nada") == -1);
}

// ---------------------------------------------------------------- pular o reflexo da água

TESTE("reflexo: o codigo do shader diz quais texturas ele le") {
    constexpr uint32_t kDcl = 0x0200001F, k2d = 0x90000000, kFim = 0x0000FFFF;
    const auto s = [](uint32_t n) { return 0xA00F0800u | n; };
    const std::vector<uint32_t> agua = {0xFFFF0300, 0x0002FFFE, kDcl, kFim, kDcl, k2d, s(1), kDcl, k2d, s(15), 0x02000001, 0x800F0800, 0x80E40000, kFim};
    EXIGE(arc::lugares_lidos(agua.data(), agua.size()) == (1u << 1 | 1u << 15));  // o comentario nao conta
    const std::vector<uint32_t> entrada = {0xFFFF0300, kDcl, 0x80000005, 0x90030001, kFim};  // dcl_texcoord v1
    EXIGE(arc::lugares_lidos(entrada.data(), entrada.size()) == 0);
    const std::vector<uint32_t> antigo = {0xFFFF0104, 0x00000042, 0xB00F0000, kFim};
    EXIGE(arc::lugares_lidos(antigo.data(), antigo.size()) == 0xFFFF);              // na duvida, todas
    EXIGE(arc::lugares_lidos(agua.data(), agua.size() - 1) == 0xFFFF && arc::lugares_lidos(agua.data(), 0) == 0xFFFF);
}

// Quantos desenhos chegaram na placa em `n` quadros, por quadro.
double chegaram(Jogo& j, int n) {
    const int antes = j.placa->do_jogo["DrawIndexedPrimitive"];
    j.quadros(n);
    return static_cast<double>(j.placa->do_jogo["DrawIndexedPrimitive"] - antes) / n;
}
void escolher_reflexo(Jogo& j) {  // abre o menu, vai até a linha dele, aperta F5 e fecha
    j.apertar(VK_F7);
    j.apertar(VK_F6, 8);
    j.apertar(VK_F5);
    j.apertar(VK_F6, 2);
    j.apertar(VK_F7);
}

TESTE("reflexo: sem agua na tela, os desenhos do mapa deixam de ir para a placa") {
    Jogo& j = jogo();
    j.placa->ps_da_agua.codigo = {0xFFFF0300, 0x0200001F, 0x90000000, 0xA00F0801, 0x0000FFFF};  // le o lugar 1
    j.placa->ps_seco.codigo = {0xFFFF0300, 0x0200001F, 0x90000000, 0xA00F0800, 0x0000FFFF};     // le so o 0
    j.device->SetRenderTarget(1, nullptr);
    j.no_mapa = 60;
    j.na_agua = 5;
    j.placa->pontos_da_agua = 0;
    EXIGE(chegaram(j, 40) == 67);  // de fabrica, desligado
    escolher_reflexo(j);
    EXIGE(g_falso.ini[L"reflexo/pular"] == L"1" && arc::reflexo().estado() != arc::Reflexo::Estado::desligado);
    EXIGE(!contem(registro(), "reflexo: o mapa e o de"));  // ainda em prova
    j.quadros(12);
    EXIGE(contem(registro(), "reflexo: o mapa e o de 640x256, com 60 desenhos"));
    j.placa->vistos = 0;
    EXIGE(chegaram(j, 5) == 67 && j.placa->vistos == 25);  // so os que leem o mapa entram na pergunta
    j.quadros(35);
    EXIGE(arc::reflexo().estado() == arc::Reflexo::Estado::pulando && chegaram(j, 20) == 7);
    EXIGE(contem(registro(), "sem agua na tela, pulando 60 desenhos por quadro"));
}

TESTE("reflexo: uma imagem pequena demais, ou desenhada so de vez em quando, nao e o mapa") {
    Jogo& j = jogo();
    escolher_reflexo(j);  // desliga e liga de novo, para procurar do zero
    j.placa->mapa.face.ajustar(16, 16);
    escolher_reflexo(j);
    EXIGE(chegaram(j, 60) == 67 && arc::reflexo().estado() == arc::Reflexo::Estado::procurando);
    j.placa->mapa.face.ajustar(640, 256);
    for (int i = 0; i < 20; ++i) {
        j.no_mapa = 0;
        j.quadros(5);
        j.no_mapa = 60;
        EXIGE(chegaram(j, 5) == 67);
    }
    EXIGE(arc::reflexo().estado() == arc::Reflexo::Estado::procurando);
    j.quadros(50);
    EXIGE(chegaram(j, 10) == 7);
}

TESTE("reflexo: a agua aparece, e o mapa volta quando a placa responde") {
    Jogo& j = jogo();
    j.placa->pontos_da_agua = 1;
    EXIGE(chegaram(j, 3) < 60);
    EXIGE(chegaram(j, 40) == 67 && arc::reflexo().estado() == arc::Reflexo::Estado::desenhando);
    j.placa->pontos_da_agua = 0;
    EXIGE(chegaram(j, 30) == 67);  // meio segundo sem ver nada antes de pular
    j.quadros(5);
    EXIGE(chegaram(j, 10) == 7);
    // Sem poder perguntar, desenha.
    j.reset(1920, 1080);
    j.placa->nega_relogio = true;
    EXIGE(chegaram(j, 60) == 67);
    j.placa->nega_relogio = false;
    j.quadros(40);
    EXIGE(chegaram(j, 10) == 7);
}

TESTE("reflexo: copiar o mapa impede de pular, e desenhar em dois alvos ao mesmo tempo nunca e pulado") {
    Jogo& j = jogo();
    j.device->SetRenderTarget(1, &j.placa->outro_alvo);
    EXIGE(j.placa->ajuste.alvos[1] == &j.placa->outro_alvo && chegaram(j, 10) == 67);
    j.device->SetRenderTarget(1, nullptr);
    EXIGE(chegaram(j, 10) == 7);
    j.em_dois_alvos = 2;  // como o GTA IV faz: so os dois primeiros
    EXIGE(chegaram(j, 10) == 9);
    j.em_dois_alvos = 0;
    j.device->StretchRect(&j.placa->mapa.face, nullptr, &j.placa->mapa.face, nullptr, D3DTEXF_NONE);
    EXIGE(chegaram(j, 25) == 67);
    j.quadros(10);
    EXIGE(chegaram(j, 10) == 7);
}

TESTE("reflexo: com o raio-x e com um quadro gravado no meio") {
    Jogo& j = jogo();
    j.apertar(VK_F7);
    j.apertar(VK_F6, 5);
    j.apertar(VK_F5);  // raio-x
    const uint32_t antes = vezes("DrawIndexedPrimitive");
    EXIGE(chegaram(j, 10) == 7 && vezes("DrawIndexedPrimitive") - antes == 70);  // conta o que foi para a placa
    j.apertar(VK_F5);
    j.apertar(VK_F6, 5);
    j.apertar(VK_F7);
    EXIGE(chegaram(j, 10) == 7);
    pedir_quadro(j);
    j.quadros(1);
    EXIGE(chegaram(j, 1) == 67 && contem(registro(), "quadro salvo: 67 desenhos"));  // o gravado sai inteiro
    EXIGE(chegaram(j, 20) == 67);                                                     // e ninguem viu esse quadro
    fechar_menu(j);
    fs::remove(pasta() + "quadro.arcq");
    j.quadros(20);
    EXIGE(chegaram(j, 10) == 7);
}

TESTE("reflexo: o F9 alterna com e sem ele e diz a diferenca, e desligar devolve a tabela de sempre") {
    Jogo& j = jogo();
    j.apertar(VK_F9);
    j.quadros(20);
    j.apertar(VK_F9);
    EXIGE(contem(ultima_medicao(), " + Reflexo alternado;") && contem(registro(), "MECA UNS 30 S SEM AGUA NA TELA"));
    // Cada desenho custa: com os 60 do mapa, 0,6 ms a mais por quadro.
    j.placa->custo_do_desenho_ms = 0.01;
    j.apertar(VK_F9);
    const double media = chegaram(j, 900);
    EXIGE(media > 30 && media < 45);  // metade dos quadros com 67, metade com 7
    j.apertar(VK_F9);
    EXIGE(contem(registro(), "quadro inteiro: com 20.67 ms, sem 20.07 ms; diferenca de 0.60 ms") &&
          contem(registro(), "fora do Present: com 16.67 ms, sem 16.07 ms; diferenca de 0.60 ms") && contem(registro(), "aviso: SEM REFLEXO 20.1 MS, COM 20.7"));
    EXIGE(chegaram(j, 100) == 7);  // acabou a medicao, volta a pular sempre
    j.placa->custo_do_desenho_ms = 0;
    escolher_reflexo(j);
    EXIGE(g_falso.ini[L"reflexo/pular"] == L"0" && capa_de(j.device)->tabela == capa_de(j.device)->base);
    EXIGE(chegaram(j, 40) == 67 && arc::reflexo().estado() == arc::Reflexo::Estado::desligado);
    j.no_mapa = j.na_agua = 0;
    j.device->SetTexture(1, nullptr);
    j.device->SetPixelShader(&j.placa->ps);
    j.device->SetRenderTarget(1, &j.placa->outro_alvo);
    j.reset(1920, 1080);  // nada nosso ficou na placa
}

// ---------------------------------------------------------------- pular as sombras fora do mapa

// Um pedaço de shader de vértices, escrito à mão: cada instrução leva um registrador e lê até três.
namespace vs {
enum : uint32_t { kR = 0x80000000, kV = 0x90000000, kC = 0xA0000000, kO = 0xE0000000, kFim = 0xFFFF };
constexpr uint32_t igual(uint32_t r) { return r | 0xE40000; }
constexpr uint32_t so(uint32_t r, uint32_t k) { return r | (k * 0x55) << 16; }
constexpr uint32_t em(uint32_t r, uint32_t quais) { return r | quais << 16; }
uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

// Leva v0 pelo mundo (c0 a c3) e pela vista (c60 a c63), de um jeito diferente do jogo. `multiplica` é a operação
// da última conta, para fazer um shader errado.
std::vector<uint32_t> simples(uint32_t vista = 60, uint32_t ultima = 0x03000002) {
    return {0xFFFE0300,
            0x0200001F, 0x80000000, em(kV, 0xF),                                      // dcl_position v0
            0x0200001F, 0x80000000, em(kO, 0xF),                                      // dcl_position o0
            0x05000051, em(kC | 9, 0xF), bits(1), bits(0), bits(0), bits(0),          // def c9, 1, 0, 0, 0
            0x04000004, em(kR, 7), so(kV, 0), igual(kC), igual(kC | 3),               // mad r0.xyz, v0.x, c0, c3
            0x04000004, em(kR, 7), so(kV, 1), igual(kC | 1), igual(kR),
            0x04000004, em(kR, 7), so(kV, 2), igual(kC | 2), igual(kR),
            0x03000005, em(kR | 1, 0xF), so(kR, 0), igual(kC | vista),                // mul r1, r0.x, c60
            0x04000004, em(kR | 1, 0xF), so(kR, 1), igual(kC | (vista + 1)), igual(kR | 1),
            0x04000004, em(kR | 1, 0xF), so(kR, 2), igual(kC | (vista + 2)), igual(kR | 1),
            ultima, em(kR | 1, 0xF), igual(kR | 1), igual(kC | (vista + 3)),
            0x02000001, em(kO, 7), igual(kR | 1),                                     // mov o0.xyz, r1
            0x02000001, em(kO, 8), so(kC | 9, 0),                                     // mov o0.w, c9.x
            kFim};
}
bool serve(const std::vector<uint32_t>& c) { return arc::so_duas_matrizes(c.data(), c.size()); }
}  // namespace vs

TESTE("sombras: so reconhece o shader que faz exatamente a conta das duas matrizes") {
    EXIGE(vs::serve(vs::simples()));
    EXIGE(!vs::serve(vs::simples(64)));              // outra matriz
    EXIGE(!vs::serve(vs::simples(60, 0x03000005)));  // multiplica no lugar de somar
    std::vector<uint32_t> c = vs::simples();
    c.pop_back();
    EXIGE(!vs::serve(c) && !vs::serve({}) && !vs::serve({0xFFFE0300, vs::kFim}));  // sem fim, vazio e sem nada
    c = vs::simples();
    c[0] = 0xFFFE0200;
    EXIGE(!vs::serve(c));  // outro modelo
    c = vs::simples();
    c.insert(c.end() - 1, {0x02000001, vs::em(vs::kO, 8), vs::so(vs::kR | 1, 3)});  // termina com perspectiva
    EXIGE(!vs::serve(c));
    c = vs::simples();
    c.insert(c.end() - 1, {0x0300005F, vs::em(vs::kR, 0xF), vs::igual(vs::kR), vs::igual(vs::kV)});  // le uma textura
    EXIGE(!vs::serve(c));
    c = vs::simples();
    c[18] |= 0x2000;  // endereco relativo, como nos bonecos
    EXIGE(!vs::serve(c));
}

TESTE("sombras: a caixa so esta fora quando nenhum canto dela pode cair no mapa") {
    // Contra a conta feita canto a canto, com matrizes sorteadas.
    uint32_t semente = 7;
    const auto sorteio = [&](float ate) {
        semente = semente * 1664525u + 1013904223u;
        return (static_cast<float>(semente >> 8) / (1 << 23) - 1) * ate;
    };
    const arc::Janela j = {{0, 0}, {256, 256}, false};
    int fora = 0, dentro = 0;
    for (int vez = 0; vez < 20000; ++vez) {
        arc::Caixa c;
        float m[16], v[16];
        for (int i = 0; i < 3; ++i) c.meio[i] = sorteio(3), c.metade[i] = std::fabs(sorteio(1));
        for (float& x : m) x = sorteio(1);
        for (float& x : v) x = sorteio(1);
        float menor[2] = {1e9f, 1e9f}, maior[2] = {-1e9f, -1e9f};
        for (int canto = 0; canto < 8; ++canto) {
            float p[3], w[3];
            for (int i = 0; i < 3; ++i) p[i] = c.meio[i] + (canto >> i & 1 ? 1.f : -1.f) * c.metade[i];
            for (int k = 0; k < 3; ++k) w[k] = p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k] + m[12 + k];
            for (int k = 0; k < 2; ++k) {
                const float x = w[0] * v[k] + w[1] * v[4 + k] + w[2] * v[8 + k] + v[12 + k];
                menor[k] = std::min(menor[k], x);
                maior[k] = std::max(maior[k], x);
            }
        }
        const float longe = std::max({menor[0], menor[1], -maior[0], -maior[1]});  // mais que 1: fora por algum lado
        const bool disse = arc::nao_pinta(c, m, v, j);
        if (longe > 1.05f) {
            ++fora;
            EXIGE(disse);
        } else if (longe < 1) {
            ++dentro;
            EXIGE(!disse);
        }
    }
    EXIGE(fora > 2000 && dentro > 2000);
    const float nada = std::nanf(""), m[16] = {nada}, v[16] = {nada};
    EXIGE(!arc::nao_pinta({{9, 9, 9}, {1, 1, 1}}, m, v, j));  // numero invalido: desenha
}

TESTE("sombras: um objeto que cabe entre dois centros nao pinta nada; se encosta num centro, e desenhado") {
    const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // Um objeto de 0,4 ponto, com o meio em (x, y) pontos de um mapa de 256 que comeca em (8, 8).
    const auto pula = [&](float x, float y, bool por_centro = true, float metade = 0.2f) {
        const arc::Janela j = {{8, 8}, {256, 256}, por_centro};
        return arc::nao_pinta({{(x - 8) / 128 - 1, 1 - (y - 8) / 128, 0}, {metade / 128, metade / 128, 1}}, m, m, j);
    };
    EXIGE(pula(100.5f, 100.5f) && pula(100.5f, 100) && pula(100, 100.5f));  // basta caber num dos lados
    EXIGE(!pula(100, 100) && !pula(100.1f, 99.9f) && !pula(100.19f, 100));
    EXIGE(!pula(100.5f, 100.5f, false));                                    // varias amostras por ponto
    EXIGE(!pula(100.5f, 100.5f, true, 0.49f) && !pula(100.5f, 100.5f, true, 3));
}

constexpr auto kTriangulos = D3DPT_TRIANGLELIST;

// Uma cena de sombra: `dentro` malhas no mapa e `fora` malhas longe dele, cada uma com o seu buffer.
struct CenaDeSombra {
    Jogo& j = jogo();
    std::deque<MalhaDoJogo> malhas;
    FormatoDoJogo formato;
    ShaderDeVertices simples, boneco;
    void (*no_meio)(CenaDeSombra&) = nullptr;  // entre os ajustes e os desenhos

    CenaDeSombra(int dentro, int fora) {
        arc::sombras().soltar();  // estes objetos nascem sem passar pelo device
        formato.partes = {{0, 4, 2, 0, 0, 0}, D3DDECL_END()};
        simples.codigo = vs::simples();
        boneco.codigo = vs::simples(64);
        for (int i = 0; i < dentro + fora; ++i) {
            const float x = i < dentro ? 0.f : 5.f;
            malhas.emplace_back().v = {99, x, 0, 0, 99, x + 0.5f, 0, 0, 99, x, 0.5f, 0, 99, x, 0, 0.5f};  // a posicao vem depois de um numero
        }
    }
    static void matriz(IDirect3DDevice9* d, UINT onde, float x = 0) {
        const float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1};
        d->SetVertexShaderConstantF(onde, m, 4);
    }
    // Quantos desenhos chegaram na placa, neste quadro.
    int quadro(float mundo = 0) {
        IDirect3DDevice9* d = j.device;
        const int antes = j.placa->do_jogo["DrawIndexedPrimitive"];
        const Ajuste guardado = j.placa->ajuste;
        j.placa->ajuste.estados[D3DRS_FILLMODE] = D3DFILL_SOLID;
        matriz(d, 60);
        d->SetRenderTarget(0, &j.placa->sombra);
        d->SetVertexShader(&simples);
        d->SetVertexDeclaration(&formato);
        d->SetStreamSourceFreq(0, 1);
        for (MalhaDoJogo& m : malhas) {
            matriz(d, 0, mundo);
            d->SetStreamSource(0, &m, 0, 16);
            if (no_meio) no_meio(*this);
            d->DrawIndexedPrimitive(kTriangulos, 0, 0, 4, 0, 1);
        }
        const int chegaram = j.placa->do_jogo["DrawIndexedPrimitive"] - antes;
        d->SetRenderTarget(0, &j.placa->tela);
        d->DrawIndexedPrimitive(kTriangulos, 0, 0, 4, 0, 1);  // fora do mapa de sombra, nada e pulado
        EXIGE(j.placa->do_jogo["DrawIndexedPrimitive"] - antes == chegaram + 1);
        j.placa->ajuste = guardado;
        j.quadros(1);
        return chegaram;
    }
};
void escolher_sombras(Jogo& j) {
    j.apertar(VK_F7);
    j.apertar(VK_F6, 9);
    j.apertar(VK_F5);
    j.apertar(VK_F6);
    j.apertar(VK_F7);
}

TESTE("sombras: pula so o que cai fora, e so com a opcao ligada") {
    CenaDeSombra c(3, 4);
    EXIGE(c.quadro() == 7 && c.quadro() == 7 && c.malhas[0].leituras == 0);  // de fabrica, desligado
    escolher_sombras(c.j);
    EXIGE(g_falso.ini[L"sombras/pular"] == L"1" && arc::sombras().estado() == arc::Sombras::Estado::procurando);
    EXIGE(c.quadro() == 3 && c.quadro() == 3 && arc::sombras().pulados() == 4 && arc::sombras().estado() == arc::Sombras::Estado::ligado);
    EXIGE(contem(registro(), "sombras: pulando 4 desenhos que nao pintam nada"));
    for (const MalhaDoJogo& m : c.malhas) EXIGE(m.leituras == 1);  // cada malha e lida uma vez
    EXIGE(c.quadro(-5) == 4);   // o mundo anda: agora sao as outras que caem fora
    c.no_meio = [](CenaDeSombra& x) {  // numa janela de um ponto so, as que estao no mapa cabem entre dois centros
        const D3DVIEWPORT9 v = {0, 0, 1, 1, 0, 1};
        x.j.device->SetViewport(&v);
    };
    EXIGE(c.quadro() < 3);
    c.no_meio = nullptr;
    EXIGE(c.quadro(-9) == 0 && c.quadro(0.6f) == 3 && c.quadro(1.2f) == 0);
}

TESTE("sombras: na duvida, desenha") {
    CenaDeSombra c(0, 5);
    EXIGE(c.quadro() == 0);
    const auto com = [&](void (*f)(CenaDeSombra&)) {
        c.no_meio = f;
        const int n = c.quadro();
        c.no_meio = nullptr;
        EXIGE(c.quadro() == 0);
        return n;
    };
    EXIGE(com([](CenaDeSombra& x) { x.j.device->SetVertexShader(&x.boneco); }) == 5);
    EXIGE(com([](CenaDeSombra& x) { x.j.device->SetStreamSourceFreq(0, 0x40000002); }) == 5);
    EXIGE(com([](CenaDeSombra& x) { x.j.device->SetFVF(2); }) == 5);
    EXIGE(com([](CenaDeSombra& x) { x.j.device->SetRenderState(D3DRS_FILLMODE, D3DFILL_SOLID); }) == 5);
    EXIGE(com([](CenaDeSombra& x) { x.j.device->BeginStateBlock(); }) == 5);
    EXIGE(com([](CenaDeSombra& x) { x.j.device->SetStreamSource(0, &x.malhas[0], 48, 16); }) == 5);  // passaria do fim
    EXIGE(com([](CenaDeSombra& x) { CenaDeSombra::matriz(x.j.device, 60, -5); }) == 5);              // a vista anda
    EXIGE(com([](CenaDeSombra& x) { const float m[4] = {-5, 0, 0, 1}; x.j.device->SetVertexShaderConstantF(3, m, 1); }) == 5);
    c.formato.partes[0].Type = 3;  // a posicao tem quatro numeros
    arc::sombras().soltar();
    EXIGE(c.quadro() == 5);
    c.formato.partes[0].Type = 2;
    for (MalhaDoJogo& m : c.malhas) m.uso = D3DUSAGE_DYNAMIC;  // o jogo reescreve o tempo todo
    arc::sombras().soltar();
    EXIGE(c.quadro() == 5 && c.malhas[0].leituras == 1);
}

TESTE("sombras: uma malha nova no mesmo endereco, ou reescrita, e lida de novo ou deixa de ser pulada") {
    CenaDeSombra c(0, 5);
    EXIGE(c.quadro() == 0);
    const std::vector<float> dentro = {99, 0, 0, 0, 99, 0.5f, 0, 0, 99, 0, 0.5f, 0, 99, 0, 0, 0.5f};
    c.malhas[0].v = dentro;
    c.j.placa->proximo_buffer = &c.malhas[0];
    IDirect3DVertexBuffer9* b = nullptr;
    c.j.device->CreateVertexBuffer(64, 8, 0, D3DPOOL_DEFAULT, &b, nullptr);
    c.j.placa->proximo_buffer = nullptr;
    EXIGE(b == &c.malhas[0] && c.quadro() == 1);
    c.malhas[1].v = dentro;  // por cima, sem criar outro
    for (int i = 0; i < 310; ++i) c.quadro();
    EXIGE(c.quadro() == 2 && contem(registro(), "sombras: o jogo reescreveu uma malha"));
}

TESTE("sombras: se a placa nao tem o que o jogo pediu, para de pular") {
    CenaDeSombra c(0, 5);
    c.no_meio = [](CenaDeSombra& x) { x.j.placa->constantes[3][0] = -5; };  // um bloco de estado mudou por fora
    EXIGE(c.quadro() == 5 && contem(registro(), "sombras: os ajustes da placa nao sao os que o jogo pediu"));
    c.no_meio = nullptr;
    EXIGE(c.quadro() == 5);
}

TESTE("sombras: muitas malhas novas sao lidas aos poucos, com o raio-x e com um quadro gravado no meio") {
    CenaDeSombra c(0, 80);
    EXIGE(c.quadro() == 48 && c.quadro() == 16 && c.quadro() == 0);
    c.j.apertar(VK_F7);
    c.j.apertar(VK_F6, 5);
    c.j.apertar(VK_F5);  // raio-x
    const uint32_t antes = vezes("DrawIndexedPrimitive");
    EXIGE(c.quadro() == 0 && vezes("DrawIndexedPrimitive") - antes == 1);
    c.j.apertar(VK_F5);
    c.j.apertar(VK_F6, 5);
    c.j.apertar(VK_F7);
    EXIGE(c.quadro() == 0);
}

TESTE("sombras: o F9 alterna pulando e desenhando tudo, e diz a diferenca") {
    CenaDeSombra c(3, 60);
    c.j.placa->custo_do_desenho_ms = 0.01;
    c.quadro();
    c.quadro();
    c.j.apertar(VK_F9);
    int soma = 0;
    for (int i = 0; i < 900; ++i) soma += c.quadro();
    EXIGE(soma > 900 * 25 && soma < 900 * 45);
    c.j.apertar(VK_F9);
    EXIGE(contem(ultima_medicao(), " + Sombras alternadas") && contem(registro(), "sombras alternadas, quadro inteiro: com 20.64 ms, sem 20.04 ms; diferenca de 0.60 ms"));
    EXIGE(contem(registro(), "aviso: PULANDO 20.0 MS, SEM PULAR 20.6") && c.quadro() == 3);
    c.j.placa->custo_do_desenho_ms = 0;
    c.j.reset(1920, 1080);
    EXIGE(c.quadro() == 34 && c.quadro() == 3);  // o Reset faz ler tudo de novo, 32 por quadro
    escolher_sombras(c.j);
    EXIGE(g_falso.ini[L"sombras/pular"] == L"0" && capa_de(c.j.device)->tabela == capa_de(c.j.device)->base && c.quadro() == 63);
}

// ---------------------------------------------------------------- outros caminhos

TESTE("o jogo recebe sempre a mesma capa, e o Windows sempre o verdadeiro") {
    Jogo& j = jogo();
    void* saida = nullptr;
    const GUID ex = {0xb18b10ce, 0, 0, {}};
    EXIGE(j.device->QueryInterface(ex, &saida) != D3D_OK && !saida);
    j.placa->tem_ex = true;
    EXIGE(j.device->QueryInterface(ex, &saida) == D3D_OK && saida == j.device && j.device->Release() == 1);
    IDirect3DSwapChain9 *a = nullptr, *b = nullptr;
    EXIGE(j.device->GetSwapChain(0, &a) == D3D_OK && j.device->GetSwapChain(0, &b) == D3D_OK && a == b && a != &j.placa->troca);
    IDirect3DDevice9* volta = nullptr;
    EXIGE(a->GetDevice(&volta) == D3D_OK && volta == j.device);
    volta->Release();
    const int antes = j.placa->copias;
    EXIGE(a->Present(nullptr, nullptr, nullptr, nullptr, 0) == D3D_OK && j.placa->copias == antes + 1);
    a->Release();
    b->Release();
    EXIGE(j.placa->troca.refs == 1 && j.placa->refs == 1);
}

TESTE("FusionFix em Vulkan: o Present chama outro por dentro e conta uma vez so") {
    Jogo& j = jogo();
    j.reset(1920, 1080);  // solta o que os efeitos tinham na placa anterior
    Placa* primeira = j.placa;
    IDirect3DDevice9* guardado = j.device;
    g_d3d.como_dxvk = true;
    g_falso.quem_desenha = L"Z:\\GTAIV\\vulkan.dll";
    j.criar();
    j.quadros(10);
    EXIGE(j.placa->entregues == 10 && j.placa->copias == 10);
    j.apertar(VK_F9);
    j.quadros(5);
    j.apertar(VK_F9);
    EXIGE(contem(ultima_medicao(), ";Vulkan;"));
    j.reset(1920, 1080);
    g_d3d.como_dxvk = false;
    j.placa = primeira;
    j.device = guardado;
}

// ---------------------------------------------------------------- escala

TESTE("escala: so em tela cheia, menor que o monitor e sem antialiasing") {
    const arc::ModoDaTela m{1920, 1080, 60};
    const auto pode = [&](bool ligada, UINT l, UINT a, bool janela = false, bool aa = false, bool travavel = false, UINT placa = 0) {
        return arc::decidir_escala(ligada, l, a, janela, aa, travavel, placa, m).ampliar;
    };
    EXIGE(pode(true, 1600, 900) && pode(true, 1280, 720) && pode(true, 1920, 900));
    EXIGE(!pode(false, 1600, 900) && !pode(true, 1600, 900, true) && !pode(true, 1600, 900, false, true));
    EXIGE(!pode(true, 1600, 900, false, false, true) && !pode(true, 1600, 900, false, false, false, 1));
    EXIGE(!pode(true, 1920, 1080) && !pode(true, 1940, 1080) && !pode(true, 0, 900));
    EXIGE(!arc::decidir_escala(true, 1600, 900, false, false, false, 0, {}).ampliar);
}

// O jogo pede `l` x `a` em tela cheia, a 75 Hz.
D3DPRESENT_PARAMETERS tela_cheia(UINT l, UINT a) {
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = l;
    pp.BackBufferHeight = a;
    pp.BackBufferFormat = D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.FullScreen_RefreshRateInHz = 75;
    pp.PresentationInterval = 1;
    return pp;
}

D3DSURFACE_DESC tela_do_jogo(IDirect3DDevice9* d, IDirect3DSurface9** saida = nullptr) {
    IDirect3DSurface9* s = nullptr;
    EXIGE(d->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &s) == D3D_OK && s);
    D3DSURFACE_DESC desc = {};
    s->GetDesc(&desc);
    if (saida) *saida = s;
    s->Release();
    return desc;
}

struct Guardado {
    Placa* placa;
    IDirect3DDevice9* device;
    D3DPRESENT_PARAMETERS pp;
};
Guardado g_antes_da_escala;

TESTE("escala: placa no tamanho do monitor, jogo numa tela de mentira") {
    Jogo& j = jogo();
    j.reset(1920, 1080);  // solta o que os efeitos tinham na placa anterior
    g_antes_da_escala = {j.placa, j.device, j.pp};
    g_falso.ini[L"escala/ligada"] = L"1";
    j.pp = tela_cheia(1600, 900);
    EXIGE(j.d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &j.pp, &j.device) == D3D_OK);
    j.placa = g_d3d.ultima;
    // A placa abriu no tamanho e na frequência da área de trabalho; o jogo vê o que pediu.
    EXIGE(g_d3d.ultimo_pp.BackBufferWidth == 1920 && g_d3d.ultimo_pp.BackBufferHeight == 1080 &&
          g_d3d.ultimo_pp.FullScreen_RefreshRateInHz == 60 && j.placa->tela.largura == 1920);
    EXIGE(j.pp.BackBufferWidth == 1600 && j.pp.BackBufferHeight == 900 && j.pp.FullScreen_RefreshRateInHz == 75);
    IDirect3DSurface9* do_jogo = nullptr;
    const D3DSURFACE_DESC desc = tela_do_jogo(j.device, &do_jogo);
    EXIGE(do_jogo != &j.placa->tela && desc.Width == 1600 && desc.Height == 900 && desc.Format == D3DFMT_X8R8G8B8);
    EXIGE(j.placa->ajuste.alvos[0] == do_jogo);  // é nela que o jogo começa a desenhar
    // Pela swap chain, o mesmo.
    IDirect3DSwapChain9* troca = nullptr;
    EXIGE(j.device->GetSwapChain(0, &troca) == D3D_OK);
    IDirect3DSurface9* pela_troca = nullptr;
    EXIGE(troca->GetBackBuffer(0, D3DBACKBUFFER_TYPE_MONO, &pela_troca) == D3D_OK && pela_troca == do_jogo);
    pela_troca->Release();
    D3DPRESENT_PARAMETERS visto = {};
    D3DDISPLAYMODE modo = {}, modo2 = {};
    EXIGE(troca->GetPresentParameters(&visto) == D3D_OK && visto.BackBufferWidth == 1600 && visto.BackBufferHeight == 900);
    EXIGE(troca->GetDisplayMode(&modo) == D3D_OK && modo.Width == 1600 && modo.Height == 900);
    EXIGE(j.device->GetDisplayMode(0, &modo2) == D3D_OK && modo2.Width == 1600 && modo2.Height == 900);
    troca->Release();
    EXIGE(contem(registro(), "escala: o jogo desenha em 1600x900 > 1920x1080 (tela cheia)"));
}

TESTE("escala: uma passada por quadro amplia, com ou sem os efeitos") {
    Jogo& j = jogo();
    const int antes = j.placa->ampliacoes;
    j.quadros(10);  // confere, a cada quadro, que o jogo recebe a placa como deixou
    EXIGE(j.placa->ampliacoes == antes + 10 && j.placa->ampliacoes_simples == 0 && j.placa->ultimos_ajustes[0] > 0);
    j.apertar(VK_F7);
    j.apertar(VK_F5);  // desliga os efeitos: a passada continua, só ampliando
    j.apertar(VK_F7);
    const int depois = j.placa->ampliacoes;
    j.quadros(5);
    EXIGE(j.placa->ampliacoes == depois + 5);
    for (float a : j.placa->ultimos_ajustes) EXIGE(a == 0);
    j.apertar(VK_F9);
    j.quadros(5);
    j.apertar(VK_F9);
    EXIGE(contem(ultima_medicao(), " + Escala;Vulkan;1600x900;") || contem(ultima_medicao(), " + Escala;DirectX 9;1600x900;"));
}

TESTE("gravar quadro: com a escala, grava a tela em que o jogo desenha, e nao a do monitor") {
    Jogo& j = jogo();
    pedir_quadro(j);
    j.quadros(2);
    const std::string t = ler_arquivo(pasta() + "quadro.arcq");
    const arc::quadro_gravado::Recurso tela = arc::quadro_gravado::ler_em<arc::quadro_gravado::Recurso>(reinterpret_cast<const uint8_t*>(t.data()), 20);
    EXIGE(tela.id == 1 && tela.classe == arc::quadro_gravado::kTela && tela.largura == 1600 && tela.altura == 900);
    EXIGE(contem(t, "resolucao=1600x900\n"));
    fechar_menu(j);
    fs::remove(pasta() + "quadro.arcq");
}

TESTE("escala: a imagem e ampliada pela curva, sem andar meio ponto") {
    Jogo& j = jogo();
    j.apertar(VK_F8);  // o painel não cabe numa tela de 64x36
    g_falso.relogio_ms += 6000;  // e nenhum aviso
    g_d3d.area_de_trabalho = {64, 36, 60, D3DFMT_X8R8G8B8};
    IDirect3D9* d3d = reinterpret_cast<decltype(&create9_do_outro_mod)>(*j.programa.lista(1))(32);  // guarda o monitor novo
    D3DPRESENT_PARAMETERS pp = tela_cheia(32, 18);
    IDirect3DDevice9* d = nullptr;
    EXIGE(d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &pp, &d) == D3D_OK);
    Placa* placa = g_d3d.ultima;
    IDirect3DSurface9* s = nullptr;
    tela_do_jogo(d, &s);
    Textura& quadro = *static_cast<Face*>(s)->dona;
    // Uma rampa: vermelho cresce com x, verde com y.
    for (UINT y = 0; y < 18; ++y) {
        for (UINT x = 0; x < 32; ++x) quadro.px[y * 32 + x] = 0xFF000080u | (8 * x) << 16 | (8 * y) << 8;
    }
    placa->calcular = true;
    EXIGE(d->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK && placa->ampliacoes == 1);
    // O ponto x da tela mostra o lugar (x + 0,5) / 2 - 0,5 do quadro do jogo; a curva refaz a rampa.
    for (int y = 4; y < 32; ++y) {
        for (int x = 4; x < 60; ++x) {
            const uint32_t p = placa->tela.px[static_cast<size_t>(y) * 64 + static_cast<size_t>(x)];
            EXIGE(perto(p >> 16 & 0xFF, 4.0 * x - 2, 1.01) && perto(p >> 8 & 0xFF, 4.0 * y - 2, 1.01) && (p & 0xFF) == 0x80);
        }
    }
    // Liso continua liso, até nas bordas.
    for (uint32_t& p : quadro.px) p = 0xFF336699u;
    EXIGE(d->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK);
    for (uint32_t p : placa->tela.px) EXIGE((p & 0xFFFFFF) == 0x336699);
    pp.Windowed = TRUE;  // sai da escala, e a tela de mentira sai da placa
    EXIGE(d->Reset(&pp) == D3D_OK && g_na_placa == 0);
    g_d3d.area_de_trabalho = {1920, 1080, 60, D3DFMT_X8R8G8B8};
    reinterpret_cast<decltype(&create9_do_outro_mod)>(*j.programa.lista(1))(32);
    j.apertar(VK_F8);
}

TESTE("escala: o Reset solta a tela de mentira e volta no tamanho novo") {
    Jogo& j = jogo();
    j.pp = tela_cheia(1600, 900);
    EXIGE(j.device->Reset(&j.pp) == D3D_OK);  // o Direct3D recusaria se a tela de mentira continuasse na placa
    j.pp = tela_cheia(1280, 720);
    EXIGE(j.device->Reset(&j.pp) == D3D_OK);
    EXIGE(j.placa->ultimo_reset.BackBufferWidth == 1920 && j.pp.BackBufferWidth == 1280 && j.pp.FullScreen_RefreshRateInHz == 75);
    IDirect3DSurface9* do_jogo = nullptr;
    const D3DSURFACE_DESC desc = tela_do_jogo(j.device, &do_jogo);
    EXIGE(desc.Width == 1280 && desc.Height == 720 && j.placa->ajuste.alvos[0] == do_jogo);
    const int antes = j.placa->ampliacoes;
    j.quadros(5);
    EXIGE(j.placa->ampliacoes == antes + 5);
}

TESTE("escala: em janela, ou ja no tamanho do monitor, nao amplia nada") {
    Jogo& j = jogo();
    j.pp = tela_cheia(1600, 900);
    j.pp.Windowed = TRUE;
    EXIGE(j.device->Reset(&j.pp) == D3D_OK && j.placa->ultimo_reset.BackBufferWidth == 1600);
    IDirect3DSurface9* do_jogo = nullptr;
    tela_do_jogo(j.device, &do_jogo);
    EXIGE(do_jogo == &j.placa->tela && contem(registro(), "escala: nao amplia, so funciona em tela cheia"));
    const int antes = j.placa->ampliacoes;
    j.quadros(3);
    EXIGE(j.placa->ampliacoes == antes);
    j.pp = tela_cheia(1920, 1080);
    EXIGE(j.device->Reset(&j.pp) == D3D_OK && contem(registro(), "o jogo ja esta no tamanho do monitor"));
}

TESTE("escala: se a passada falhar, a placa amplia sozinha") {
    Jogo& j = jogo();
    j.pp = tela_cheia(1600, 900);
    EXIGE(j.device->Reset(&j.pp) == D3D_OK);
    j.placa->nega_leitura = true;  // sem ler os ajustes do jogo, a passada não roda
    j.quadros(3);
    j.placa->nega_leitura = false;
    EXIGE(j.placa->ampliacoes_simples == 3 && contem(registro(), "escala: a ampliacao com a curva falhou"));
}

TESTE("escala: se a tela de mentira ou o monitor falharem, segue sem") {
    Jogo& j = jogo();
    j.placa->nega_textura_de_largura = 1280;
    j.pp = tela_cheia(1280, 720);
    EXIGE(j.device->Reset(&j.pp) == D3D_OK);
    EXIGE(j.placa->ultimo_reset.BackBufferWidth == 1280 && j.pp.BackBufferWidth == 1280);  // refeito como o jogo pediu
    IDirect3DSurface9* do_jogo = nullptr;
    tela_do_jogo(j.device, &do_jogo);
    EXIGE(do_jogo == &j.placa->tela && contem(registro(), "escala: desligada nesta placa, a tela de mentira falhou"));
    j.placa->nega_textura_de_largura = 0;
    // Um device novo tenta de novo. Se a placa não abrir no tamanho do monitor, abre no do jogo.
    g_d3d.recusa_largura = 1920;
    j.pp = tela_cheia(1600, 900);
    EXIGE(j.d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &j.pp, &j.device) == D3D_OK);
    j.placa = g_d3d.ultima;
    g_d3d.recusa_largura = 0;
    EXIGE(j.placa->tela.largura == 1600 && j.pp.BackBufferWidth == 1600 && contem(registro(), "o CreateDevice no tamanho do monitor falhou"));
    j.quadros(3);
}

TESTE("escala: desligada no launcher, nada muda") {
    Jogo& j = jogo();
    g_falso.ini[L"escala/ligada"] = L"0";
    j.pp = tela_cheia(1600, 900);
    EXIGE(j.d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &j.pp, &j.device) == D3D_OK);
    j.placa = g_d3d.ultima;
    EXIGE(g_d3d.ultimo_pp.BackBufferWidth == 1600 && j.placa->tela.largura == 1600);
    IDirect3DSurface9* do_jogo = nullptr;
    tela_do_jogo(j.device, &do_jogo);
    EXIGE(do_jogo == &j.placa->tela);
    j.quadros(3);
    j.reset(1920, 1080);
    j.placa = g_antes_da_escala.placa;
    j.device = g_antes_da_escala.device;
    j.pp = g_antes_da_escala.pp;
    j.apertar(VK_F7);
    j.apertar(VK_F5);  // os efeitos voltam como estavam
    j.apertar(VK_F7);
}

TESTE("caminho Ex e DirectX 12 (9on12)") {
    g_falso.quem_desenha = L"C:\\Windows\\SysWOW64\\D3D9.DLL";
    g_falso.com_9on12 = true;
    IDirect3D9Ex* d3d = nullptr;
    EXIGE(reinterpret_cast<decltype(&create9ex_do_outro_mod)>(*jogo().programa.lista(2))(32, &d3d) == D3D_OK && d3d != &g_d3d);
    IDirect3DDevice9Ex* d = nullptr;
    EXIGE(d3d->CreateDeviceEx(0, D3DDEVTYPE_ZERO, nullptr, 0, &jogo().pp, nullptr, &d) == D3D_OK && d != g_d3d.ultima);
    for (int i = 0; i < 3; ++i) EXIGE(d->PresentEx(nullptr, nullptr, nullptr, nullptr, 0) == D3D_OK);
    EXIGE(g_d3d.ultima->copias == 3 && contem(registro(), "DirectX 12 (9on12)"));
}

// ---------------------------------------------------------------- o motor próprio no lugar do Direct3D

struct MotorFalso final : Direct3DFalso {
    HRESULT CreateDevice(UINT, D3DDEVTYPE, HWND, DWORD, D3DPRESENT_PARAMETERS* p, IDirect3DDevice9**) override {
        p->BackBufferWidth = 1;  // e o pedido do jogo tem que voltar inteiro para o de sempre
        return D3DERR_NOTAVAILABLE;
    }
    UINT GetAdapterModeCount(UINT, D3DFORMAT) override { return 99; }
} g_motor_falso;
IDirect3D9* WINAPI create9_do_motor(UINT) { return &g_motor_falso; }
IDirect3D9* pedir_d3d() { return reinterpret_cast<decltype(&create9_do_outro_mod)>(*jogo().programa.lista(1))(32); }

TESTE("motor proprio: vem desligado, e sem ele nenhuma DLL e aberta") {
    g_falso.dll_do_motor = reinterpret_cast<void*>(&create9_do_motor);
    EXIGE(pedir_d3d() == jogo().d3d && g_falso.dlls_abertas == 0);
}

TESTE("motor proprio: sem a DLL, ou se a ultima vez acabou mal, ele se desliga e o jogo segue") {
    g_falso.dll_do_motor = nullptr;
    g_falso.ini[L"motor/ligado"] = L"1";
    EXIGE(pedir_d3d() == jogo().d3d && g_falso.dlls_abertas == 1 && g_falso.ini[L"motor/ligado"] == L"0");
    EXIGE(contem(registro(), "arcspot_motor.dll nao abriu"));
    g_falso.dll_do_motor = reinterpret_cast<void*>(&create9_do_motor);
    g_falso.ini[L"motor/ligado"] = L"1";
    std::ofstream(pasta() + "motor_abrindo.txt") << "x";
    EXIGE(pedir_d3d() == jogo().d3d && g_falso.dlls_abertas == 1 && g_falso.ini[L"motor/ligado"] == L"0");
    EXIGE(!fs::exists(pasta() + "motor_abrindo.txt") && contem(registro(), "fechou antes de o motor se firmar"));
}

TESTE("motor proprio: se o CreateDevice dele falha, o jogo recebe o device de sempre") {
    g_falso.ini[L"motor/ligado"] = L"1";
    IDirect3D9* const d3d = pedir_d3d();
    EXIGE(d3d != jogo().d3d && fs::exists(pasta() + "motor_abrindo.txt"));
    EXIGE(d3d->GetAdapterModeCount(0, D3DFMT_X8R8G8B8) == 7);  // quem fala da placa e do monitor é o de sempre
    IDirect3DDevice9* d = nullptr;
    D3DPRESENT_PARAMETERS pp = {};
    pp.BackBufferWidth = 1280;
    pp.BackBufferHeight = 720;
    EXIGE(d3d->CreateDevice(0, D3DDEVTYPE_ZERO, nullptr, 0x44, &pp, &d) == D3D_OK && d && pp.BackBufferWidth == 1280);
    EXIGE(d->Present(nullptr, nullptr, nullptr, nullptr) == D3D_OK);
    EXIGE(g_falso.ini[L"motor/ligado"] == L"0" && !fs::exists(pasta() + "motor_abrindo.txt") && contem(registro(), "o CreateDevice dele falhou"));
}

TESTE("uma queda fica anotada com a DLL, e o erro segue para o jogo") {
    EXCEPTION_RECORD r = {EXCEPTION_STACK_OVERFLOW, reinterpret_cast<void*>(0x1234)};
    EXCEPTION_POINTERS e = {&r};
    EXIGE(g_vigia_de_erros(&e) == EXCEPTION_CONTINUE_SEARCH);
    r.ExceptionCode = 0xE06D7363;  // excecao comum de C++: nao e queda
    g_vigia_de_erros(&e);
    const std::string t = registro();
    EXIGE(contem(t, "QUEDA: codigo c00000fd") && contem(t, "outro.dll") && !contem(t, "e06d7363"));
}

int main() {
    fs::remove_all(g_falso.pasta);
    fs::create_directories(g_falso.pasta);
    return rodar_testes();
}
