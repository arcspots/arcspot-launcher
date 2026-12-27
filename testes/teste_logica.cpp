// As partes que são só conta: medição, painel, menu, teclas e a matemática dos efeitos.
#include "../camada/diagnostico.h"
#include "../camada/comparacao.h"
#include "../camada/menu.h"
#include "../camada/painel.h"
#include "../camada/quadros.h"
#include "../camada/teclas.h"
#include "comum.h"
#include "hlsl_em_cpp.h"

using namespace arc;
using hlsl::float3;

namespace {

int em_byte(float c) { return static_cast<int>(std::lround(c * 255)); }
float3 cinza(float c) { return {c, c, c}; }

bool cabe_na_tela(const std::vector<Retangulo>& r, unsigned largura, unsigned altura) {
    for (const Retangulo& q : r) {
        if (q.x < 0 || q.y < 0 || q.l < 0 || q.a < 0 || q.x + q.l > static_cast<float>(largura) || q.y + q.a > static_cast<float>(altura)) return false;
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------- medição

TESTE("resumo: 100 quadros iguais dao o FPS certo") {
    const std::vector<Quadro> q(100, Quadro{25.f, 4.f});
    const Resumo r = resumir(q);
    EXIGE(perto(r.fps, 40, 0.01) && perto(r.um_porcento, 40, 0.01) && perto(r.espera_ms, 4, 0.001) && perto(r.duracao_s, 2.5, 0.001));
}

TESTE("resumo: o 1% pior aparece no 1% low, e nao some na media") {
    std::vector<Quadro> q(1000, Quadro{10.f, 0.f});
    for (int i = 0; i < 20; ++i) q[static_cast<size_t>(i * 50)].total_ms = 50;
    const Resumo r = resumir(q);
    EXIGE(perto(r.um_porcento, 20, 0.01) && r.fps > 90);
}

TESTE("resumo: custo da camada e dos efeitos, sem contar quadro sem resposta da placa") {
    std::vector<Quadro> q(10, Quadro{20.f, 1.f, 0.5f, -1, true});
    for (int i = 0; i < 4; ++i) q[static_cast<size_t>(i)].efeitos_ms = 0.3f;
    const Resumo r = resumir(q);
    EXIGE(perto(r.camada_ms, 0.5, 1e-6) && perto(r.efeitos_ms, 0.3, 1e-6));
    EXIGE(resumir(std::vector<Quadro>(5, Quadro{20.f, 1.f})).efeitos_ms < 0);
}

TESTE("medidor: o FPS grande reage em 1 segundo; o resto continua olhando 5") {
    Medidor m;
    for (int i = 0; i < 200; ++i) m.quadro({20.f, 1.f});  // 4 s a 50 FPS
    m.quadro({2000.f, 1.f});                              // uma travada de 2 s
    for (int i = 0; i < 60; ++i) m.quadro({20.f, 1.f});   // e 1,2 s a 50 FPS de novo
    EXIGE(perto(m.fps_agora(), 50, 0.5) && m.resumo().fps < 31);  // nos 5 s, a travada ainda pesa
}

TESTE("medidor: grava so entre comecar e parar, e a janela do painel nao cresce sem fim") {
    Medidor m;
    for (int i = 0; i < 20000; ++i) m.quadro({3.f, 1.f});
    EXIGE(m.janela().size() < 2000 && !m.gravando());  // só os últimos segundos
    m.comecar();
    for (int i = 0; i < 7; ++i) m.quadro({16.f, 1.f});
    EXIGE(m.gravando() && m.parar().size() == 7 && !m.gravando() && m.parar().empty());
}

// ---------------------------------------------------------------- comparar com e sem o reflexo

// Blocos alternados; a cena fica mais pesada aos poucos, e `ruido` balança cada bloco.
std::vector<Quadro> alternados(int blocos, float ganho, float ruido) {
    std::vector<Quadro> v;
    for (int b = 0; b < blocos; ++b) {
        for (unsigned i = 0; i < kQuadrosDoBloco; ++i) {
            Quadro q{20 + 0.05f * static_cast<float>(b) + (b % 4 < 2 ? ruido : -ruido), 1};
            q.podia_pular = true;
            q.pulou = b % 2 != 0;
            if (q.pulou) q.total_ms -= ganho;
            if (i < 3) q.total_ms = 90;  // a troca atrapalha o comeco do bloco
            v.push_back(q);
        }
    }
    return v;
}

TESTE("comparar reflexo: acha a diferenca mesmo com a cena ficando mais pesada") {
    const Comparacao c = comparar_blocos(alternados(21, 1.5f, 0));
    EXIGE(c.trocas == 20 && c.pulando_mais_rapido == 20 && c.ajudou() && !c.piorou() && c.ganho_ms > 1.4f && c.ganho_ms < 1.6f);
    EXIGE(comparar_blocos(alternados(21, -1.5f, 0)).piorou());
}

TESTE("comparar reflexo: com o vsync segurando, a diferenca aparece fora da espera") {
    std::vector<Quadro> v = alternados(21, 1.5f, 0);
    for (Quadro& q : v) {
        q.espera_ms = 30 - q.total_ms;  // o monitor completa o quadro
        q.total_ms = 30;
    }
    EXIGE(!comparar_blocos(v).ajudou() && !comparar_blocos(v).piorou());
    const Comparacao c = comparar_blocos(v, true);
    EXIGE(c.ajudou() && c.ganho_ms > 1.4f && c.ganho_ms < 1.6f);
}

TESTE("comparar reflexo: sem diferenca, com ruido ou com poucos quadros, nao inventa") {
    for (const Comparacao& c : {comparar_blocos(alternados(21, 0, 0)), comparar_blocos(alternados(21, 0.1f, 1))}) {
        EXIGE(c.bastante() && !c.ajudou() && !c.piorou());
    }
    EXIGE(!comparar_blocos(alternados(8, 1.5f, 0)).bastante() && comparar_blocos({}).trocas == 0);
    std::vector<Quadro> agua = alternados(21, 1.5f, 0);
    for (Quadro& q : agua) q.podia_pular = q.pulou = false;  // agua na tela o tempo todo
    EXIGE(comparar_blocos(agua).trocas == 0);
}

// ---------------------------------------------------------------- painel e menu

TESTE("painel: cabe na tela de 480p a 4K, com texto no tamanho maximo") {
    Painel p;
    p.resumo.fps = 9999;
    p.resumo.um_porcento = 9999;
    p.resumo.total_ms = p.resumo.espera_ms = 9999;
    p.efeitos_ms = 99;
    p.versao = "0.4.0";
    p.aviso = "SALVO: 999 FPS  1% LOW 999";
    const std::vector<Quadro> q(400, Quadro{500.f, 1.f});
    for (auto [l, a] : {std::pair{640u, 480u}, {1280u, 720u}, {1920u, 1080u}, {3840u, 2160u}}) EXIGE(cabe_na_tela(montar_painel(p, q, a), l, a));
}

TESTE("painel com tudo ligado e o menu juntos cabem em 720p, 768p e 1080p") {
    Painel p;
    p.efeitos_ms = 1;
    p.raio_x = true;
    p.resumo.chamadas = 99999;
    p.resumo.desenhos = 99999;
    p.resumo.dentro_ms = 99.9f;
    p.resumo.total_ms = 999;
    p.versao = "0.5.0";
    p.aviso = "SALVA. LIMITE NO PROCESSADOR";  // o aviso mais comprido
    for (auto [l, a] : {std::pair{1280u, 720u}, {1366u, 768u}, {1920u, 1080u}}) {
        const std::vector<Retangulo> painel = montar_painel(p, {}, a);
        const Imagem img = pintar(painel, l, a);
        EXIGE(cabe_na_tela(painel, l, a));
        const float topo = static_cast<float>(img.y + img.altura) + 16;
        EXIGE(cabe_na_tela(montar_menu(Menu(), Ajustes(), true, "F11 GRAVA", "F11 GRAVA", "DESENHANDO", "PROCURANDO", "F12 DESCE  F10 MENOS  F11 MAIS", topo, a), l, a));
    }
}

TESTE("painel e menu: nenhum texto sai do fundo, nem com os maiores numeros") {
    const auto dentro_do_fundo = [](const std::vector<Retangulo>& r) {
        const Retangulo& f = r[0];
        for (const Retangulo& q : r) {
            if (q.x < f.x || q.y < f.y || q.x + q.l > f.x + f.l + 0.01f || q.y + q.a > f.y + f.a + 0.01f) return false;
        }
        return true;
    };
    Painel p;
    p.resumo.fps = p.fps_agora = 999;
    p.resumo.um_porcento = 999;
    p.resumo.total_ms = p.resumo.espera_ms = 999.9f;
    p.camada_ms = p.efeitos_ms = 99.99f;
    p.raio_x = true;
    p.resumo.chamadas = 999999;
    p.resumo.desenhos = 99999;
    p.resumo.dentro_ms = 999.9f;
    p.versao = "0.5.0";
    p.aviso = "RAIO-X SALVO EM RAIO_X.TXT";
    Ajustes a;
    a.brilho = -100;
    for (unsigned altura : {720u, 1080u, 2160u}) {
        EXIGE(dentro_do_fundo(montar_painel(p, std::vector<Quadro>(200, Quadro{999.f, 1.f}), altura)));
        EXIGE(dentro_do_fundo(montar_menu(Menu(), a, true, "TECLA 223 GRAVA", "TECLA 223 GRAVA", "PULANDO 99999", "PULANDO 99999", "TECLA 222 DESCE  TECLA 223 MENOS  F12 MAIS", 300, altura)));
    }
    p.resumo.dentro_ms = -1;
    EXIGE(dentro_do_fundo(montar_painel(p, {}, 1080)));
    p.escala = "3840x2160 > 7680x4320";  // a escala, com os efeitos e sem
    for (bool efeitos : {true, false}) {
        p.com_efeitos = efeitos;
        for (unsigned altura : {720u, 1080u, 2160u}) EXIGE(dentro_do_fundo(montar_painel(p, {}, altura)));
    }
}

TESTE("painel: o raio-x acrescenta duas linhas, e so quando esta ligado") {
    Painel p;
    const float sem = pintar(montar_painel(p, {}, 1080), 1920, 1080).altura;
    p.raio_x = true;
    EXIGE(pintar(montar_painel(p, {}, 1080), 1920, 1080).altura == sem + 44);
}

TESTE("painel: a escala acrescenta uma linha, e o tempo da placa passa a ser o de ampliar") {
    // Quantos retângulos cinza o painel tem: cada letra vira alguns.
    const auto cinza = [](const Painel& p) {
        size_t n = 0;
        for (const Retangulo& r : montar_painel(p, {}, 1080)) n += r.cor == paleta::kFraco;
        return n;
    };
    const auto letras = [](const char* texto) {
        std::vector<Retangulo> r;
        escrever(r, 0, 0, 2, paleta::kFraco, texto);
        return r.size();
    };
    Painel p;
    const size_t sem = cinza(p);
    const float altura = pintar(montar_painel(p, {}, 1080), 1920, 1080).altura;
    p.escala = "1600x900 > 1920x1080";
    EXIGE(cinza(p) == sem + letras("ESCALA 1600X900 > 1920X1080"));  // o x vira X, que é a letra que a fonte tem
    EXIGE(pintar(montar_painel(p, {}, 1080), 1920, 1080).altura == altura + 22);
    p.efeitos_ms = 0.5f;
    p.com_efeitos = false;
    EXIGE(cinza(p) == sem + letras("ESCALA 1600X900 > 1920X1080") + letras("AMPLIAR NA PLACA 0.50 MS"));
    p.com_efeitos = true;
    EXIGE(cinza(p) == sem + letras("ESCALA 1600X900 > 1920X1080") + letras("AMPLIAR+EFEITOS 0.50 MS"));
    p.escala.clear();
    EXIGE(cinza(p) == sem + letras("EFEITOS NA PLACA 0.50 MS"));
}

TESTE("menu: da a volta nas linhas") {
    Menu m;
    for (int i = 0; i < Menu::kLinhas; ++i) m.proxima();
    EXIGE(m.linha == 0 && Menu::kLinhas == 10 && Menu::kLinhaRaioX == 5 && Menu::kLinhaDoTempo == 6 && Menu::kLinhaQuadro == 7 && Menu::kLinhaReflexo == 8 && Menu::kLinhaSombras == 9);
}

TESTE("menu: cada linha muda so o seu ajuste, para nos limites e liga os efeitos") {
    for (int linha = 1; linha <= static_cast<int>(std::size(kControles)); ++linha) {
        const Controle& c = kControles[linha - 1];
        for (int sentido : {-1, 1}) {
            Menu m;
            m.linha = linha;
            Ajustes a, esperado;
            for (int i = 0; i < 100; ++i) m.mudar(a, sentido);
            esperado.ligado = true;
            esperado.*c.valor = sentido < 0 ? c.minimo : c.maximo;
            EXIGE(a == esperado);
        }
    }
}

TESTE("menu: a primeira linha liga e desliga, sem mexer no resto") {
    Menu m;
    Ajustes a, b;
    EXIGE(!a.ligado);  // de fabrica vem desligado
    m.mudar(a, 1);
    b.ligado = true;
    EXIGE(a == b);
    m.mudar(a, 1);
    EXIGE(a == Ajustes());
}

TESTE("menu: as linhas do raio-x e das gravacoes nao mexem nos efeitos, e nao repetem") {
    Menu m;
    Ajustes a;
    for (int linha : {Menu::kLinhaRaioX, Menu::kLinhaDoTempo, Menu::kLinhaQuadro, Menu::kLinhaReflexo, Menu::kLinhaSombras}) {
        m.linha = linha;
        m.mudar(a, 1);
        EXIGE(a == Ajustes() && m.linha_liga_desliga());
    }
    for (m.linha = 1; m.linha < Menu::kLinhaRaioX; ++m.linha) EXIGE(!m.linha_liga_desliga());
}

TESTE("tecla: o menu mostra o nome da tecla que esta no arcspot.ini") {
    EXIGE(nome_da_tecla(VK_F7) == "F7" && nome_da_tecla(VK_F12) == "F12" && nome_da_tecla(65) == "TECLA 65");
}

TESTE("tecla: um toque conta uma vez; segurar repete so onde foi pedido") {
    Tecla uma(VK_F5), repete(VK_F6);
    int n = 0, r = 0;
    g_falso.teclas[VK_F5] = g_falso.teclas[VK_F6] = true;
    for (int ms = 0; ms <= 1000; ms += 10) {
        n += uma.apertou(true, ms);
        r += repete.apertou(true, ms, true);
    }
    EXIGE(n == 1 && r == 1 + 11);  // em 0, e depois de 400 a 1000 a cada 60
    g_falso.teclas.clear();
    EXIGE(!uma.apertou(true, 1010));
    g_falso.teclas[VK_F5] = true;
    EXIGE(!uma.apertou(false, 1020) && uma.apertou(true, 1030));  // com o jogo atras de outra janela nao vale
    g_falso.teclas.clear();
}

// ---------------------------------------------------------------- a conta dos efeitos (efeitos.hlsl)

TESTE("cor: com tudo em zero, toda cor sai igual") {
    for (int r = 0; r < 256; r += 5)
        for (int g = 0; g < 256; g += 3)
            for (int b = 0; b < 256; ++b) {
                const float3 c = hlsl::colorir({static_cast<float>(r) / 255, static_cast<float>(g) / 255, static_cast<float>(b) / 255}, 0, 0, 0);
                EXIGE(em_byte(c.r) == r && em_byte(c.g) == g && em_byte(c.b) == b);
            }
}

TESTE("cor: preto continua preto e branco continua branco em qualquer ajuste") {
    for (float brilho = -1; brilho <= 1; brilho += 0.25f)
        for (float contraste = -1; contraste <= 1; contraste += 0.25f)
            for (float saturacao = -1; saturacao <= 1; saturacao += 0.25f) {
                EXIGE(em_byte(hlsl::colorir(cinza(1), brilho, contraste, saturacao).g) == 255);
                EXIGE(em_byte(hlsl::colorir(cinza(0), brilho, contraste, saturacao).g) == 0);
            }
}

TESTE("cor: mais claro na entrada nunca sai mais escuro") {
    for (float brilho : {-1.f, -0.5f, 0.f, 0.5f, 1.f})
        for (float contraste : {-1.f, -0.5f, 0.f, 0.5f, 1.f}) {
            float antes = -1;
            for (int i = 0; i < 256; ++i) {
                const float c = hlsl::colorir(cinza(static_cast<float>(i) / 255), brilho, contraste, 0).g;
                EXIGE(c >= antes - 1e-6f && c >= 0 && c <= 1);
                antes = c;
            }
        }
}

TESTE("cor: cada ajuste faz o que o nome diz") {
    const float3 meio = cinza(0.5f), laranja = {0.8f, 0.5f, 0.2f};
    EXIGE(hlsl::colorir(meio, 0.5f, 0, 0).g > 0.55f && hlsl::colorir(meio, -0.5f, 0, 0).g < 0.45f);
    EXIGE(hlsl::colorir(cinza(0.25f), 0, 0.5f, 0).g < 0.25f && hlsl::colorir(cinza(0.75f), 0, 0.5f, 0).g > 0.75f);
    const float3 mais = hlsl::colorir(laranja, 0, 0, 0.5f), nada = hlsl::colorir(laranja, 0, 0, -1);
    EXIGE(mais.r - mais.b > 0.8f && perto(nada.r, nada.g, 1e-5) && perto(nada.g, nada.b, 1e-5));
}

TESTE("nitidez: area lisa nao muda, e forca zero nao muda nada") {
    for (int i = 0; i < 256; ++i) {
        const float3 c = cinza(static_cast<float>(i) / 255);
        EXIGE(em_byte(hlsl::realcar(c, c, c, c, c, 1).g) == i);
        EXIGE(em_byte(hlsl::realcar(c, cinza(0), cinza(1), cinza(0.3f), cinza(0.9f), 0).g) == i);
    }
}

TESTE("nitidez: realca a borda, e mais forca realca mais") {
    const float3 claro = cinza(0.6f), escuro = cinza(0.4f);
    float antes = 0.6f;
    for (float forca : {0.25f, 0.5f, 0.75f, 1.f}) {
        const float c = hlsl::realcar(claro, claro, claro, escuro, claro, forca).g;
        EXIGE(c > antes && c < 0.75f);
        antes = c;
    }
}

TESTE("efeitos: nenhum valor estranho com entradas extremas") {
    for (float a : {0.f, 1.f / 255, 0.5f, 1.f})
        for (float b : {0.f, 1.f / 255, 0.5f, 1.f})
            for (float brilho : {-1.f, 1.f})
                for (float contraste : {-1.f, 1.f})
                    for (float saturacao : {-1.f, 1.f}) {
                        const float3 c = hlsl::colorir(hlsl::realcar(cinza(a), cinza(b), cinza(a), {a, b, a}, {b, a, b}, 1), brilho, contraste, saturacao);
                        for (float x : {c.r, c.g, c.b}) EXIGE(std::isfinite(x) && x >= 0 && x <= 1);
                    }
}

// ---------------------------------------------------------------- diagnóstico

// Lê um arquivo de testes/dados: linhas tiradas de uma linha do tempo gravada no jogo de verdade.
std::vector<QuadroMedido> ler_quadros(const char* nome) {
    std::ifstream f(std::string("dados/") + nome);
    EXIGE(f.good());
    std::vector<QuadroMedido> v;
    std::string linha;
    while (std::getline(f, linha)) {
        if (linha.rfind("q ", 0) == 0) {
            QuadroMedido q;
            EXIGE(std::sscanf(linha.c_str(), "q %lf %lf %lf %lf %lf", &q.total_ms, &q.espera_ms, &q.logica_ms, &q.camada_ms,
                              &q.placa_ms) == 5);
            v.push_back(q);
        } else if (linha.rfind("e ", 0) == 0) {
            // Uma etapa, ou a soma das etapas de um alvo no quadro, que volta a ser N etapas iguais.
            std::istringstream campos(linha.substr(2));
            std::string alvo, etapas, cpu, placa, desenhos;
            std::getline(campos, alvo, '|');
            std::getline(campos, etapas, '|');
            std::getline(campos, cpu, '|');
            std::getline(campos, placa, '|');
            std::getline(campos, desenhos, '|');
            const int n = std::stoi(etapas);
            for (int i = 0; i < n; ++i) {
                EtapaMedida e;
                e.alvo = alvo;
                e.cpu_ms = std::stod(cpu) / n;
                e.placa_ms = std::stod(placa) < 0 ? -1 : std::stod(placa) / n;
                e.desenhos = std::stoull(desenhos) / static_cast<unsigned>(n);
                v.back().etapas.push_back(e);
            }
        }
    }
    return v;
}

TESTE("diagnostico: o GTA IV em 1940x1080 no Vulkan, numa GTX 1050, e segurado pela placa") {
    const Diagnostico d = diagnosticar(ler_quadros("linha_1940x1080_vulkan.txt"));
    EXIGE(d.quadros == 120 && d.com_placa == 120 && d.limite == Limite::placa);
    EXIGE(d.por_limite[static_cast<int>(Limite::placa)] > 90 && d.placa_ms > 17 && d.placa_ms < 19);
    EXIGE(d.trabalho_ms < d.placa_ms && d.fps > 45 && d.fps < 60);
    // Na placa, pesa mais a cena em tela cheia; as sombras pesam no processador, não na placa.
    EXIGE(d.alvos[0].alvo == "1940x1080 A8R8G8B8");
    const auto sombra = std::find_if(d.alvos.begin(), d.alvos.end(), [](const PesoDoAlvo& p) { return p.alvo == "512x512 R32F"; });
    EXIGE(sombra != d.alvos.end() && sombra->etapas == 4 && sombra->desenhos > 5000 && sombra->cpu_ms > 2 * sombra->placa_ms);
    EXIGE(veredito(d) == "SALVA. LIMITE NA PLACA");
    const std::string r = relatorio(d, "teste");
    EXIGE(r.find("A placa de video. Ela leva 1") != std::string::npos && r.find("512x512 R32F") != std::string::npos);
}

TESTE("diagnostico: em 1600x900 ninguem fica cheio, e o quadro espera a tela") {
    const Diagnostico d = diagnosticar(ler_quadros("linha_1600x900_vulkan.txt"));
    EXIGE(d.limite == Limite::tela && d.fps > 59 && d.fps < 61 && d.placa_ms < 13 && d.espera_ms > 4);
    EXIGE(veredito(d) == "SALVA. LIMITE NA TELA");
    EXIGE(relatorio(d, "teste").find("o quadro espera a tela") != std::string::npos);
}

TESTE("diagnostico: em 1920x1080 os dois parecem cheios, mas quem segura e o processador") {
    // A gravação em que a 0.8.0 disse "limite na placa" e "o processador tem folga" no mesmo arquivo.
    const Diagnostico d = diagnosticar(ler_quadros("linha_1920x1080_vulkan.txt"));
    EXIGE(d.quadros == 120 && d.placa_ms >= 0.9 * d.quadro_ms && d.trabalho_ms >= 0.9 * d.quadro_ms);
    EXIGE(d.limite == Limite::processador && d.ritmo_dos_pedidos > 0.9 && veredito(d) == "SALVA. LIMITE NO PROCESSADOR");
    EXIGE(d.placa_sem_espera_ms > 16 && d.placa_sem_espera_ms < d.placa_ms - 2);
    const std::string r = relatorio(d, "teste");
    EXIGE(r.find("tem folga") == std::string::npos && r.find("espera por pedidos do processador") != std::string::npos);
    // A gravação com a placa segurando não segue os pedidos.
    EXIGE(diagnosticar(ler_quadros("linha_1940x1080_vulkan.txt")).ritmo_dos_pedidos < 0.5);
}

QuadroMedido quadro(double total, double espera, double placa, double logica = 1) {
    QuadroMedido q;
    q.total_ms = total;
    q.espera_ms = espera;
    q.placa_ms = placa;
    q.logica_ms = logica;
    q.etapas = {{"1920x1080 A8R8G8B8", total - espera - logica, placa < 0 ? -1 : placa * 0.75, 1000},
                {"1024x1024 R32F", 0, placa < 0 ? -1 : placa * 0.25, 4000}};
    return q;
}

TESTE("diagnostico: processador cheio, e espera sem o tempo da placa") {
    std::vector<QuadroMedido> v(50, quadro(25, 0.5, 10));
    Diagnostico d = diagnosticar(v);
    EXIGE(d.limite == Limite::processador && d.trabalho_ms == 24.5 && veredito(d) == "SALVA. LIMITE NO PROCESSADOR");
    EXIGE(d.alvos[0].alvo == "1920x1080 A8R8G8B8");  // processador cheio: ordena pelo processador
    // Sem a placa, uma espera grande no Present não vira nem placa nem tela.
    d = diagnosticar(std::vector<QuadroMedido>(50, quadro(20, 8, -1)));
    EXIGE(d.limite == Limite::espera && d.placa_ms < 0 && veredito(d) == "SALVA. ESPERA NO PRESENT");
    EXIGE(relatorio(d, "t").find("nao da para dizer se e a placa ou a tela") != std::string::npos);
    EXIGE(diagnosticar({}).quadros == 0 && veredito(diagnosticar({})) == "SALVA. SEM QUADROS" &&
          relatorio(diagnosticar({}), "t").find("Nenhum quadro") != std::string::npos);
}

TESTE("diagnostico: os dois cheios, sem como separar, nao vira culpa de um so") {
    // Quadros iguais, sem espera: não há variação para comparar com o ritmo dos pedidos.
    Diagnostico d = diagnosticar(std::vector<QuadroMedido>(50, quadro(20, 0, 19.5)));
    EXIGE(d.limite == Limite::os_dois && veredito(d) == "SALVA. LIMITE NOS DOIS");
    std::string r = relatorio(d, "t");
    EXIGE(r.find("tem folga") == std::string::npos && r.find("os dois 100%") != std::string::npos);
    // Se parte dos quadros espera no Present, a placa está atrasada: é ela.
    std::vector<QuadroMedido> v(50, quadro(20, 0, 19.5));
    for (size_t i = 0; i < v.size(); i += 4) v[i] = quadro(20, 5, 19.5);
    d = diagnosticar(v);
    r = relatorio(d, "t");
    EXIGE(d.limite == Limite::placa && d.por_limite[static_cast<int>(Limite::os_dois)] == 0);
    EXIGE(r.find("tem folga") == std::string::npos && r.find("os dois") == std::string::npos);
}

TESTE("diagnostico: cada engasgo vai para a parte que mais cresceu") {
    std::vector<QuadroMedido> v(40, quadro(16, 4, 10));
    v[3] = quadro(40, 4, 10, 25);  // o jogo demorou antes de desenhar
    v[7] = quadro(40, 28, 10);     // esperou no Present
    QuadroMedido etapa = quadro(16, 4, 10);
    etapa.total_ms = 40;
    etapa.etapas[0].cpu_ms += 24;  // uma etapa demorou
    v[9] = etapa;
    QuadroMedido camada = quadro(16, 4, 10);
    camada.total_ms = 40;
    camada.camada_ms = 24;
    v[11] = camada;
    const Diagnostico d = diagnosticar(v);
    EXIGE(d.engasgos == 4 && d.engasgos_logica == 1 && d.engasgos_espera == 1 && d.engasgos_etapas == 1 && d.engasgos_camada == 1);
}

int main() { return rodar_testes(); }
