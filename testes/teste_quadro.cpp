// O arquivo do quadro gravado: ler, preparar os pedidos, achar os repetidos e escrever o relatório.
// Os arquivos são montados aqui, pedido por pedido.
#include "../repetidor/leitura.h"
#include "../repetidor/relatorio.h"
#include "comum.h"

#include <algorithm>
#include <array>
#include <map>

using namespace arc;
using namespace arc::quadro_gravado;

namespace {

uint32_t pos(const char* nome) { return static_cast<uint32_t>(posicao_de(nome)); }

struct Arquivo {
    std::vector<uint8_t> b;
    uint32_t recursos = 0;
    Arquivo() {
        bytes(kMarca, 8);
        bytes(&kFormato, 4);
    }
    void bytes(const void* p, size_t n) { b.insert(b.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n); }
    void bloco(uint32_t tipo, const Pacote& p) {
        const Bloco c = {tipo, static_cast<uint32_t>(p.tamanho())};
        bytes(&c, sizeof c);
        bytes(p.dados(), p.tamanho());
    }
    template <class... A>
    void pedir(const char* nome, A... a) { bloco(pos(nome), Pacote().por(a...)); }
    uint32_t recurso(Classe classe, uint32_t largura, uint32_t altura = 1, uint32_t formato = 22, uint32_t uso = 0, uint32_t niveis = 1) {
        const Recurso r = {++recursos, classe, largura, altura, 1, niveis, uso, formato, 0, 0, 0};
        bloco(kRecurso, Pacote().bytes(&r, sizeof r));
        return r.id;
    }
    void conteudo(uint32_t id, const std::vector<uint8_t>& v) {
        bloco(kConteudo, Pacote().por(id, 0u, 0u, 1u, static_cast<uint32_t>(v.size())).bytes(v.data(), v.size()));
    }
    void mudou(uint32_t id, uint32_t inicio, const std::vector<uint8_t>& v) { bloco(kMudou, Pacote().por(id, inicio).bytes(v.data(), v.size())); }
    void fim() {
        const std::string t = "versao=1.0.0\napi=Vulkan\nresolucao=2x2\nmods=nenhum\naviso=algo (3)\n";
        bloco(kTexto, Pacote().bytes(t.data(), t.size()));
        bloco(kFim, Pacote());
    }
};

std::string ler(const std::vector<uint8_t>& b, Gravacao& g, const Receptor& quem = {}) {
    std::FILE* f = std::tmpfile();
    if (!b.empty()) std::fwrite(b.data(), 1, b.size(), f);
    std::rewind(f);
    const std::string erro = ler_gravacao(f, g, quem);
    std::fclose(f);
    return erro;
}

constexpr uint32_t kDinamico = 0x208;

// Um quadro pequeno com um pouco de tudo.
Arquivo completo() {
    Arquivo a;
    const uint32_t tela = a.recurso(kTela, 2, 2);
    const uint32_t vb = a.recurso(kVertices, 64, 1, 0, kDinamico);
    a.conteudo(vb, std::vector<uint8_t>(64, 1));
    a.pedir("SetRenderTarget", 0u, tela, 0u, 0u);
    a.pedir("SetStreamSource", 0u, vb, 0u, 8u);
    a.bloco(kComeco, Pacote());
    a.pedir("SetRenderState", 7u, 1u);
    a.pedir("DrawPrimitive", 4u, 0u, 1u);
    a.mudou(vb, 0, std::vector<uint8_t>(8, 9));
    a.pedir("DrawPrimitive", 4u, 0u, 1u);
    const uint32_t cabeca[4] = {2, 2, 22, 8};
    a.bloco(kImagem, Pacote().bytes(cabeca, 16).bytes(std::vector<uint8_t>(16, 50).data(), 16));
    a.fim();
    return a;
}

std::vector<bool> repetidos(const Gravacao& g) {
    std::vector<bool> r;
    for (const Pedido& q : g.quadro) r.push_back(q.repetido);
    return r;
}

}  // namespace

TESTE("quadro: um arquivo inteiro e lido, com textos, avisos e imagem") {
    Gravacao g;
    int conteudos = 0;
    Receptor quem;
    quem.conteudo = [&](const Conteudo& c, const uint8_t* p) { conteudos += c.id == 2 && p[63] == 1; };
    EXIGE(ler(completo().b, g, quem) == "" && conteudos == 1 && g.recursos.size() == 2);
    EXIGE(g.textos["api"] == "Vulkan" && g.avisos.size() == 1 && g.imagem.largura == 2 && g.imagem.bytes.size() == 16);
    EXIGE(g.ajustes.size() == 2 && g.quadro.size() == 4);
}

TESTE("quadro: cortado em qualquer ponto, avisa que esta incompleto") {
    const std::vector<uint8_t> b = completo().b;
    for (size_t n = 0; n < b.size(); ++n) {
        Gravacao g;
        EXIGE(ler({b.begin(), b.begin() + static_cast<std::ptrdiff_t>(n)}, g) != "");
    }
}

TESTE("quadro: estragado em qualquer byte, nunca le fora do lugar") {
    const std::vector<uint8_t> b = completo().b;
    for (size_t i = 0; i < b.size(); ++i) {
        for (const int v : {0x00, 0x7F, 0xFF, 0x01}) {
            std::vector<uint8_t> ruim = b;
            ruim[i] = static_cast<uint8_t>(ruim[i] ^ v);
            Gravacao g;
            if (ler(ruim, g) == "") relatorio(g, {});  // o que passou ainda tem que dar para usar
        }
    }
}

TESTE("quadro: um pedido que usa o que nao foi gravado e recusado") {
    for (const char* nome : {"SetTexture", "SetStreamSource", "SetRenderTarget"}) {
        Arquivo a;
        a.recurso(kTela, 2, 2);
        a.bloco(kComeco, Pacote());
        if (std::string(nome) == "SetTexture") a.pedir(nome, 0u, 9u);
        else a.pedir(nome, 0u, 9u, 0u, 0u);
        a.fim();
        Gravacao g;
        EXIGE(ler(a.b, g) != "");
    }
}

TESTE("quadro: escrever onde um desenho ja leu cria outra versao; onde ninguem leu, nao") {
    Arquivo a;
    a.recurso(kTela, 2, 2);
    const uint32_t vb = a.recurso(kVertices, 64, 1, 0, kDinamico);
    a.conteudo(vb, std::vector<uint8_t>(64, 1));
    a.pedir("SetStreamSource", 0u, vb, 0u, 8u);
    a.bloco(kComeco, Pacote());
    a.mudou(vb, 0, std::vector<uint8_t>(24, 2));   // antes de qualquer desenho
    a.pedir("DrawPrimitive", 4u, 0u, 1u);          // lê 0 a 24
    a.mudou(vb, 24, std::vector<uint8_t>(24, 3));  // em fila: ninguém leu ainda
    a.pedir("DrawPrimitive", 4u, 3u, 1u);
    a.mudou(vb, 0, std::vector<uint8_t>(8, 4));    // deu a volta
    a.pedir("DrawPrimitive", 4u, 0u, 1u);
    a.fim();
    Gravacao g;
    EXIGE(ler(a.b, g) == "" && g.versoes.size() == 2);
    const Versao &velha = g.versoes[0], &nova = g.versoes[1];
    EXIGE(velha.id == vb && velha.bytes[0] == 2 && velha.bytes[24] == 3 && velha.bytes[48] == 1);
    EXIGE(nova.id > kPrimeiraVersao && nova.original == vb && nova.bytes[0] == 4 && nova.bytes[8] == 2);
    EXIGE(nova.bytes.size() == 24);  // só até onde o desenho lê
    // Antes do último desenho entra um pedido nosso, que liga a versão nova. Ele não conta como do jogo.
    EXIGE(g.quadro.size() == 4 && g.quadro[2].nosso && g.quadro[2].tipo == pos("SetStreamSource"));
    EXIGE(ler_em<uint32_t>(g.numeros.data() + g.quadro[2].inicio, 4) == nova.id && contar(g).count(pos("SetStreamSource")) == 0);
}

TESTE("quadro: so e repetido o que a placa ja tinha") {
    Arquivo a;
    const uint32_t tela = a.recurso(kTela, 2, 2);
    a.pedir("SetRenderState", 7u, 1u);
    a.bloco(kComeco, Pacote());
    a.pedir("SetRenderState", 7u, 1u);   // já estava nos ajustes: repetido
    a.pedir("SetRenderState", 7u, 0u);
    a.pedir("SetRenderState", 14u, 0u);  // outro ajuste, mesmo valor: não
    a.pedir("SetRenderState", 7u, 0u);   // repetido
    a.pedir("SetViewport", 0u, 0u, 1u, 1u, 0u, 0u);
    a.pedir("SetViewport", 0u, 0u, 1u, 1u, 0u, 0u);  // repetido
    a.pedir("SetRenderTarget", 0u, tela, 0u, 0u);
    a.pedir("SetViewport", 0u, 0u, 1u, 1u, 0u, 0u);  // o alvo voltou a área ao tamanho dele: não é à toa
    a.pedir("SetFVF", 2u);
    a.pedir("SetVertexDeclaration", 0u);
    a.pedir("SetFVF", 2u);                           // o outro tinha mudado o formato
    a.fim();
    Gravacao g;
    EXIGE(ler(a.b, g) == "");
    EXIGE((repetidos(g) == std::vector<bool>{true, false, false, true, false, true, false, false, false, false, false}));
}

TESTE("quadro: um desenho sem buffer solta o que estava ligado, entao ligar de novo nao e a toa") {
    Arquivo a;
    a.recurso(kTela, 2, 2);
    const uint32_t vb = a.recurso(kVertices, 64), ib = a.recurso(kIndices, 64, 1, 101);
    a.bloco(kComeco, Pacote());
    const std::vector<uint8_t> pontos(12);
    a.pedir("SetStreamSource", 0u, vb, 0u, 4u);
    a.pedir("SetIndices", ib);
    a.bloco(pos("DrawPrimitiveUP"), Pacote().por(4u, 1u, 4u).bytes(pontos.data(), 12));
    a.pedir("SetStreamSource", 0u, vb, 0u, 4u);
    a.pedir("SetIndices", ib);  // este continuava ligado
    a.bloco(pos("DrawIndexedPrimitiveUP"), Pacote().por(4u, 0u, 3u, 1u, 101u, 4u, 6u).bytes(pontos.data(), 8).bytes(pontos.data(), 12));
    a.pedir("SetIndices", ib);
    a.fim();
    Gravacao g;
    EXIGE(ler(a.b, g) == "");
    EXIGE((repetidos(g) == std::vector<bool>{false, false, false, false, true, false, false}));
}

TESTE("quadro: constantes so sao repetidas se todas ja tinham o mesmo valor") {
    Arquivo a;
    a.recurso(kTela, 2, 2);
    a.bloco(kComeco, Pacote());
    const auto por = [&](uint32_t inicio, std::vector<float> v) {
        a.bloco(pos("SetPixelShaderConstantF"), Pacote().por(inicio, static_cast<uint32_t>(v.size() / 4)).bytes(v.data(), v.size() * 4));
    };
    por(2, {0, 0, 0, 0});              // zero, mas ninguém tinha dito: não é repetido
    por(3, {1, 2, 3, 4});
    por(2, {0, 0, 0, 0, 1, 2, 3, 4});  // as duas de uma vez: repetido
    por(2, {0, 0, 0, 0, 1, 2, 3, 5});
    por(1, {0, 0, 0, 0, 0, 0, 0, 0});  // a 1 ainda não se sabia
    a.fim();
    Gravacao g;
    EXIGE(ler(a.b, g) == "");
    EXIGE((repetidos(g) == std::vector<bool>{false, false, true, false, false}));
}

TESTE("quadro: as etapas a medir sao as cheias em alvo pequeno, uma a uma, por tipo e todas") {
    Arquivo a;
    const uint32_t tela = a.recurso(kTela, 64, 64), sombra = a.recurso(kAlvo, 16, 16, 114, 1), reflexo = a.recurso(kAlvo, 32, 16, 113, 1);
    a.pedir("SetRenderTarget", 0u, tela, 0u, 0u);
    a.bloco(kComeco, Pacote());
    const auto etapa = [&](uint32_t alvo, int desenhos) {
        a.pedir("SetRenderTarget", 0u, alvo, 0u, 0u);
        for (int i = 0; i < desenhos; ++i) a.pedir("DrawPrimitive", 4u, 0u, 1u);
    };
    etapa(sombra, 100);
    etapa(tela, 300);   // muitos, mas na tela inteira
    etapa(sombra, 120);
    etapa(reflexo, 150);
    etapa(reflexo, 99);  // poucos
    const uint32_t cabeca[4] = {64, 64, 22, 256};
    a.bloco(kImagem, Pacote().bytes(cabeca, 16).bytes(std::vector<uint8_t>(64 * 256).data(), 64 * 256));
    a.fim();
    Gravacao g;
    EXIGE(ler(a.b, g) == "");
    const std::vector<Corte> c = cortes(g);
    EXIGE(c.size() == 5 && c[0].nome == "etapa 1, 16x16 R32F" && c[2].nome == "etapa 4, 32x16 A16B16G16R16F");
    EXIGE(c[3].nome == "todas as de 16x16 R32F" && c[3].desenhos == 220 && c[4].desenhos == 370 && c[4].quais.size() == 3);
    const std::vector<uint8_t> p = o_que_pular(g, c[4]);
    EXIGE(std::count(p.begin(), p.end(), 1) == 370);  // os alvos continuam sendo trocados
}

TESTE("quadro: sem uma etapa, cada desenho que fica encontra os mesmos ajustes de antes") {
    uint32_t semente = 7;
    const auto sorte = [&](uint32_t n) { return (semente = semente * 1664525u + 1013904223u) / 65536 % n; };
    for (int vez = 0; vez < 60; ++vez) {
        Arquivo a;
        const uint32_t tela = a.recurso(kTela, 64, 64), sombra = a.recurso(kAlvo, 16, 16, 114, 1);
        a.bloco(kComeco, Pacote());
        for (int i = 0; i < 400; ++i) {
            switch (sorte(8)) {
                case 0: a.pedir("SetRenderState", 7 + sorte(3), sorte(3)); break;
                case 1: a.pedir("SetSamplerState", sorte(2), 1 + sorte(2), sorte(3)); break;
                case 2: a.pedir("SetFVF", sorte(4)); break;
                case 3: a.pedir("SetVertexDeclaration", 0u); break;
                case 4: case 5: {
                    const uint32_t n = 1 + sorte(4);
                    std::vector<float> v(n * 4);
                    for (float& f : v) f = static_cast<float>(sorte(5));
                    a.bloco(pos("SetVertexShaderConstantF"), Pacote().por(sorte(5), n).bytes(v.data(), v.size() * 4));
                    break;
                }
                case 6: a.pedir("DrawPrimitive", 4u, 0u, 1u); break;
                default: if (sorte(4) == 0) a.pedir("SetRenderTarget", 0u, sorte(2) ? tela : sombra, 0u, 0u); break;
            }
        }
        a.fim();
        Gravacao g;
        EXIGE(ler(a.b, g) == "");
        const std::vector<EtapaGravada> e = etapas(g);
        Corte c;
        for (size_t i = 0; i < e.size(); i += 2) c.quais.push_back(i);
        const std::vector<uint8_t> pular = o_que_pular(g, c);
        // Refaz os ajustes dos dois jeitos e compara em cada desenho que ficou.
        using Placa = std::map<std::array<uint32_t, 3>, std::vector<uint8_t>>;
        const auto por = [&](Placa& placa, const Pedido& q) {
            const uint8_t* p = g.numeros.data() + q.inicio;
            const uint32_t u0 = ler_em<uint32_t>(p), u1 = q.tamanho > 4 ? ler_em<uint32_t>(p, 4) : 0;
            const std::vector<uint8_t> tudo(p, p + q.tamanho);
            if (q.tipo == pos("SetRenderState")) placa[{q.tipo, u0, 0}] = tudo;
            else if (q.tipo == pos("SetSamplerState")) placa[{q.tipo, u0, u1}] = tudo;
            else if (q.tipo == pos("SetFVF")) placa[{1, 0, 0}] = tudo;
            else if (q.tipo == pos("SetVertexDeclaration")) placa[{1, 0, 0}] = {9};
            else if (q.tipo == pos("SetVertexShaderConstantF")) {
                for (uint32_t k = 0; k < u1; ++k) placa[{2, u0 + k, 0}].assign(p + 8 + k * 16, p + 24 + k * 16);
            }
        };
        Placa inteiro, cortado;
        size_t ajustes_a_menos = 0;
        for (size_t i = 0; i < g.quadro.size(); ++i) {
            const Pedido& q = g.quadro[i];
            por(inteiro, q);
            if (!pular[i]) por(cortado, q);
            else ajustes_a_menos += !e_um_desenho(q.tipo);
            if (e_um_desenho(q.tipo) && !pular[i]) EXIGE(inteiro == cortado);
        }
        EXIGE(ajustes_a_menos > 20);
    }
}

TESTE("quadro: os vertices que cada desenho le, com e sem instancias") {
    Ligacoes l;
    l.fluxos[0] = {5, 100, 10, 1};
    std::vector<Faixa> f;
    const auto junta = [&](const Faixa& x) { f.push_back(x); };
    l.vertices(-2, 4, true, junta);
    EXIGE(f.size() == 1 && f[0].de == 100 && f[0].ate == 140);
    l.fluxos[0].frequencia = Ligacoes::kRepetido | 7;
    l.fluxos[1] = {6, 0, 16, Ligacoes::kPorInstancia | 2};
    f.clear();
    l.vertices(3, 4, true, junta);
    EXIGE(f[0].de == 130 && f[0].ate == 170 && f[1].de == 0 && f[1].ate == 64);  // 7 instâncias, uma troca a cada 2
}

TESTE("quadro: tamanho dos formatos, inclusive os comprimidos em nivel pequeno") {
    constexpr uint32_t dxt1 = quatro_letras('D', 'X', 'T', '1'), dxt5 = quatro_letras('D', 'X', 'T', '5');
    EXIGE(bytes_por_linha(dxt1, 64) == 128 && linhas(dxt1, 64) == 16 && bytes_por_linha(dxt5, 1) == 16 && linhas(dxt5, 2) == 1);
    EXIGE(bytes_por_linha(113, 3) == 24 && linhas(21, 5) == 5 && bytes_por_linha(999, 5) == 0 && no_nivel(5, 9) == 1);
}

TESTE("quadro: a comparacao separa identica, arredondada e diferente") {
    std::vector<uint8_t> a(400, 100), b = a, mapa;
    EXIGE(veredito(comparar(a, b, &mapa)) == "IDENTICA" && mapa[0] == 0 && comparar(a, b, nullptr).psnr == 99);
    b[0] = 102;
    EXIGE(veredito(comparar(a, b, &mapa)) == "IGUAL (so arredondamento)" && mapa[0] == 16 && comparar(a, b, nullptr).iguais == 99);
    b[0] = 200;
    EXIGE(veredito(comparar(a, b, nullptr)) == "QUASE IGUAL" && aceitavel(comparar(a, b, nullptr)));
    b[40] = 0;
    EXIGE(veredito(comparar(a, b, nullptr)) == "DIFERENTE" && !aceitavel(comparar(a, b, nullptr)));
    b[3] = 0;  // o quarto byte não é cor
    EXIGE(comparar(a, b, nullptr).iguais == 98 && !aceitavel(comparar(a, {}, nullptr)));
    EXIGE(mediana({3, 1, 2}) == 2 && mediana({4, 1, 2, 3}) == 2.5 && mediana({}) == 0);
}

TESTE("quadro: o relatorio conta os pedidos, as etapas e o que faltou") {
    Gravacao g;
    EXIGE(ler(completo().b, g) == "");
    Resultado r;
    r.placa = "GTX";
    r.dll = "vulkan.dll";
    r.inteiro = {10, 16, 20, 5};
    r.enxuto = {9, -1, 20, 5};
    r.problemas = {"nao criou"};
    r.base_dos_cortes = {2, 17, 18, 5};
    r.cortes = {{"todas as de 256x256 R32F", 3000, {1.5, 15, 16, 5}, comparar({1, 2, 3, 4}, {1, 2, 3, 4}, nullptr)}};
    EXIGE(!contem(relatorio(g, r), "motor proprio"));
    r.motor.tentou = true;
    r.motor.erro = "sem Vulkan";
    EXIGE(contem(relatorio(g, r), "nao desenhou: sem Vulkan"));
    r.motor.erro.clear();
    r.motor.motor = {1.25, 15, 16, 7};
    r.motor.problemas = {"um cubo"};
    EXIGE(contem(relatorio(g, r), "    1.25") && contem(relatorio(g, r), "FALTA NO MOTOR: um cubo"));
    EXIGE(!contem(relatorio(g, r), "nucleos"));
    r.motor.nucleos = 4;
    r.motor.varios = {0.75, 15, 16, 7};
    EXIGE(contem(relatorio(g, r), "pelo motor, 4 nucleos") && contem(relatorio(g, r), "    0.75"));
    const std::string t = relatorio(g, r);
    EXIGE(t.rfind("IMAGEM: SEM COMPARACAO\r\nQUADRO: 10.00 ms no processador\r\n", 0) == 0);
    EXIGE(!contem(t, "INCOMPLETO"));
    r.parou = "medir as etapas";
    r.quando = "ARCSPOT 9";
    EXIGE(contem(relatorio(g, r), "no processador\r\nINCOMPLETO: parou em medir as etapas\r\n\r\n") && contem(relatorio(g, r), "Repetido por ARCSPOT 9\r\n"));
    EXIGE(contem(t, "Os pedidos: 3, sendo 2 desenhos. Repetidos a toa: 0") && contem(t, "-10.0%") && contem(t, "algo (3)") && contem(t, "nao criou"));
    EXIGE(contem(t, "todas as de 256x256 R32F") && contem(t, "   -0.50") && contem(t, "   -2.00"));
    EXIGE(contem(t, "    1  2x2 X8R8G8B8                              2         3          0"));
}

int main() { return rodar_testes(); }
