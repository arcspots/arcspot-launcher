#include "leitura.h"

#include <algorithm>
#include <sstream>

namespace arc {
namespace quadro_gravado {
namespace {

#define POSICAO(nome) static_cast<uint32_t>(ARC_POSICAO(nome))

constexpr uint32_t kDesenhos[] = {POSICAO(DrawPrimitive), POSICAO(DrawIndexedPrimitive), POSICAO(DrawPrimitiveUP),
                                  POSICAO(DrawIndexedPrimitiveUP)};

// O tamanho dos números de cada pedido, para um arquivo estragado não fazer ler fora do lugar.
// Zero de volta é "não sei repetir este".
bool tamanho_certo(uint32_t tipo, const uint8_t* p, uint64_t n) {
    const auto u = [&](size_t i) { return static_cast<uint64_t>(ler_em<uint32_t>(p, i * 4)); };
    switch (tipo) {
        case POSICAO(BeginScene): case POSICAO(EndScene): return n == 0;
        case POSICAO(SetVertexDeclaration): case POSICAO(SetFVF): case POSICAO(SetVertexShader): case POSICAO(SetPixelShader):
        case POSICAO(SetIndices): return n == 4;
        case POSICAO(SetRenderState): case POSICAO(SetTexture): case POSICAO(SetStreamSourceFreq): return n == 8;
        case POSICAO(SetSamplerState): case POSICAO(SetTextureStageState): case POSICAO(DrawPrimitive):
        case POSICAO(SetDepthStencilSurface): return n == 12;
        case POSICAO(SetRenderTarget): case POSICAO(SetStreamSource): case POSICAO(SetScissorRect): return n == 16;
        case POSICAO(SetClipPlane): return n == 20;
        case POSICAO(SetViewport): case POSICAO(DrawIndexedPrimitive): return n == 24;
        case POSICAO(SetTransform): case POSICAO(SetMaterial): return n == 68;
        case POSICAO(ColorFill): return n == 36;
        case POSICAO(StretchRect): return n == 68;
        case POSICAO(Clear): return n >= 20 && n == 20 + u(0) * 16;
        case POSICAO(SetVertexShaderConstantF): return n >= 8 && u(0) + u(1) <= 8192 && n == 8 + u(1) * 16;
        case POSICAO(SetPixelShaderConstantF): return n >= 8 && u(0) + u(1) <= 224 && n == 8 + u(1) * 16;
        case POSICAO(SetVertexShaderConstantI): case POSICAO(SetPixelShaderConstantI):
            return n >= 8 && u(0) + u(1) <= 2048 && n == 8 + u(1) * 16;
        case POSICAO(SetVertexShaderConstantB): case POSICAO(SetPixelShaderConstantB):
            return n >= 8 && u(0) + u(1) <= 2048 && n == 8 + u(1) * 4;
        case POSICAO(DrawPrimitiveUP):
            return n >= 12 && u(1) < (1u << 24) && n == 12 + quantos_indices(static_cast<uint32_t>(u(0)), static_cast<uint32_t>(u(1))) * u(2);
        case POSICAO(DrawIndexedPrimitiveUP): {
            if (n < 28 || u(3) >= (1u << 24) || u(1) + u(2) >= (1u << 24)) return false;
            const uint64_t indices = quantos_indices(static_cast<uint32_t>(u(0)), static_cast<uint32_t>(u(3))) * (u(4) == 102 ? 4ull : 2ull);
            return u(6) == indices && n == 28 + ((indices + 3) & ~3ull) + (u(1) + u(2)) * u(5);
        }
        default: return false;
    }
}

bool e_de_constantes(uint32_t tipo) {
    return tipo == POSICAO(SetVertexShaderConstantF) || tipo == POSICAO(SetVertexShaderConstantI) || tipo == POSICAO(SetVertexShaderConstantB) ||
           tipo == POSICAO(SetPixelShaderConstantF) || tipo == POSICAO(SetPixelShaderConstantI) || tipo == POSICAO(SetPixelShaderConstantB);
}

// Qual ajuste o pedido troca. Dois pedidos com a mesma chave: o último vale. Falso se não é um ajuste simples.
bool chave_de(uint32_t tipo, const uint8_t* p, uint64_t& chave) {
    const auto u = [&](size_t i) { return ler_em<uint32_t>(p, i * 4); };
    chave = static_cast<uint64_t>(tipo) << 32;
    switch (tipo) {
        case POSICAO(SetRenderTarget): case POSICAO(SetClipPlane): case POSICAO(SetRenderState): case POSICAO(SetTexture):
        case POSICAO(SetStreamSource): case POSICAO(SetStreamSourceFreq): case POSICAO(SetTransform): chave |= u(0); return true;
        case POSICAO(SetSamplerState): case POSICAO(SetTextureStageState): chave |= u(0) << 8 | u(1); return true;
        // O formato dos vértices vem de um ou de outro: o último vale.
        case POSICAO(SetVertexDeclaration): case POSICAO(SetFVF): chave = static_cast<uint64_t>(POSICAO(SetFVF)) << 32; return true;
        case POSICAO(SetDepthStencilSurface): case POSICAO(SetViewport): case POSICAO(SetScissorRect): case POSICAO(SetMaterial):
        case POSICAO(SetVertexShader): case POSICAO(SetPixelShader): case POSICAO(SetIndices): return true;
        default: return false;
    }
}

class Preparador {
public:
    explicit Preparador(Gravacao& g) : g_(g) {}

    bool dinamico(uint32_t id) const {
        const Recurso* r = g_.recurso(id);
        return r && (r->uso & 0x200) && (r->classe == kVertices || r->classe == kIndices);
    }
    void guardar(uint32_t id, const uint8_t* p, size_t n) { atuais_[id] = {id, {p, p + n}, {}, false}; }

    // Todo pedido passa por aqui, na ordem. Um buffer que o jogo reescreve no meio do quadro vira
    // vários buffers parados, um por versão: assim repetir não mede a espera por um Lock.
    std::string pedido(uint32_t tipo, const uint8_t* p, uint32_t n, std::vector<Pedido>& onde) {
        if (tipo == kMudou) return mudou(p, n);
        if (!tamanho_certo(tipo, p, n)) return "um pedido com tamanho errado";
        const auto u = [&](size_t i) { return ler_em<uint32_t>(p, i * 4); };
        if (tipo == POSICAO(SetStreamSource)) {
            if (u(0) >= Ligacoes::kFluxos || !da_classe(u(1), kVertices)) return "um buffer que nao existe";
            Fluxo& s = l_.fluxos[u(0)];
            s = {u(1), u(2), u(3), s.frequencia};
            fluxo(u(0), onde, false);
            return "";
        }
        if (tipo == POSICAO(SetIndices)) {
            if (!da_classe(u(0), kIndices)) return "um buffer que nao existe";
            l_.indices = u(0);
            indices(onde, false);
            return "";
        }
        if (tipo == POSICAO(SetStreamSourceFreq) && u(0) < Ligacoes::kFluxos) l_.fluxos[u(0)].frequencia = u(1);
        const std::string erro = conferir_ids(tipo, u);
        if (!erro.empty()) return erro;
        if (e_um_desenho(tipo)) {
            trocar_versoes(onde);
            if (tipo == POSICAO(DrawPrimitive)) usar(u(1), quantos_indices(u(0), u(2)), false);
            if (tipo == POSICAO(DrawIndexedPrimitive)) {
                usar(static_cast<int64_t>(ler_em<int32_t>(p, 4)) + u(2), u(3), true);
                const Recurso* r = g_.recurso(l_.indices);
                const uint64_t cada = r && r->formato == 102 ? 4 : 2;
                usado({l_.indices, u(4) * cada, (static_cast<uint64_t>(u(4)) + quantos_indices(u(0), u(5))) * cada});
            }
        }
        por(onde, tipo, p, n, false);
        if (tipo == POSICAO(DrawPrimitiveUP) || tipo == POSICAO(DrawIndexedPrimitiveUP)) l_.fluxos[0].id = 0;
        if (tipo == POSICAO(DrawIndexedPrimitiveUP)) l_.indices = 0;
        return "";
    }

    void terminar() {
        for (auto& a : atuais_) fechar_versao(a.first, a.second);
        marcar_repetidos();
    }

private:
    struct Atual {
        uint32_t id;  // a versão que está valendo
        std::vector<uint8_t> bytes;
        std::vector<std::pair<uint64_t, uint64_t>> usadas;  // o que os desenhos já leram dela
        bool trocada = false;
    };

    bool da_classe(uint32_t id, uint32_t classe) const {
        const Recurso* r = g_.recurso(id);
        return id == 0 || (r && r->classe == classe);
    }
    template <class U>
    std::string conferir_ids(uint32_t tipo, U u) const {
        bool ok = true;
        const auto superficie = [&](size_t i) {
            const Recurso* r = g_.recurso(u(i));
            if (u(i) == 0) return;
            const bool textura = r && (r->classe == kTextura || r->classe == kCubo);
            const bool solta = r && r->classe >= kAlvo && r->classe <= kTela;
            ok = ok && (textura || solta) && u(i + 1) < (r->classe == kCubo ? 6u : 1u) && u(i + 2) < std::max(1u, r->niveis);
        };
        if (tipo == POSICAO(SetTexture)) {
            const Recurso* r = g_.recurso(u(1));
            ok = u(1) == 0 || (r && r->classe <= kVolume);
        } else if (tipo == POSICAO(SetVertexShader)) {
            ok = da_classe(u(0), kShaderV);
        } else if (tipo == POSICAO(SetPixelShader)) {
            ok = da_classe(u(0), kShaderP);
        } else if (tipo == POSICAO(SetVertexDeclaration)) {
            ok = da_classe(u(0), kFormatoDeVertice);
        } else if (tipo == POSICAO(SetRenderTarget)) {
            ok = u(0) < 4;
            superficie(1);
        } else if (tipo == POSICAO(SetDepthStencilSurface) || tipo == POSICAO(ColorFill)) {
            superficie(0);
        } else if (tipo == POSICAO(StretchRect)) {
            superficie(0);
            superficie(8);
        }
        return ok ? "" : "um pedido usa algo que nao foi gravado";
    }

    void por(std::vector<Pedido>& onde, uint32_t tipo, const uint8_t* p, uint32_t n, bool nosso) {
        Pedido q = {tipo, static_cast<uint32_t>(g_.numeros.size()), n, nosso};
        g_.numeros.insert(g_.numeros.end(), p, p + n);
        g_.numeros.resize((g_.numeros.size() + 3) & ~static_cast<size_t>(3));
        onde.push_back(q);
    }
    uint32_t valendo(uint32_t id) const {
        const auto a = atuais_.find(id);
        return a == atuais_.end() ? id : a->second.id;
    }
    void fluxo(uint32_t i, std::vector<Pedido>& onde, bool nosso) {
        const uint32_t v[4] = {i, valendo(l_.fluxos[i].id), l_.fluxos[i].inicio, l_.fluxos[i].passo};
        por(onde, POSICAO(SetStreamSource), reinterpret_cast<const uint8_t*>(v), sizeof v, nosso);
    }
    void indices(std::vector<Pedido>& onde, bool nosso) {
        const uint32_t v = valendo(l_.indices);
        por(onde, POSICAO(SetIndices), reinterpret_cast<const uint8_t*>(&v), sizeof v, nosso);
    }

    void usado(const Faixa& f) {
        const auto a = atuais_.find(f.id);
        if (a == atuais_.end()) return;
        auto& u = a->second.usadas;
        // O jogo escreve em fila, então quase sempre a faixa nova encosta na última.
        if (!u.empty() && f.de >= u.back().first && f.de <= u.back().second) u.back().second = std::max(u.back().second, f.ate);
        else u.push_back({f.de, f.ate});
    }
    void usar(int64_t primeiro, uint32_t n, bool com_indices) {
        l_.vertices(primeiro, n, com_indices, [&](const Faixa& f) { usado(f); });
    }

    // A primeira versão é o próprio buffer do jogo, e só precisa ser guardada se algo foi escrito nele.
    void fechar_versao(uint32_t original, Atual& a) {
        if (!a.trocada) return;
        if (a.id != original) {
            // Só até onde os desenhos leem. Um buffer grande reescrito do começo centenas de vezes por
            // quadro não caberia na memória com uma cópia inteira de cada vez.
            uint64_t fim = 0;
            for (const auto& f : a.usadas) fim = std::max(fim, f.second);
            a.bytes.resize(static_cast<size_t>(std::min<uint64_t>(fim, a.bytes.size())));
            a.bytes.shrink_to_fit();
        }
        if (!a.bytes.empty()) g_.versoes.push_back({a.id, original, std::move(a.bytes)});
    }
    std::string mudou(const uint8_t* p, uint32_t n) {
        if (n < 8) return "uma mudanca de buffer com tamanho errado";
        const uint32_t id = ler_em<uint32_t>(p), inicio = ler_em<uint32_t>(p, 4), quantos = n - 8;
        const auto achado = atuais_.find(id);
        if (achado == atuais_.end() || static_cast<uint64_t>(inicio) + quantos > achado->second.bytes.size()) {
            return "uma mudanca fora do buffer";
        }
        Atual& a = achado->second;
        const uint64_t fim = static_cast<uint64_t>(inicio) + quantos;
        const bool lida = std::any_of(a.usadas.begin(), a.usadas.end(), [&](const auto& f) { return f.first < fim && inicio < f.second; });
        if (lida) {
            // Um desenho anterior leu o que estava aqui: o conteúdo novo vai para outra versão.
            Atual nova = {++ultimo_id_, a.bytes, {}, true};
            fechar_versao(id, a);
            a = std::move(nova);
            mudaram_.push_back(id);
        }
        std::copy(p + 8, p + n, a.bytes.begin() + inicio);
        a.trocada = true;
        return "";
    }
    // Quem estava ligado num buffer que ganhou versão nova passa a ler dela.
    void trocar_versoes(std::vector<Pedido>& onde) {
        for (uint32_t id : mudaram_) {
            for (uint32_t i = 0; i < Ligacoes::kFluxos; ++i) {
                if (l_.fluxos[i].id == id) fluxo(i, onde, true);
            }
            if (l_.indices == id) indices(onde, true);
        }
        mudaram_.clear();
    }

    // Um pedido é repetido quando a placa já estava exatamente assim. É a conta que a versão 2.0 vai
    // fazer dentro do jogo.
    void marcar_repetidos() {
        std::map<uint64_t, std::vector<uint8_t>> tem;
        std::map<uint32_t, std::vector<uint8_t>> constantes;
        const auto passar = [&](std::vector<Pedido>& lista) {
            for (Pedido& q : lista) {
                const uint8_t* p = g_.numeros.data() + q.inicio;
                const auto u = [&](size_t i) { return ler_em<uint32_t>(p, i * 4); };
                uint64_t chave = static_cast<uint64_t>(q.tipo) << 32;
                switch (q.tipo) {
                    case POSICAO(SetVertexShaderConstantF): case POSICAO(SetVertexShaderConstantI): case POSICAO(SetVertexShaderConstantB):
                    case POSICAO(SetPixelShaderConstantF): case POSICAO(SetPixelShaderConstantI): case POSICAO(SetPixelShaderConstantB): {
                        const bool logica = q.tipo == POSICAO(SetVertexShaderConstantB) || q.tipo == POSICAO(SetPixelShaderConstantB);
                        const size_t cada = logica ? 4 : 16, de = u(0) * cada, n = u(1) * cada;
                        std::vector<uint8_t>& c = constantes[q.tipo];
                        // Um byte de sobra por constante diz se já sabemos o valor dela.
                        std::vector<uint8_t>& sei = tem[chave | 1];
                        if (c.size() < de + n) c.resize(de + n);
                        if (sei.size() < u(0) + static_cast<size_t>(u(1))) sei.resize(u(0) + static_cast<size_t>(u(1)));
                        const auto primeiro = sei.begin() + u(0);
                        q.repetido = std::all_of(primeiro, primeiro + u(1), [](uint8_t s) { return s != 0; }) &&
                                     std::memcmp(c.data() + de, p + 8, n) == 0;
                        std::copy(p + 8, p + 8 + n, c.begin() + static_cast<std::ptrdiff_t>(de));
                        std::fill(primeiro, primeiro + u(1), static_cast<uint8_t>(1));
                        continue;
                    }
                    case POSICAO(DrawPrimitiveUP): tem.erase(static_cast<uint64_t>(POSICAO(SetStreamSource)) << 32); continue;
                    case POSICAO(DrawIndexedPrimitiveUP):
                        tem.erase(static_cast<uint64_t>(POSICAO(SetStreamSource)) << 32);
                        tem.erase(static_cast<uint64_t>(POSICAO(SetIndices)) << 32);
                        continue;
                    default:
                        if (!chave_de(q.tipo, p, chave)) continue;  // desenhar e limpar nunca são à toa
                }
                std::vector<uint8_t> agora(p, p + q.tamanho);
                agora.push_back(static_cast<uint8_t>(q.tipo));  // SetFVF e SetVertexDeclaration dividem a chave
                std::vector<uint8_t>& antes = tem[chave];
                q.repetido = antes == agora;
                antes = std::move(agora);
                // Trocar o alvo principal, mesmo pelo mesmo, volta a área de desenho e o recorte para o tamanho dele.
                if (q.tipo == POSICAO(SetRenderTarget) && u(0) == 0) {
                    q.repetido = false;
                    tem.erase(static_cast<uint64_t>(POSICAO(SetViewport)) << 32);
                    tem.erase(static_cast<uint64_t>(POSICAO(SetScissorRect)) << 32);
                }
            }
        };
        passar(g_.ajustes);
        for (Pedido& q : g_.ajustes) q.repetido = false;
        passar(g_.quadro);
        for (Pedido& q : g_.quadro) q.repetido = q.repetido && !q.nosso;
    }

    Gravacao& g_;
    Ligacoes l_;
    std::map<uint32_t, Atual> atuais_;
    std::vector<uint32_t> mudaram_;
    uint32_t ultimo_id_ = kPrimeiraVersao;
};

}  // namespace

bool e_um_desenho(uint32_t tipo) { return std::find(std::begin(kDesenhos), std::end(kDesenhos), tipo) != std::end(kDesenhos); }

std::string ler_gravacao(std::FILE* f, Gravacao& g, const Receptor& quem) {
    char marca[8];
    uint32_t formato = 0;
    if (std::fread(marca, 1, 8, f) != 8 || std::memcmp(marca, kMarca, 8) != 0) return "nao e um quadro gravado pelo ARCSPOT";
    if (std::fread(&formato, 4, 1, f) != 1 || formato != kFormato) return "o quadro foi gravado por outra versao do ARCSPOT; grave de novo";
    Preparador preparar(g);
    std::vector<uint8_t> dados;
    bool comecou = false;
    for (Bloco b;;) {
        if (std::fread(&b, sizeof b, 1, f) != 1) return "a gravacao esta incompleta";
        if (b.tamanho > (1u << 30)) return "um bloco grande demais";
        // Cresce aos poucos: um tamanho estragado não pede um giga de uma vez.
        dados.clear();
        for (uint32_t falta = b.tamanho; falta;) {
            const uint32_t n = std::min(falta, 1u << 24);
            const size_t antes = dados.size();
            dados.resize(antes + n);
            if (std::fread(dados.data() + antes, 1, n, f) != n) return "a gravacao esta incompleta";
            falta -= n;
        }
        const uint8_t* p = dados.data();
        switch (b.tipo) {
            case kRecurso: {
                if (b.tamanho < sizeof(Recurso)) return "um recurso estragado";
                const Recurso r = ler_em<Recurso>(p);
                const bool pontos = r.classe >= kTextura && r.classe <= kTela && r.classe != kVertices && r.classe != kIndices;
                if (r.id != g.recursos.size() + 1 || r.id >= kPrimeiraVersao || r.classe < kTextura || r.classe > kShaderP || r.niveis > 16 ||
                    (pontos && (!r.largura || !r.altura || r.largura > 16384 || r.altura > 16384 || r.fatias > 4096))) {
                    return "um recurso estragado";
                }
                g.recursos.push_back(r);
                if (quem.recurso) quem.recurso(r, p + sizeof r, b.tamanho - sizeof r);
                break;
            }
            case kConteudo: {
                if (b.tamanho < sizeof(Conteudo)) return "um conteudo estragado";
                const Conteudo c = ler_em<Conteudo>(p);
                const Recurso* r = g.recurso(c.id);
                if (!r || c.nivel >= std::max(1u, r->niveis) || c.face >= (r->classe == kCubo ? 6u : std::max(1u, r->fatias)) ||
                    b.tamanho != sizeof c + static_cast<uint64_t>(c.linhas) * c.por_linha) {
                    return "um conteudo estragado";
                }
                const bool de_buffer = r->classe == kVertices || r->classe == kIndices;
                if (de_buffer ? c.linhas != 1 || c.por_linha != r->largura
                              : c.linhas != linhas(r->formato, no_nivel(r->altura, c.nivel)) ||
                                    c.por_linha != bytes_por_linha(r->formato, no_nivel(r->largura, c.nivel))) {
                    return "um conteudo com tamanho errado";
                }
                if (preparar.dinamico(c.id)) preparar.guardar(c.id, p + sizeof c, c.por_linha);
                if (quem.conteudo) quem.conteudo(c, p + sizeof c);
                break;
            }
            case kComeco: comecou = true; break;
            case kImagem: {
                if (b.tamanho < 16) return "a imagem esta estragada";
                ImagemGravada& i = g.imagem;
                i.largura = ler_em<uint32_t>(p);
                i.altura = ler_em<uint32_t>(p, 4);
                i.formato = ler_em<uint32_t>(p, 8);
                i.por_linha = ler_em<uint32_t>(p, 12);
                if (i.largura > 16384 || i.por_linha != bytes_por_linha(i.formato, i.largura) ||
                    b.tamanho != 16 + static_cast<uint64_t>(i.por_linha) * i.altura) {
                    return "a imagem esta estragada";
                }
                i.bytes.assign(p + 16, p + b.tamanho);
                break;
            }
            case kTexto: {
                std::istringstream t(std::string(dados.begin(), dados.end()));
                for (std::string linha; std::getline(t, linha);) {
                    const size_t igual = linha.find('=');
                    if (igual == std::string::npos) continue;
                    if (linha.compare(0, igual, "aviso") == 0) g.avisos.push_back(linha.substr(igual + 1));
                    else g.textos[linha.substr(0, igual)] = linha.substr(igual + 1);
                }
                break;
            }
            case kFim: preparar.terminar(); return comecou ? "" : "a gravacao esta incompleta";
            default: {
                const std::string erro = preparar.pedido(b.tipo, p, b.tamanho, comecou ? g.quadro : g.ajustes);
                if (!erro.empty()) return erro;
            }
        }
    }
}

std::string nome_do_formato(uint32_t f) {
    switch (f) {
        case 21: return "A8R8G8B8";
        case 22: return "X8R8G8B8";
        case 35: return "A2R10G10B10";
        case 36: return "A16B16G16R16";
        case 111: return "R16F";
        case 112: return "G16R16F";
        case 113: return "A16B16G16R16F";
        case 114: return "R32F";
        case 115: return "G32R32F";
        case 116: return "A32B32G32R32F";
        default: break;
    }
    std::string s;
    for (int i = 0; i < 4; ++i) {
        const char c = static_cast<char>(f >> (i * 8));
        if (c < 32 || c > 126) return "formato " + std::to_string(f);
        s += c;
    }
    return s;
}

std::map<uint32_t, Contagem> contar(const Gravacao& g) {
    std::map<uint32_t, Contagem> c;
    for (const Pedido& q : g.quadro) {
        if (q.nosso) continue;
        ++c[q.tipo].vezes;
        c[q.tipo].repetidos += q.repetido;
    }
    return c;
}

std::vector<EtapaGravada> etapas(const Gravacao& g) {
    std::vector<EtapaGravada> lista;
    const auto alvo = [&](const Pedido& q, EtapaGravada& e) {
        const uint8_t* p = g.numeros.data() + q.inicio;
        const Recurso* r = q.tipo == POSICAO(SetRenderTarget) && ler_em<uint32_t>(p) == 0 ? g.recurso(ler_em<uint32_t>(p, 4)) : nullptr;
        if (!r) return false;
        const uint32_t nivel = ler_em<uint32_t>(p, 12);
        e.largura = no_nivel(r->largura, nivel);
        e.altura = no_nivel(r->altura, nivel);
        e.formato = r->formato;
        return true;
    };
    EtapaGravada atual;
    for (const Pedido& q : g.ajustes) alvo(q, atual);
    for (size_t i = 0; i < g.quadro.size(); ++i) {
        const Pedido& q = g.quadro[i];
        EtapaGravada nova;
        if (alvo(q, nova)) {
            if (atual.pedidos) lista.push_back(atual);
            atual = nova;
            atual.inicio = i;
        }
        atual.fim = i + 1;
        if (q.nosso) continue;
        ++atual.pedidos;
        atual.repetidos += q.repetido;
        atual.desenhos += e_um_desenho(q.tipo);
    }
    if (atual.pedidos) lista.push_back(atual);
    return lista;
}

std::vector<Corte> cortes(const Gravacao& g) {
    constexpr uint32_t kMuitos = 100;
    constexpr size_t kNoMaximo = 8;
    const std::vector<EtapaGravada> e = etapas(g);
    const uint64_t tela = static_cast<uint64_t>(g.imagem.largura) * g.imagem.altura;
    std::vector<Corte> um_por_um, juntas;
    Corte todas{"todas acima", {}, 0};
    for (size_t i = 0; i < e.size() && um_por_um.size() < kNoMaximo; ++i) {
        if (e[i].desenhos < kMuitos || static_cast<uint64_t>(e[i].largura) * e[i].altura * 4 > tela) continue;
        const std::string alvo = std::to_string(e[i].largura) + "x" + std::to_string(e[i].altura) + " " + nome_do_formato(e[i].formato);
        um_por_um.push_back({"etapa " + std::to_string(i + 1) + ", " + alvo, {i}, e[i].desenhos});
        const std::string nome = "todas as de " + alvo;
        auto grupo = std::find_if(juntas.begin(), juntas.end(), [&](const Corte& c) { return c.nome == nome; });
        if (grupo == juntas.end()) grupo = juntas.insert(juntas.end(), Corte{nome, {}, 0});
        for (Corte* c : {&*grupo, &todas}) {
            c->quais.push_back(i);
            c->desenhos += e[i].desenhos;
        }
    }
    std::vector<Corte> lista = um_por_um;
    for (const Corte& c : juntas) {
        if (c.quais.size() > 1) lista.push_back(c);
    }
    if (juntas.size() > 1) lista.push_back(todas);
    return lista;
}

std::vector<uint8_t> o_que_pular(const Gravacao& g, const Corte& c) {
    std::vector<uint8_t> pular(g.quadro.size());
    const std::vector<EtapaGravada> e = etapas(g);
    for (size_t n : c.quais) {
        for (size_t i = e[n].inicio; i < e[n].fim; ++i) pular[i] = e_um_desenho(g.quadro[i].tipo);
    }
    // Um ajuste que outro substitui antes de alguém usar não serviu para nada.
    std::map<uint64_t, size_t> esperando;             // quem pôs cada ajuste, ainda sem uso
    std::map<size_t, uint32_t> constantes_vivas;      // de um pedido de constantes, quantas ainda valem
    for (size_t i = 0; i < g.quadro.size(); ++i) {
        if (pular[i]) continue;
        const Pedido& q = g.quadro[i];
        const uint8_t* p = g.numeros.data() + q.inicio;
        uint64_t chave = static_cast<uint64_t>(q.tipo) << 32;
        if (e_de_constantes(q.tipo)) {
            const uint32_t de = ler_em<uint32_t>(p), n = ler_em<uint32_t>(p, 4);
            for (uint32_t k = de; k < de + n; ++k) {
                const auto [quem, novo] = esperando.try_emplace(chave | k, i);
                if (!novo) {
                    if (--constantes_vivas[quem->second] == 0) pular[quem->second] = 1;
                    quem->second = i;
                }
            }
            constantes_vivas[i] = n;
        } else if (q.tipo != POSICAO(SetRenderTarget) && q.tipo != POSICAO(SetDepthStencilSurface) && chave_de(q.tipo, p, chave)) {
            const auto [quem, novo] = esperando.try_emplace(chave, i);
            if (!novo) {
                pular[quem->second] = 1;
                quem->second = i;
            }
        } else if (e_um_desenho(q.tipo) || q.tipo == POSICAO(Clear)) {
            esperando.clear();
            constantes_vivas.clear();
        }
    }
    return pular;
}

}  // namespace quadro_gravado
}  // namespace arc
