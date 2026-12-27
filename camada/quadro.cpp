#include "quadro.h"

#include <algorithm>
#include <cctype>
#include <vector>

#include "ajustes.h"
#include "arquivos.h"
#include "captura.h"
#include "comparacao.h"
#include "direct3d.h"
#include "efeitos.h"
#include "escala.h"
#include "linha_do_tempo.h"
#include "menu.h"
#include "painel.h"
#include "placa.h"
#include "processador.h"
#include "quadros.h"
#include "raio_x.h"
#include "reflexo.h"
#include "sombras.h"
#include "teclas.h"
#include "versao.h"

namespace arc {
namespace {

constexpr double kRepintarMs = 66;  // painel e menu são repintados umas 15 vezes por segundo
constexpr double kAvisoMs = 5000;
constexpr double kGravarDepoisMs = 1000;  // espera o usuário parar de mexer antes de gravar
constexpr const char* kCabecalhoDasMedicoes =
    "data;mods;api;resolucao;duracao_s;quadros;fps;um_porcento_low;quadro_ms;espera_ms;camada_ms;efeitos_ms;"
    "chamadas;desenhos;dentro_dx_ms";

Ajustes ler_ajustes() {
    Ajustes a;
    a.ligado = ler_opcao(L"efeitos", L"ligado", 0) != 0;
    for (const Controle& c : kControles) {
        a.*c.valor = std::min(std::max(ler_opcao(L"efeitos", c.chave, a.*c.valor), c.minimo), c.maximo);
    }
    return a;
}

bool gravar_ajustes(const Ajustes& a) {
    bool ok = gravar_opcao(L"efeitos", L"ligado", a.ligado ? 1 : 0);
    for (const Controle& c : kControles) ok = gravar_opcao(L"efeitos", c.chave, a.*c.valor) && ok;
    return ok;
}

// O que o menu mostra na linha de pular o reflexo.
std::string estado_do_reflexo() {
    switch (reflexo().estado()) {
        case Reflexo::Estado::procurando: return "PROCURANDO";
        case Reflexo::Estado::desenhando: return "DESENHANDO";
        case Reflexo::Estado::pulando: return formatar("PULANDO %u", reflexo().pulados());
        default: return "DESLIGADO";
    }
}

std::string estado_das_sombras() {
    switch (sombras().estado()) {
        case Sombras::Estado::procurando: return "PROCURANDO";
        case Sombras::Estado::ligado: return formatar("PULANDO %u", sombras().pulados());
        default: return "DESLIGADO";
    }
}

bool jogo_na_frente() {
    DWORD dono = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &dono);
    return dono == GetCurrentProcessId();
}

class Sessao {
public:
    void antes_de_apresentar(IDirect3DDevice9* d, IDirect3DSurface9* tela);
    void depois_de_apresentar(HRESULT hr, double entrou, double saiu);
    void antes_do_reset();
    void anotar_api(const std::string& api, const std::string& dll) {
        api_ = api;
        dll_ = dll;
    }

private:
    void ler_teclas(double agora);
    void alternar_raio_x(double agora);
    void alternar_reflexo(double agora);
    void alternar_sombras(double agora);
    void comecar_linha(IDirect3DDevice9* d, double agora);
    void terminar_linha(double agora);
    std::string estado_da_linha() const;
    void comecar_quadro(IDirect3DDevice9* d, IDirect3DSurface9* tela, double agora);
    void terminar_quadro(double agora);
    bool salvar_raio_x();
    std::string rotulo(const std::vector<Quadro>& q) const;
    void terminar_medicao(double agora);
    void avisar(const std::string& texto, double agora);
    void guardar_ajustes(double agora);
    void mostrar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, double agora);
    void repintar(bool com_painel, double agora);

    Tecla tecla_menu_{ler_opcao(L"menu", L"abrir", VK_F7)};
    Tecla tecla_desce_{ler_opcao(L"menu", L"desce", VK_F6)};
    Tecla tecla_mais_{ler_opcao(L"menu", L"mais", VK_F5)};
    Tecla tecla_menos_{ler_opcao(L"menu", L"menos", VK_F4)};
    Tecla tecla_painel_{ler_opcao(L"painel", L"tecla", VK_F8)};
    Tecla tecla_medir_{ler_opcao(L"medicao", L"tecla", VK_F9)};

    bool mostrar_painel_ = ler_opcao(L"painel", L"mostrar", 1) != 0;
    Menu menu_;
    Ajustes ajustes_ = ler_ajustes(), gravados_ = ajustes_;
    double mexeu_em_ = 0;
    Efeitos efeitos_;
    bool efeitos_aplicados_ = false;
    bool escala_ativa_ = false;     // o jogo está desenhando menor que a tela
    bool escala_aplicada_ = false;  // e a nossa passada ampliou este quadro
    std::string resolucao_ = "?";   // onde o jogo desenha
    bool raio_x_ = false;
    RaioX raio_;
    bool reflexo_ = false;           // pular o reflexo da água quando ela não aparece
    bool reflexo_no_ini_ = ler_opcao(L"reflexo", L"pular", 0) != 0;  // até o primeiro quadro
    bool sombras_ = false;           // pular os desenhos de sombra fora do mapa
    bool sombras_no_ini_ = ler_opcao(L"sombras", L"pular", 0) != 0;
    enum class Comparando { nada, reflexo, sombras } comparando_ = Comparando::nada;  // na medição de agora
    bool pediu_linha_ = false;       // F5 na linha do tempo; ela começa quando houver um device à mão
    bool linha_ligou_raio_ = false;  // a linha precisa do raio-x e o liga sozinha, se estava desligado

    bool pediu_quadro_ = false;      // F5 em gravar quadro; o próximo quadro inteiro vai para o arquivo
    bool gravando_quadro_ = false;
    bool pular_quadro_ = false;      // o quadro gravado levou segundos: não entra nas contas do painel

    Medidor medidor_;
    FotoDoProcessador processador_;  // de quando a medição começou
    double ultimo_ = 0;    // quando o quadro anterior foi entregue
    double custo_ms_ = 0;  // quanto a camada gasta por quadro no processador, suavizado para o painel
    double gasto_ms_ = 0;  // o mesmo, só do último quadro
    std::string api_ = "?", dll_;
    unsigned largura_ = 0, altura_ = 0;

    std::string aviso_;
    double aviso_ate_ = 0;

    Imagem imagem_painel_, imagem_menu_;
    CopiaParaTela copia_painel_, copia_menu_, copia_sinal_;
    double pintada_em_ = -kRepintarMs;
};

void Sessao::avisar(const std::string& texto, double agora) {
    registrar("aviso: " + texto);  // o que apareceu na tela fica no registro também
    aviso_ = texto;
    aviso_ate_ = agora + kAvisoMs;
    pintada_em_ = -kRepintarMs;
}

void Sessao::ler_teclas(double agora) {
    const bool frente = jogo_na_frente();
    if (tecla_painel_.apertou(frente, agora)) mostrar_painel_ = !mostrar_painel_;
    if (tecla_medir_.apertou(frente, agora)) {
        if (medidor_.gravando()) {
            terminar_medicao(agora);
        } else {
            processador_ = fotografar_processador();
            pular_quadro_ = true;  // a foto leva alguns milésimos, que não são do jogo
            medidor_.comecar();
            // Uma coisa por vez, para saber de quem é a diferença. O reflexo continua pulado, se estiver ligado.
            comparando_ = sombras_ ? Comparando::sombras : reflexo_ ? Comparando::reflexo : Comparando::nada;
            reflexo().alternar(comparando_ == Comparando::reflexo);
            sombras().alternar(comparando_ == Comparando::sombras);
            if (raio_x_) raio_.zerar();  // o raio_x.txt fica sendo o desta medição
        }
    }
    if (tecla_menu_.apertou(frente, agora)) menu_.aberto = !menu_.aberto;
    // Lidas sempre, para uma tecla já apertada quando o menu abre não contar.
    const bool desce = tecla_desce_.apertou(frente, agora);
    const bool repete = !menu_.linha_liga_desliga();  // segurar a tecla não deve ficar ligando e desligando
    const bool mais = tecla_mais_.apertou(frente, agora, repete);
    const bool menos = tecla_menos_.apertou(frente, agora, repete);
    if (!menu_.aberto) return;
    if (desce) menu_.proxima();
    if (mais != menos && menu_.linha == Menu::kLinhaRaioX) {
        alternar_raio_x(agora);
    } else if (mais != menos && menu_.linha == Menu::kLinhaReflexo) {
        alternar_reflexo(agora);
    } else if (mais != menos && menu_.linha == Menu::kLinhaSombras) {
        alternar_sombras(agora);
    } else if (mais != menos && menu_.linha == Menu::kLinhaDoTempo) {
        pediu_linha_ = linha_do_tempo().estado() == LinhaDoTempo::Estado::parada;
    } else if (mais != menos && menu_.linha == Menu::kLinhaQuadro) {
        // O quadro gravado leva segundos, e estragaria a medição ou a linha do tempo.
        const bool livre = linha_do_tempo().estado() == LinhaDoTempo::Estado::parada && !medidor_.gravando() && !pediu_linha_;
        pediu_quadro_ = livre;
        if (!livre) avisar("ESPERE A OUTRA GRAVACAO ACABAR", agora);
    } else if (mais != menos) {
        menu_.mudar(ajustes_, mais ? 1 : -1);
        mexeu_em_ = agora;
    }
    if (desce || mais || menos) pintada_em_ = -kRepintarMs;
}

void Sessao::comecar_linha(IDirect3DDevice9* d, double agora) {
    pediu_linha_ = false;
    if (!raio_x_) {
        if (!ligar_raio_x(true)) return avisar("ERRO NA LINHA DO TEMPO: VEJA O CAMADA.LOG", agora);
        linha_ligou_raio_ = true;
    }
    linha_do_tempo().comecar(d, agora);
    registrar("linha do tempo: gravando");
    avisar("GRAVANDO A LINHA DO TEMPO", agora);
}

void Sessao::terminar_linha(double agora) {
    LinhaDoTempo& l = linha_do_tempo();
    const std::string titulo = formatar("ARCSPOT %s, %s, %s, %s", ARCSPOT_VERSAO, api_.c_str(), resolucao_.c_str(),
                                        ler_rotulo().c_str());
    const bool ok = gravar(pasta_arcspot() + L"linha_do_tempo.json", l.json(titulo), false);
    // O diagnóstico vai num texto ao lado, e o veredito no aviso.
    const Diagnostico d = diagnosticar(l.medir());
    const bool ok_texto = gravar(pasta_arcspot() + L"linha_do_tempo.txt", relatorio(d, titulo), false);
    std::string v = veredito(d);
    for (char& c : v) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    registrar(ok ? formatar("linha do tempo salva: %u quadros; ", static_cast<unsigned>(l.quadros())) + v.substr(7)
                 : "ERRO ao gravar a linha_do_tempo.json");
    if (!ok_texto) registrar("ERRO ao gravar a linha_do_tempo.txt");
    avisar(ok ? veredito(d) : "ERRO AO SALVAR A LINHA DO TEMPO", agora);
    l.soltar();
}

std::string Sessao::estado_da_linha() const {
    if (pediu_linha_) return "GRAVANDO";
    switch (linha_do_tempo().estado()) {
        case LinhaDoTempo::Estado::gravando: return "GRAVANDO";
        case LinhaDoTempo::Estado::colhendo: return "SALVANDO";
        default: return tecla_mais_.nome() + " GRAVA";
    }
}

void Sessao::comecar_quadro(IDirect3DDevice9* d, IDirect3DSurface9* tela, double agora) {
    pediu_quadro_ = false;
    const std::string textos = "versao=" ARCSPOT_VERSAO "\napi=" + api_ + "\ndll=" + dll_ + "\nresolucao=" + resolucao_ +
                               "\nmods=" + ler_rotulo() + "\n";
    if (!captura().comecar(d, tela, textos) || !ligar_captura(true)) {
        captura().cancelar("nao deu para comecar");
        return avisar("ERRO AO GRAVAR O QUADRO: VEJA O CAMADA.LOG", agora);
    }
    registrar("quadro: gravando");
    gravando_quadro_ = true;
}

void Sessao::terminar_quadro(double agora) {
    gravando_quadro_ = false;
    pular_quadro_ = true;
    ligar_captura(false);
    const bool ok = captura().terminar();
    const double mb = static_cast<double>(captura().bytes()) / 1048576;
    if (ok) registrar(formatar("quadro salvo: %u desenhos, %.1f MB, %u avisos", captura().desenhos(), mb, static_cast<unsigned>(captura().avisos())));
    avisar(ok ? formatar("QUADRO SALVO: %u DESENHOS, %.0f MB", captura().desenhos(), mb) : "ERRO AO GRAVAR O QUADRO: VEJA O CAMADA.LOG", agora);
}

void Sessao::antes_do_reset() {
    if (gravando_quadro_) {
        gravando_quadro_ = false;
        ligar_captura(false);
        captura().cancelar("a tela mudou no meio");  // soltaria tarde demais: o Reset exige tudo solto
        avisar("GRAVACAO DO QUADRO CANCELADA", agora_ms());
    }
    pediu_quadro_ = false;
    efeitos_.soltar();
    reflexo().soltar();
    sombras().soltar();
    // As consultas à placa também prenderiam o Reset. O que já foi gravado se perde.
    if (linha_do_tempo().estado() != LinhaDoTempo::Estado::parada) {
        linha_do_tempo().soltar();
        if (linha_ligou_raio_ && !raio_x_) ligar_raio_x(false);
        linha_ligou_raio_ = false;
        registrar("linha do tempo cancelada: a tela mudou no meio");
        avisar("LINHA DO TEMPO CANCELADA", agora_ms());
    }
}

void Sessao::alternar_raio_x(double agora) {
    if (linha_do_tempo().estado() == LinhaDoTempo::Estado::gravando) return;  // a linha do tempo precisa dele agora
    if (raio_x_) {
        ligar_raio_x(false);
        raio_x_ = false;
        if (raio_.quadros() > 0) avisar(salvar_raio_x() ? "RAIO-X SALVO EM RAIO_X.TXT" : "ERRO AO SALVAR O RAIO-X", agora);
        return;
    }
    if (!ligar_raio_x(true)) return avisar("ERRO NO RAIO-X: VEJA O CAMADA.LOG", agora);
    raio_.comecar(agora);
    raio_x_ = true;
}

void Sessao::alternar_reflexo(double agora) {
    if (!ligar_reflexo(!reflexo_)) return avisar("ERRO AO PULAR O REFLEXO: VEJA O CAMADA.LOG", agora);
    reflexo_ = !reflexo_;
    if (!gravar_opcao(L"reflexo", L"pular", reflexo_ ? 1 : 0)) avisar("ERRO AO SALVAR A ESCOLHA", agora);
}

void Sessao::alternar_sombras(double agora) {
    if (!ligar_sombras(!sombras_)) return avisar("ERRO AO PULAR AS SOMBRAS: VEJA O CAMADA.LOG", agora);
    sombras_ = !sombras_;
    if (!gravar_opcao(L"sombras", L"pular", sombras_ ? 1 : 0)) avisar("ERRO AO SALVAR A ESCOLHA", agora);
}

bool Sessao::salvar_raio_x() {
    const std::string titulo = formatar("ARCSPOT %s, raio-x do device, %s, %s, %s", ARCSPOT_VERSAO, api_.c_str(),
                                        resolucao_.c_str(), ler_rotulo().c_str());
    const bool ok = gravar(pasta_arcspot() + L"raio_x.txt", raio_.relatorio(titulo), false);
    registrar(ok ? formatar("raio-x salvo: %llu quadros", static_cast<unsigned long long>(raio_.quadros()))
                 : "ERRO ao gravar o raio_x.txt");
    return ok;
}

std::string Sessao::rotulo(const std::vector<Quadro>& q) const {
    // " em parte" quando foi ligado ou desligado no meio da medição.
    const auto marca = [&](const char* nome, size_t quantos) {
        return quantos == q.size() ? formatar(" + %s", nome) : quantos ? formatar(" + %s em parte", nome) : std::string();
    };
    const auto contar = [&](auto teve) { return static_cast<size_t>(std::count_if(q.begin(), q.end(), teve)); };
    return ler_rotulo() + marca("Efeitos", contar([](const Quadro& x) { return x.com_efeitos; })) +
           marca("Escala", contar([](const Quadro& x) { return x.com_escala; })) +
           marca(comparando_ == Comparando::sombras ? "Sombras alternadas" : "Reflexo alternado", contar([](const Quadro& x) { return x.podia_pular; })) +
           marca("Raio-X", contar([](const Quadro& x) { return x.chamadas >= 0; }));
}

void Sessao::guardar_ajustes(double agora) {
    if (ajustes_ == gravados_ || agora - mexeu_em_ < kGravarDepoisMs) return;
    if (!gravar_ajustes(ajustes_)) avisar("ERRO AO SALVAR OS EFEITOS", agora);
    gravados_ = ajustes_;
}

void Sessao::terminar_medicao(double agora) {
    const std::vector<Quadro> q = medidor_.parar();
    reflexo().alternar(false);
    sombras().alternar(false);
    if (q.size() < 2) return avisar("MEDICAO CURTA DEMAIS", agora);
    const UsoDoProcessador uso = comparar(processador_, fotografar_processador());
    pular_quadro_ = true;  // gravar os arquivos também leva tempo
    const Resumo r = resumir(q);
    SYSTEMTIME s;
    GetLocalTime(&s);

    // Coluna vazia quando não há o número (efeitos ou raio-x desligados), para não virar zero nas contas.
    const auto talvez = [](float valor, const char* molde) { return valor < 0 ? std::string() : formatar(molde, valor); };
    const auto opcionais = [&](float efeitos, float chamadas, float desenhos, float dentro, const char* ms) {
        return talvez(efeitos, ms) + ";" + talvez(chamadas, "%.0f") + ";" + talvez(desenhos, "%.0f") + ";" + talvez(dentro, ms);
    };
    std::string todos = "quadro;total_ms;espera_ms;camada_ms;efeitos_ms;chamadas;desenhos;dentro_dx_ms\r\n";
    todos.reserve(q.size() * 56);
    for (size_t i = 0; i < q.size(); ++i) {
        todos += formatar("%u;%.3f;%.3f;%.3f;", static_cast<unsigned>(i + 1), q[i].total_ms, q[i].espera_ms, q[i].camada_ms) +
                 opcionais(q[i].efeitos_ms, q[i].chamadas, q[i].desenhos, q[i].dentro_ms, "%.3f") + "\r\n";
    }
    const std::string quando = formatar("%04d%02d%02d_%02d%02d%02d", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
    const bool ok1 = gravar(pasta_arcspot() + L"quadros_" + std::wstring(quando.begin(), quando.end()) + L".csv", todos, false);

    const std::string mods = rotulo(q);
    const std::string linha =
        formatar("%04d-%02d-%02d %02d:%02d;%s;%s;%s;%.1f;%u;%.1f;%.1f;%.2f;%.2f;%.2f;", s.wYear, s.wMonth, s.wDay, s.wHour,
                 s.wMinute, mods.c_str(), api_.c_str(), resolucao_.c_str(), r.duracao_s, static_cast<unsigned>(r.quadros), r.fps,
                 r.um_porcento, r.total_ms, r.espera_ms, r.camada_ms) +
        opcionais(r.efeitos_ms, r.chamadas, r.desenhos, r.dentro_ms, "%.2f") + "\r\n";
    const bool ok2 = acrescentar_na_tabela(pasta_arcspot() + L"medicoes.csv", kCabecalhoDasMedicoes, linha);
    const bool ok3 = !raio_x_ || salvar_raio_x();  // com o raio-x ligado, o relatório é desta medição
    const bool ok4 = uso.relatorio.empty() || gravar(pasta_arcspot() + L"processador.txt", uso.relatorio, false);
    const bool gravou = ok1 && ok2 && ok3 && ok4;
    registrar(formatar("medicao: %.1f s, %.1f FPS, 1%% low %.1f%s", r.duracao_s, r.fps, r.um_porcento, gravou ? "" : " (ERRO ao gravar)"));
    if (!uso.resumo.empty()) registrar(uso.resumo);
    if (!gravou) return avisar("ERRO AO SALVAR A MEDICAO", agora);
    if (comparando_ == Comparando::nada) return avisar(formatar("SALVO: %.0f FPS  1%% LOW %.0f", r.fps, r.um_porcento), agora);
    const Comparacao c = comparar_blocos(q), fora = comparar_blocos(q, true);
    const bool das_sombras = comparando_ == Comparando::sombras;
    const char* const alternou = das_sombras ? "sombras alternadas" : "reflexo alternado";
    const auto anotar = [&](const char* o_que, const Comparacao& x) {
        registrar(formatar("%s, %s: com %.2f ms, sem %.2f ms; diferenca de %.2f ms, e pulando foi mais rapido em %u de %u trocas",
                           alternou, o_que, x.com_ms, x.sem_ms, x.ganho_ms, static_cast<unsigned>(x.pulando_mais_rapido), static_cast<unsigned>(x.trocas)));
    };
    anotar("quadro inteiro", c);
    anotar("fora do Present", fora);
    avisar(!c.bastante()              ? (das_sombras ? "MECA UNS 30 S COM SOMBRAS NA TELA" : "MECA UNS 30 S SEM AGUA NA TELA")
           : c.ajudou() || c.piorou() ? formatar(das_sombras ? "PULANDO %.1f MS, SEM PULAR %.1f" : "SEM REFLEXO %.1f MS, COM %.1f", c.sem_ms, c.com_ms)
           : fora.ajudou()            ? formatar("MESMO FPS, MAS %.1f MS DE FOLGA", fora.ganho_ms)
           : das_sombras              ? "SOMBRAS: SEM DIFERENCA CLARA"
                                      : "REFLEXO: SEM DIFERENCA CLARA", agora);
}

void Sessao::repintar(bool com_painel, double agora) {
    if (agora - pintada_em_ < kRepintarMs) return;
    pintada_em_ = agora;
    imagem_painel_ = imagem_menu_ = Imagem();
    const float z = escala(altura_);
    float topo_do_menu = 30 * z;
    if (com_painel) {
        Painel p;
        p.resumo = medidor_.resumo();
        p.fps_agora = medidor_.fps_agora();
        p.raio_x = raio_x_;
        p.camada_ms = static_cast<float>(custo_ms_);
        p.efeitos_ms = efeitos_aplicados_ || escala_aplicada_ ? std::max(0.f, efeitos_.ms_na_placa()) : -1;
        p.com_efeitos = efeitos_aplicados_;
        if (escala_ativa_) p.escala = escala().descricao();
        p.versao = ARCSPOT_VERSAO;
        if (agora < aviso_ate_) p.aviso = aviso_;
        imagem_painel_ = pintar(montar_painel(p, medidor_.janela(), altura_), largura_, altura_);
        topo_do_menu = static_cast<float>(imagem_painel_.y + imagem_painel_.altura) + 8 * z;
    }
    if (menu_.aberto) {
        const std::string teclas = tecla_desce_.nome() + " DESCE  " + tecla_menos_.nome() + " MENOS  " + tecla_mais_.nome() + " MAIS";
        const std::string rodape = efeitos_.falhou() ? "ERRO: VEJA O CAMADA.LOG" : teclas;
        const std::string quadro = pediu_quadro_ ? "GRAVANDO" : tecla_mais_.nome() + " GRAVA";
        imagem_menu_ = pintar(montar_menu(menu_, ajustes_, raio_x_, estado_da_linha(), quadro, estado_do_reflexo(),
                                         estado_das_sombras(), rodape, topo_do_menu, altura_),
                              largura_, altura_);
    }
}

void Sessao::mostrar(IDirect3DDevice9* d, IDirect3DSurface9* tela, const D3DSURFACE_DESC& desc, double agora) {
    HRESULT hr = D3D_OK;
    // O que não está na tela não guarda folha.
    if (medidor_.gravando()) {
        copia_painel_.soltar();
        copia_menu_.soltar();
        hr = copia_sinal_.copiar(d, tela, desc, pintar(montar_sinal_de_medicao(altura_), largura_, altura_));
    } else {
        copia_sinal_.soltar();
        // O aviso aparece mesmo com o painel desligado, senão não dá para saber se a medição salvou.
        const bool com_painel = mostrar_painel_ || agora < aviso_ate_;
        if (!com_painel) copia_painel_.soltar();
        if (!menu_.aberto) copia_menu_.soltar();
        if (!com_painel && !menu_.aberto) return;
        repintar(com_painel, agora);
        if (com_painel) hr = copia_painel_.copiar(d, tela, desc, imagem_painel_);
        if (menu_.aberto && SUCCEEDED(hr)) hr = copia_menu_.copiar(d, tela, desc, imagem_menu_);
    }
    static bool avisou = false;
    if (FAILED(hr) && !avisou) {
        registrar(formatar("ERRO: a copia para a tela falhou: %#lx, formato %d, amostras %d", static_cast<unsigned long>(hr),
                           static_cast<int>(desc.Format), static_cast<int>(desc.MultiSampleType)));
        avisou = true;
    }
}

// Se a nossa passada falhar, a placa amplia sozinha, sem a curva: a tela não pode ficar sem a imagem.
void ampliar_simples(IDirect3DDevice9* d, IDirect3DSurface9* tela, IDirect3DSurface9* quadro_do_jogo) {
    const HRESULT hr = d->StretchRect(quadro_do_jogo, nullptr, tela, nullptr, D3DTEXF_LINEAR);
    static bool avisou = false;
    if (avisou) return;
    registrar(formatar("escala: a ampliacao com a curva falhou; usando a da placa: %#lx", static_cast<unsigned long>(hr)));
    avisou = true;
}

void Sessao::antes_de_apresentar(IDirect3DDevice9* d, IDirect3DSurface9* tela) {
    const double inicio = agora_ms();
    g_thread_do_quadro.store(GetCurrentThreadId(), std::memory_order_relaxed);
    reflexo().fim_do_quadro();
    sombras().fim_do_quadro();
    if (gravando_quadro_) terminar_quadro(inicio);  // antes de tudo: a imagem ainda é só do jogo
    if (reflexo_no_ini_) {
        reflexo_no_ini_ = false;
        reflexo_ = ligar_reflexo(true);
    }
    if (sombras_no_ini_) {
        sombras_no_ini_ = false;
        sombras_ = ligar_sombras(true);
    }
    LinhaDoTempo& linha = linha_do_tempo();
    linha.fim_do_jogo(inicio);
    // Os horários das partes da camada só são tomados enquanto a linha do tempo grava.
    const auto marca = [&] { return linha.estado() == LinhaDoTempo::Estado::gravando ? agora_ms() : 0.0; };
    ler_teclas(inicio);
    guardar_ajustes(inicio);
    double t = marca();
    linha.trecho("teclas e ajustes", inicio, t);
    D3DSURFACE_DESC desc = {};
    efeitos_aplicados_ = escala_aplicada_ = false;
    if (tela && SUCCEEDED(tela->GetDesc(&desc)) && d->TestCooperativeLevel() == D3D_OK) {
        if (altura_ != desc.Height) pintada_em_ = -kRepintarMs;
        largura_ = desc.Width;
        altura_ = desc.Height;
        Escala& e = escala();
        if (escala_ativa_ != e.ativa_em(d)) pintada_em_ = -kRepintarMs;
        escala_ativa_ = e.ativa_em(d);
        resolucao_ = escala_ativa_ ? formatar("%ux%u", e.largura(), e.altura()) : formatar("%ux%u", desc.Width, desc.Height);
        if (pediu_linha_) comecar_linha(d, inicio);
        // Os efeitos primeiro, para não mexerem no painel. Com a escala, a mesma passada amplia o
        // quadro do jogo para a tela; com os efeitos desligados, só amplia.
        if (escala_ativa_) {
            Ajustes a = ajustes_;
            if (!a.ligado) a.nitidez = a.brilho = a.contraste = a.saturacao = 0;
            escala_aplicada_ = efeitos_.aplicar(d, tela, desc, a, e.textura(), e.largura(), e.altura());
            efeitos_aplicados_ = escala_aplicada_ && ajustes_.ligado;
            if (!escala_aplicada_) ampliar_simples(d, tela, e.superficie());
        } else if (ajustes_.ligado) {
            efeitos_aplicados_ = efeitos_.aplicar(d, tela, desc, ajustes_);
        } else {
            efeitos_.soltar();  // desligado é desligado: não fica nada na placa
        }
        const double t2 = marca();
        if (escala_aplicada_) {
            linha.trecho(efeitos_aplicados_ ? "ampliar e efeitos" : "ampliar", t, t2);
        } else if (efeitos_aplicados_) {
            linha.trecho("efeitos", t, t2);
        }
        mostrar(d, tela, desc, inicio);
        t = marca();
        linha.trecho("painel e menu", t2, t);
        reflexo().comeco_do_quadro(d, desc.Width, desc.Height);
        sombras().comeco_do_quadro(desc.Width, desc.Height);
        // O último: daqui até o próximo Present, tudo é pedido do jogo.
        if (pediu_quadro_) comecar_quadro(d, escala_ativa_ ? e.superficie() : tela, inicio);
    }
    gasto_ms_ = agora_ms() - inicio;
    custo_ms_ = custo_ms_ == 0 ? gasto_ms_ : custo_ms_ * 0.95 + gasto_ms_ * 0.05;
}

void Sessao::depois_de_apresentar(HRESULT hr, double entrou, double saiu) {
    if (hr == D3DERR_WASSTILLDRAWING) return;  // a placa estava ocupada e o jogo vai tentar de novo
    if (pular_quadro_) {
        pular_quadro_ = false;
        if (raio_x_) raio_.pular_quadro();
    } else if (ultimo_ != 0) {
        Quadro q{static_cast<float>(saiu - ultimo_), static_cast<float>(saiu - entrou), static_cast<float>(gasto_ms_),
                 efeitos_aplicados_ || escala_aplicada_ ? efeitos_.ultima_ms_na_placa() : -1, efeitos_aplicados_};
        q.com_escala = escala_ativa_;
        const bool das_sombras = comparando_ == Comparando::sombras;
        q.podia_pular = das_sombras ? sombras().podia_pular() : reflexo().podia_pular();
        q.pulou = (das_sombras ? sombras().pulados() : reflexo().pulados()) > 0;
        if (raio_x_) {
            const FotoDoQuadro f = raio_.fechar_quadro(saiu, q.total_ms, q.espera_ms);
            q.chamadas = f.chamadas;
            q.desenhos = f.desenhos;
            q.dentro_ms = f.dentro_ms;
        }
        medidor_.quadro(q);
    }
    ultimo_ = saiu;
    LinhaDoTempo& linha = linha_do_tempo();
    if (linha.estado() == LinhaDoTempo::Estado::parada) return;
    const bool pronta = linha.fim_do_quadro(entrou, saiu);
    if (linha.estado() != LinhaDoTempo::Estado::gravando && linha_ligou_raio_) {
        ligar_raio_x(false);  // a linha do tempo tinha ligado só para ela
        linha_ligou_raio_ = false;
    }
    if (pronta) terminar_linha(saiu);
}

Sessao& sessao() {
    static Sessao s;
    return s;
}

}  // namespace

double agora_ms() {
    static const double por_ms = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart) / 1000;
    }();
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / por_ms;
}

void antes_de_apresentar(IDirect3DDevice9* d, IDirect3DSurface9* tela) { sessao().antes_de_apresentar(d, tela); }
void depois_de_apresentar(HRESULT hr, double entrou, double saiu) { sessao().depois_de_apresentar(hr, entrou, saiu); }
void antes_do_reset() { sessao().antes_do_reset(); }
void anotar_api(const std::string& api, const std::string& dll) { sessao().anotar_api(api, dll); }

}  // namespace arc
