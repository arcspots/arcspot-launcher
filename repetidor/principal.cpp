// ArcspotRepetir: redesenha fora do jogo o quadro que a camada gravou, confere a imagem e mede.
//
//   ArcspotRepetir.exe [quadro.arcq] [-api caminho\d3d9.dll] [-vezes N] [-ate N] [-saida pasta] [-sem-motor]
#include <windows.h>
#include <objbase.h>
#include <wincodec.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../camada/versao.h"
#include "../motor/motor.h"
#include "relatorio.h"
#include "repetir.h"

// Num notebook com duas placas, pede a de verdade, a mesma que o jogo usa.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace {

std::string estreito(const std::wstring& w) {
    const int tamanho = static_cast<int>(w.size());
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), tamanho, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(std::max(n, 0)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), tamanho, &s[0], n, nullptr, nullptr);
    return s;
}
std::wstring largo(const std::string& s) {
    const int tamanho = static_cast<int>(s.size());
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), tamanho, nullptr, 0);
    std::wstring w(static_cast<size_t>(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), tamanho, &w[0], n);
    return w;
}

bool salvar_png(const std::wstring& arquivo, uint32_t largura, uint32_t altura, const std::vector<uint8_t>& px) {
    if (px.empty()) return false;
    IWICImagingFactory* fabrica = nullptr;
    IWICStream* saida = nullptr;
    IWICBitmapEncoder* png = nullptr;
    IWICBitmapFrameEncode* quadro = nullptr;
    WICPixelFormatGUID formato = GUID_WICPixelFormat32bppBGR;
    IWICBitmap* mapa = nullptr;
    IWICFormatConverter* sem_alfa = nullptr;
    auto* pontos = const_cast<BYTE*>(px.data());
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(&fabrica))) &&
              SUCCEEDED(fabrica->CreateStream(&saida)) && SUCCEEDED(saida->InitializeFromFilename(arquivo.c_str(), GENERIC_WRITE)) &&
              SUCCEEDED(fabrica->CreateEncoder(GUID_ContainerFormatPng, nullptr, &png)) &&
              SUCCEEDED(png->Initialize(saida, WICBitmapEncoderNoCache)) && SUCCEEDED(png->CreateNewFrame(&quadro, nullptr)) &&
              SUCCEEDED(quadro->Initialize(nullptr)) && SUCCEEDED(quadro->SetSize(largura, altura)) &&
              SUCCEEDED(fabrica->CreateBitmapFromMemory(largura, altura, formato, largura * 4, static_cast<UINT>(px.size()), pontos, &mapa)) &&
              SUCCEEDED(fabrica->CreateFormatConverter(&sem_alfa)) &&
              SUCCEEDED(sem_alfa->Initialize(mapa, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    if (ok) {
        formato = GUID_WICPixelFormat24bppBGR;
        ok = SUCCEEDED(quadro->SetPixelFormat(&formato)) && SUCCEEDED(quadro->WriteSource(sem_alfa, nullptr)) && SUCCEEDED(quadro->Commit()) &&
             SUCCEEDED(png->Commit());
    }
    for (IUnknown* p : std::initializer_list<IUnknown*>{sem_alfa, mapa, quadro, png, saida, fabrica}) {
        if (p) p->Release();
    }
    return ok;
}

bool salvar_texto(const std::wstring& arquivo, const std::string& t) {
    std::FILE* f = _wfopen(arquivo.c_str(), L"wb");
    if (!f) return false;
    const bool ok = std::fwrite(t.data(), 1, t.size(), f) == t.size();
    return std::fclose(f) == 0 && ok;
}

// Acha o nome da DLL sem ler o resto do arquivo, que tem centenas de megabytes.
std::string dll_do_jogo(const std::wstring& arquivo) {
    using namespace arc::quadro_gravado;
    std::FILE* f = _wfopen(arquivo.c_str(), L"rb");
    if (!f) return "";
    std::string t;
    Bloco b = {};
    _fseeki64(f, sizeof kMarca + sizeof kFormato, SEEK_SET);
    while (std::fread(&b, sizeof b, 1, f) == 1 && b.tipo != kTexto) {
        if (_fseeki64(f, b.tamanho, SEEK_CUR) != 0) break;
    }
    if (b.tipo == kTexto && b.tamanho < 65536) {
        t.resize(b.tamanho);
        t.resize(std::fread(&t[0], 1, t.size(), f));
    }
    std::fclose(f);
    const size_t inicio = t.find("\ndll=");
    return inicio == std::string::npos ? "" : t.substr(inicio + 5, t.find('\n', inicio + 5) - inicio - 5);
}

struct Serie {
    std::vector<double> cpu, placa, total;
    void por(const arc::Tempo& t) {
        cpu.push_back(t.cpu_ms);
        total.push_back(t.total_ms);
        if (t.placa_ms >= 0) placa.push_back(t.placa_ms);
    }
    arc::Medidas medidas() const {
        return {arc::mediana(cpu), placa.empty() ? -1 : arc::mediana(placa), arc::mediana(total), static_cast<unsigned>(cpu.size())};
    }
};

// O mesmo quadro pelo motor próprio, alternado com o Direct3D 9. Vazio se deu certo.
std::string medir_motor(const std::wstring& arquivo, arc::Repetidor& r, unsigned vezes, arc::MedidaDoMotor& m, arc::Imagem32& feita) {
    std::FILE* f = _wfopen(arquivo.c_str(), L"rb");
    if (!f) return "nao achei o quadro gravado";
    arc::Motor motor;
    std::string erro = motor.abrir();
    if (erro.empty()) erro = motor.carregar(f);
    std::fclose(f);
    arc::Tempo t;
    if (erro.empty()) erro = motor.repetir(t);  // a primeira prepara os shaders
    if (!erro.empty()) return erro;
    const auto foto = [&] {
        const arc::quadro_gravado::ImagemGravada i = motor.imagem();
        return i.bytes.empty() ? arc::Imagem32() : arc::abrir_pontos(i.largura, i.altura, i.formato, i.bytes.data(), i.por_linha);
    };
    const arc::Imagem32 com_um = foto();
    m.nucleos = arc::Motor::nucleos_bons();
    erro = motor.repetir(t, 0, m.nucleos);
    if (!erro.empty()) return erro;
    feita = foto();
    m.um_e_varios = arc::comparar(com_um.px, feita.px, nullptr);
    // Alternados, e cada vez começando por um, para a temperatura pesar igual nos três.
    Serie series[3];
    const ULONGLONG comecou = GetTickCount64();
    for (unsigned n = 0; vezes ? n < vezes : n < 10 || (n < 300 && GetTickCount64() - comecou < 12000); ++n) {
        for (unsigned k = 0; k < 3; ++k) {
            const unsigned qual = (n + k) % 3;
            if (qual == 0) t = r.repetir(false);
            else erro = motor.repetir(t, 0, qual == 1 ? 1 : m.nucleos);
            if (!erro.empty()) return erro;
            series[qual].por(t);
        }
    }
    m.d3d9 = series[0].medidas();
    m.motor = series[1].medidas();
    m.varios = series[2].medidas();
    m.desenhos = motor.numeros().desenhos;
    m.etapas = motor.numeros().etapas;
    m.pipelines = motor.numeros().pipelines;
    m.problemas = motor.problemas();
    m.enviados_mb = static_cast<double>(motor.numeros().enviados) / 1048576;
    std::vector<double> contas(5);
    for (double& ms : contas) {
        erro = motor.ensaiar(ms);
        if (!erro.empty()) return erro;
    }
    m.conta_ms = arc::mediana(contas);
    return "";
}

int falhou(const std::string& motivo, const std::wstring& pasta) {
    std::printf("ERRO: %s\n", motivo.c_str());
    if (!pasta.empty()) salvar_texto(pasta + L"quadro.txt", "ERRO: " + motivo + "\r\n");
    return 1;
}

}  // namespace

int wmain(int n, wchar_t** args) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::wstring arquivo = L"quadro.arcq", api, pasta;
    unsigned vezes = 0, ate = 0;
    bool com_motor = true;
    for (int i = 1; i < n; ++i) {
        const std::wstring a = args[i];
        const bool tem = i + 1 < n;
        if (a == L"-api" && tem) api = args[++i];
        else if (a == L"-saida" && tem) pasta = args[++i];
        else if (a == L"-vezes" && tem) vezes = static_cast<unsigned>(std::wcstoul(args[++i], nullptr, 10));
        else if (a == L"-sem-motor") com_motor = false;
        else if (a == L"-ate" && tem) ate = static_cast<unsigned>(std::wcstoul(args[++i], nullptr, 10));
        else if (!a.empty() && a[0] != L'-') arquivo = a;
        else return falhou("nao conheco a opcao " + estreito(a), L"");
    }
    if (pasta.empty()) {
        const size_t barra = arquivo.find_last_of(L"\\/");
        pasta = barra == std::wstring::npos ? L"" : arquivo.substr(0, barra + 1);
    } else if (pasta.back() != L'\\' && pasta.back() != L'/') {
        pasta += L'\\';
    }
    if (pasta.empty()) pasta = L".\\";
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::printf("ARCSPOT Repetir %s\n", ARCSPOT_VERSAO);

    // Sem escolha, a mesma DLL que o jogo usava, para medir a mesma coisa.
    std::string nota;
    if (api.empty()) {
        api = largo(dll_do_jogo(arquivo));
        if (api.empty() || GetFileAttributesW(api.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (!api.empty()) nota = "ATENCAO: a DLL que o jogo usava nao esta mais em " + estreito(api);
            api = L"d3d9.dll";
        }
    }
    arc::Repetidor r;
    std::printf("Abrindo %s\n", estreito(api).c_str());
    std::string erro = r.abrir(api);
    if (!erro.empty()) return falhou(erro, pasta);
    std::printf("Placa: %s\nCarregando o quadro...\n", r.placa().c_str());
    try {
        erro = r.carregar(arquivo);
    } catch (const std::bad_alloc&) {
        erro = "faltou memoria para carregar o quadro";
    }
    if (!erro.empty()) return falhou(erro, pasta);
    const auto& g = r.gravacao();

    if (ate) {  // só para investigar: como estava o alvo depois de tantos desenhos
        r.repetir(false, ate);
        const arc::Imagem32 i = r.imagem(true);
        if (!salvar_png(pasta + L"quadro_ate_" + std::to_wstring(ate) + L".png", i.largura, i.altura, i.px)) return falhou("esse alvo nao da para mostrar", L"");
        std::printf("Salvo em quadro_ate_%u.png\n", ate);
        return 0;
    }

    arc::Resultado res;
    res.placa = r.placa();
    res.dll = estreito(api);
    res.nota = nota;
    SYSTEMTIME h = {};
    GetLocalTime(&h);
    char quando[64];
    std::snprintf(quando, sizeof quando, "ARCSPOT %s em %04u-%02u-%02u %02u:%02u", ARCSPOT_VERSAO, h.wYear, h.wMonth, h.wDay, h.wHour, h.wMinute);
    res.quando = quando;
    arc::Imagem32 do_jogo;
    if (!g.imagem.bytes.empty()) do_jogo = arc::abrir_pontos(g.imagem.largura, g.imagem.altura, g.imagem.formato, g.imagem.bytes.data(), g.imagem.por_linha);
    r.repetir(false);
    const arc::Imagem32 primeira = r.imagem();
    std::vector<uint8_t> mapa;
    res.com_o_jogo = arc::comparar(do_jogo.px, primeira.px, &mapa);
    std::printf("Imagem: %s\n", arc::veredito(res.com_o_jogo).c_str());
    bool salvou = salvar_png(pasta + L"quadro_repetido.png", primeira.largura, primeira.altura, primeira.px);
    if (!do_jogo.vazia()) salvou = salvar_png(pasta + L"quadro_jogo.png", do_jogo.largura, do_jogo.altura, do_jogo.px) && salvou;
    if (res.com_o_jogo.comparou) salvou = salvar_png(pasta + L"quadro_diferenca.png", do_jogo.largura, do_jogo.altura, mapa) && salvou;
    if (!salvou) std::printf("AVISO: nao deu para salvar todas as imagens\n");

    // Esquenta primeiro: a placa sobe a velocidade e o driver termina de preparar os shaders. Depois
    // alterna os dois jeitos, para a temperatura e o resto do computador pesarem igual nos dois.
    std::printf("Medindo...\n");
    const ULONGLONG comecou = GetTickCount64();
    const auto passou = [&] { return GetTickCount64() - comecou; };
    if (!vezes) {
        for (int i = 0; i < 200 && passou() < 2000; ++i) r.repetir(i % 2 != 0);
    }
    Serie inteiro, enxuto;
    for (unsigned i = 0; vezes ? i < vezes : i < 10 || (i < 500 && passou() < 12000); ++i) {
        const bool primeiro = i % 2 != 0;
        for (const bool sem : {primeiro, !primeiro}) (sem ? enxuto : inteiro).por(r.repetir(sem));
    }
    r.repetir(true);
    res.sem_repetidos = arc::comparar(primeira.px, r.imagem().px, nullptr);
    r.repetir(false);
    res.entre_repeticoes = arc::comparar(primeira.px, r.imagem().px, nullptr);
    res.inteiro = inteiro.medidas();
    res.enxuto = enxuto.medidas();
    res.problemas = r.problemas();
    res.parou = "medir as etapas";
    // Já salva: se a parte seguinte parar no meio, o que foi medido até aqui não se perde.
    if (!salvar_texto(pasta + L"quadro.txt", arc::relatorio(g, res))) return falhou("nao deu para salvar o quadro.txt", L"");

    // Quanto pesa cada etapa pequena e cheia. Alternadas entre si e com o quadro inteiro, pelo mesmo motivo.
    const std::vector<arc::quadro_gravado::Corte> cortes = arc::quadro_gravado::cortes(g);
    if (!cortes.empty()) {
        std::printf("Medindo as etapas...\n");
        std::vector<std::vector<uint8_t>> pular;
        for (const auto& c : cortes) pular.push_back(arc::quadro_gravado::o_que_pular(g, c));
        std::vector<Serie> series(cortes.size());
        Serie base;
        const ULONGLONG inicio = GetTickCount64();
        for (unsigned i = 0; vezes ? i < vezes : i < 10 || (i < 200 && GetTickCount64() - inicio < 15000); ++i) {
            base.por(r.repetir(false));
            for (size_t c = 0; c < cortes.size(); ++c) series[c].por(r.repetir(false, 0, &pular[c]));
        }
        res.base_dos_cortes = base.medidas();
        for (size_t c = 0; c < cortes.size(); ++c) {
            r.repetir(false, 0, &pular[c]);
            res.cortes.push_back({cortes[c].nome, cortes[c].desenhos, series[c].medidas(), arc::comparar(primeira.px, r.imagem().px, nullptr)});
        }
    }
    if (com_motor) {
        res.motor.tentou = true;
        res.parou = "desenhar com o motor proprio";
        res.motor.erro = "comecou e nao terminou";  // o que fica escrito se o driver derrubar o programa no meio
        if (!salvar_texto(pasta + L"quadro.txt", arc::relatorio(g, res))) return falhou("nao deu para salvar o quadro.txt", L"");
        std::printf("Desenhando com o motor proprio...\n");
        arc::Imagem32 feita;
        res.motor.erro = medir_motor(arquivo, r, vezes, res.motor, feita);
        if (res.motor.erro.empty()) {
            res.motor.com_o_jogo = arc::comparar(do_jogo.px, feita.px, nullptr);
            res.motor.com_o_d3d9 = arc::comparar(primeira.px, feita.px, nullptr);
            salvar_png(pasta + L"quadro_motor.png", feita.largura, feita.altura, feita.px);
        }
    }
    res.parou.clear();
    const std::string t = arc::relatorio(g, res);
    std::printf("\n%s", t.c_str());
    if (!salvar_texto(pasta + L"quadro.txt", t)) return falhou("nao deu para salvar o quadro.txt", L"");
    return arc::aceitavel(res.com_o_jogo) ? 0 : 2;
}
