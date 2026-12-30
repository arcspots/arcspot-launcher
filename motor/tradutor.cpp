#include "tradutor.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "spirv.h"

namespace arc {

using namespace spv;

namespace {

enum Registrador : uint32_t {
    rTemporario = 0, rEntrada = 1, rAjuste = 2, rEndereco = 3, rSaida = 6, rInteiro = 7, rCor = 8, rProfundidade = 9, rTextura = 10,
    rSimOuNao = 14, rOutros = 17
};
enum Instrucao : uint32_t {
    iNada = 0, iMov, iAdd, iSub, iMad, iMul, iRcp, iRsq, iDp3, iDp4, iMin, iMax, iSlt, iSge, iExp, iLog, iLrp = 18, iFrc = 19, iDcl = 31,
    iPow = 32, iAbs = 35, iNrm = 36, iSinCos = 37, iRep = 38, iEndRep = 39, iIf = 40, iIfc = 41, iElse = 42, iEndIf = 43, iSair = 44, iSairSe = 45, iMova = 46,
    iDefB = 47, iDefI = 48, iTexKill = 65, iTex = 66, iDef = 81, iCmp = 88, iDp2Add = 90, iDsx = 91, iDsy = 92, iTexLdd = 93,
    iTexLdl = 95, iComentario = 0xFFFE, iFim = 0xFFFF
};
constexpr float kMaior = 3.402823466e+38f;

uint32_t tipo_de(uint32_t p) { return (p >> 28 & 7) | (p >> 8 & 0x18); }
uint32_t numero_de(uint32_t p) { return p & 0x7FF; }
bool por_endereco(uint32_t p) { return p >> 13 & 1; }
uint32_t mascara_de(uint32_t p) { return p >> 16 & 0xF; }
uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}
std::string com_numero(const char* t, uint32_t n) { return std::string(t) + " " + std::to_string(n); }

// Passa por cada instrução do código. Falso se ele acaba antes do fim.
template <class F>
bool andar(const std::vector<uint32_t>& c, F f) {
    for (size_t i = 1; i < c.size();) {
        const uint32_t p = c[i], qual = p & 0xFFFF;
        if (qual == iFim) return true;
        const size_t n = qual == iComentario ? p >> 16 & 0x7FFF : p >> 24 & 0xF;
        if (i + n >= c.size()) return false;
        if (qual != iComentario && !f(p, &c[i + 1], n)) return true;
        i += 1 + n;
    }
    return false;
}

struct Forma {
    uint32_t lidos;  // quantos registradores ela lê
    bool escreve;
};
bool forma_de(uint32_t qual, Forma& f) {
    switch (qual) {
        case iMov: case iRcp: case iRsq: case iExp: case iLog: case iFrc: case iAbs: case iNrm: case iSinCos: case iMova: case iDsx: case iDsy:
            f = {1, true}; return true;
        case iAdd: case iSub: case iMul: case iDp3: case iDp4: case iMin: case iMax: case iSlt: case iSge: case iPow: case iTex: case iTexLdl:
            f = {2, true}; return true;
        case iMad: case iLrp: case iCmp: case iDp2Add: f = {3, true}; return true;
        case iTexLdd: f = {4, true}; return true;
        case iRep: case iIf: case iTexKill: f = {1, false}; return true;
        case iIfc: case iSairSe: f = {2, false}; return true;
        case iNada: case iSair: case iElse: case iEndIf: case iEndRep: f = {0, false}; return true;
        default: return false;
    }
}

}  // namespace

std::string examinar(const uint32_t* codigo, size_t palavras, Shader& s) {
    s = Shader();
    if (palavras < 2 || (codigo[0] != 0xFFFE0300 && codigo[0] != 0xFFFF0300)) return "so o modelo 3 de shader e conhecido";
    s.dos_pontos = codigo[0] == 0xFFFF0300;
    s.codigo.assign(codigo, codigo + palavras);
    std::string erro;
    std::array<bool, kAjustesDosVertices> lidos = {};
    const bool inteiro = andar(s.codigo, [&](uint32_t p, const uint32_t* a, size_t n) {
        const uint32_t qual = p & 0xFFFF;
        if (p >> 28 & 1) erro = "uma instrucao com predicado";
        if (qual == iDcl) {
            if (n != 2) return erro = "uma declaracao estragada", false;
            const uint32_t tipo = tipo_de(a[1]), r = numero_de(a[1]), uso = a[0] & 0x1F, numero = a[0] >> 16 & 0xF;
            if (tipo == rTextura) {
                const uint32_t forma = a[0] >> 27 & 0xF;
                if (forma < 2 || forma > 4) erro = "uma textura de forma desconhecida";
                else if (r >= (s.dos_pontos ? 16u : 4u)) erro = "um lugar de textura desconhecido";
                else s.texturas |= 1u << r, s.formas[r] = static_cast<uint8_t>(forma);
            } else if (tipo == rEntrada || tipo == rSaida) {
                if (r >= (tipo == rSaida ? 12u : s.dos_pontos ? 10u : 16u)) return erro = "um registrador que nao existe", false;
                const bool posicao = tipo == rSaida && uso == 0 && numero == 0;
                const uint32_t lugar = lugar_entre(uso, numero);
                if ((s.dos_pontos || (tipo == rSaida && !posicao)) && lugar == kSemLugar) return erro = com_numero("uma ligacao de uso", uso), false;
                if (s.dos_pontos) s.le |= 1u << lugar;
                (tipo == rEntrada ? s.entradas : s.saidas).push_back({r, uso, numero});
            } else if (tipo != rOutros) {
                erro = com_numero("uma declaracao do tipo", tipo);
            }
            return erro.empty();
        }
        if (qual == iDef || qual == iDefI) {
            if (n != 5 || numero_de(a[0]) >= (s.dos_pontos ? kAjustesDosPontos : kAjustesDosVertices)) return erro = "um ajuste fixo estragado", false;
            if (qual == iDefI) {
                s.inteiros.push_back({numero_de(a[0]), a[1], a[2], a[3], a[4]});
            } else {
                Shader::Fixo f = {numero_de(a[0]), {}};
                std::memcpy(f.v.data(), a + 1, 16);
                s.fixos.push_back(f);
            }
            return true;
        }
        Forma f = {};
        if (!forma_de(qual, f)) return erro = com_numero("a instrucao", qual), false;
        size_t i = 0;
        if (f.escreve) {
            if (!n) return erro = "uma instrucao cortada", false;
            const uint32_t tipo = tipo_de(a[0]), r = numero_de(a[0]);
            const bool vale = (tipo == rTemporario && r < 32) || (tipo == rSaida && r < 12 && !s.dos_pontos) || (tipo == rCor && r < 4 && s.dos_pontos) ||
                              (tipo == rProfundidade && s.dos_pontos) || (tipo == rEndereco && r == 0 && !s.dos_pontos);
            if (!vale || por_endereco(a[0]) || (a[0] >> 24 & 0xF)) return erro = com_numero("uma escrita do tipo", tipo), false;
            if (tipo == rCor) s.cores |= 1u << r;
            if (tipo == rProfundidade) s.escreve_profundidade = true;
            i = 1;
        }
        for (uint32_t k = 0; k < f.lidos; ++k, ++i) {
            if (i >= n) return erro = "uma instrucao cortada", false;
            const uint32_t tipo = tipo_de(a[i]), r = numero_de(a[i]);
            const uint32_t limite = tipo == rTemporario ? 32 : tipo == rEntrada || tipo == rInteiro || tipo == rSimOuNao || tipo == rTextura ? 16 :
                                    tipo == rAjuste ? (s.dos_pontos ? kAjustesDosPontos : kAjustesDosVertices) : tipo == rOutros ? 2 : 0;
            if (r >= limite) return erro = com_numero("uma leitura do tipo", tipo), false;
            if (tipo == rAjuste) s.ajustes = std::max(s.ajustes, r + 1), lidos[r] = true;
            if (por_endereco(a[i])) {
                if (tipo != rAjuste || s.dos_pontos || ++i >= n || tipo_de(a[i]) != rEndereco) return erro = "um endereco relativo", false;
                s.por_endereco = true;
            }
        }
        if (i != n) erro = "uma instrucao com numeros sobrando";
        return erro.empty();
    });
    if (erro.empty() && !inteiro) erro = "um shader cortado";
    if (s.por_endereco) s.ajustes = kAjustesDosVertices;
    s.lidos.clear();
    for (uint32_t r = 0; r < s.ajustes; ++r) {
        const bool fixo = std::any_of(s.fixos.begin(), s.fixos.end(), [&](const Shader::Fixo& f) { return f.qual == r; });
        if (s.por_endereco || (lidos[r] && !fixo)) s.lidos.push_back(r);
    }
    return erro;
}

namespace {

class Tradutor {
public:
    Tradutor(const Shader& s, const Jeito& j) : s_(s), j_(j) {}

    std::string rodar(std::vector<uint32_t>& spirv) {
        preparar();
        andar(s_.codigo, [&](uint32_t p, const uint32_t* a, size_t) {
            instrucao(p, a);
            return erro_.empty();
        });
        if (erro_.empty() && !blocos_.empty()) erro_ = "um bloco que nao fecha";
        if (!erro_.empty()) return erro_;
        s_.dos_pontos ? terminar_pontos() : terminar_vertices();
        por(m_.codigo, kReturn, {});
        por(m_.codigo, kFunctionEnd, {});

        por(m_.capacidades, kCapability, {1});  // Shader
        if (j_.planos && !s_.dos_pontos) por(m_.capacidades, kCapability, {32});
        if (descarta_) {
            por(m_.capacidades, kCapability, {5379});
            por(m_.extensoes, kExtension, {}, texto("SPV_EXT_demote_to_helper_invocation"));
        }
        Palavras e = {s_.dos_pontos ? 4u : 0u, principal_};
        const Palavras nome = texto("main");
        e.insert(e.end(), nome.begin(), nome.end());
        e.insert(e.end(), interface_.begin(), interface_.end());
        por(m_.entrada, kEntryPoint, {}, e);
        if (s_.dos_pontos) {
            por(m_.entrada, kExecutionMode, {principal_, 7});  // a origem em cima, à esquerda
            if (s_.escreve_profundidade) por(m_.entrada, kExecutionMode, {principal_, 12});
        }
        // As variáveis de uma função vêm todas no começo dela.
        m_.codigo.insert(m_.codigo.begin() + static_cast<std::ptrdiff_t>(locais_em_), locais_.begin(), locais_.end());
        spirv = m_.juntar();
        return "";
    }

private:
    struct Bloco {
        bool repete;
        uint32_t senao, fim;  // no "se"
        uint32_t cabeca, volta, conta;
        bool tem_senao;
    };

    // ------------------------------------------------------------ o que existe antes da primeira instrução

    void preparar() {
        nada_ = m_.tipo(kTypeVoid, {});
        logico_ = m_.tipo(kTypeBool, {});
        logico4_ = m_.tipo(kTypeVector, {logico_, 4});
        real_ = m_.tipo(kTypeFloat, {32});
        inteiro_ = m_.tipo(kTypeInt, {32, 1});
        v2_ = m_.tipo(kTypeVector, {real_, 2});
        v3_ = m_.tipo(kTypeVector, {real_, 3});
        v4_ = m_.tipo(kTypeVector, {real_, 4});
        zero4_ = quatro(0);
        const uint32_t natural = m_.tipo(kTypeInt, {32, 0});

        const uint32_t nossos = s_.dos_pontos ? kNossosDosPontos : kNossosDosVertices;
        const uint32_t todos = nossos + (s_.dos_pontos ? kAjustesDosPontos : kAjustesDosVertices);
        const uint32_t lista = m_.tipo(kTypeArray, {v4_, m_.constante(natural, {todos})});
        const uint32_t bloco = m_.tipo(kTypeStruct, {lista});
        m_.decorar(lista, kArrayStride, {16});
        m_.decorar(bloco, kBlock);
        por(m_.decoracoes, kMemberDecorate, {bloco, 0, kOffset, 0});
        ajustes_ = m_.global(m_.tipo(kTypePointer, {kUniform, bloco}), kUniform);
        m_.decorar(ajustes_, kDescriptorSet, {0});
        m_.decorar(ajustes_, kBinding, {s_.dos_pontos ? 1u : 0u});

        for (uint32_t i = 0; i < 16; ++i) {
            if (!(s_.texturas >> i & 1)) continue;
            texturas_[i] = m_.global(m_.tipo(kTypePointer, {kUniformConstant, amostravel(i)}), kUniformConstant);
            m_.decorar(texturas_[i], kDescriptorSet, {1});
            m_.decorar(texturas_[i], kBinding, {s_.dos_pontos ? i : 16 + i});
        }
        for (const auto& e : s_.entradas) {
            entradas_[e.registrador] = ligar(kInput, v4_);
            m_.decorar(entradas_[e.registrador], kLocation, {s_.dos_pontos ? lugar_entre(e.uso, e.numero) : e.registrador});
        }

        principal_ = m_.novo();
        const uint32_t funcao = m_.tipo(kTypeFunction, {nada_});
        por(m_.codigo, kFunction, {nada_, principal_, 0, funcao});
        por(m_.codigo, kLabel, {m_.novo()});
        locais_em_ = m_.codigo.size();
        if (!s_.dos_pontos) endereco_ = local(m_.tipo(kTypeVector, {inteiro_, 4}), kSemId);
    }

    static constexpr uint32_t kSemId = 0;

    uint32_t amostravel(uint32_t t) {
        constexpr uint32_t dimensao[] = {1, 3, 2};  // no SPIR-V: 1 é plana, 3 é cubo e 2 é volume
        return m_.tipo(kTypeSampledImage, {m_.tipo(kTypeImage, {real_, dimensao[s_.formas[t] - 2], 0, 0, 0, 1, 0})});
    }

    uint32_t ligar(Lugar lugar, uint32_t tipo) {
        const uint32_t v = m_.global(m_.tipo(kTypePointer, {lugar, tipo}), lugar);
        interface_.push_back(v);
        return v;
    }
    uint32_t local(uint32_t tipo, uint32_t comeca) {
        const uint32_t v = m_.novo(), ponteiro = m_.tipo(kTypePointer, {kFunctionLocal, tipo});
        if (comeca) por(locais_, kVariable, {ponteiro, v, kFunctionLocal, comeca});
        else por(locais_, kVariable, {ponteiro, v, kFunctionLocal});
        return v;
    }
    uint32_t um(float f) { return m_.constante(real_, {bits(f)}); }
    uint32_t quatro(float f) {
        const uint32_t x = um(f);
        return m_.constante(v4_, {x, x, x, x});
    }

    // ------------------------------------------------------------ contas

    // As contas seguem as do DXVK, que é por onde o jogo passa hoje: onde a placa daria infinito (1/0, raiz de
    // zero, potência enorme), sai o maior número que existe, e assim zero vezes ele continua zero.
    uint32_t vezes(uint32_t a, uint32_t b) { return m_.fazer(kFMul, v4_, {a, b}); }
    uint32_t mais(uint32_t a, uint32_t b) { return m_.fazer(kFAdd, v4_, {a, b}); }
    uint32_t ate_o_maior(uint32_t v) { return m_.matematica(kNMin, v4_, {v, quatro(kMaior)}); }
    uint32_t parte(uint32_t v, uint32_t i) { return m_.fazer(kCompositeExtract, real_, {v, i}); }
    uint32_t espalhar(uint32_t x) { return m_.fazer(kCompositeConstruct, v4_, {x, x, x, x}); }
    uint32_t somar_partes(uint32_t v, int quantas) {
        uint32_t s = parte(v, 0);
        for (uint32_t i = 1; i < static_cast<uint32_t>(quantas); ++i) s = m_.fazer(kFAdd, real_, {s, parte(v, i)});
        return s;
    }
    uint32_t escalar(uint32_t a, uint32_t b, int quantas) { return somar_partes(vezes(a, b), quantas); }
    uint32_t inverso_da_raiz(uint32_t x) {
        return m_.matematica(kNMin, real_, {m_.matematica(kInverseSqrt, real_, {m_.matematica(kFAbs, real_, {x})}), um(kMaior)});
    }

    // ------------------------------------------------------------ ler e escrever registradores

    uint32_t& temporario(uint32_t r) {
        if (!temporarios_[r]) temporarios_[r] = local(v4_, zero4_);
        return temporarios_[r];
    }
    uint32_t lugar_no_bloco(uint32_t r) const {
        return static_cast<uint32_t>(std::lower_bound(s_.lidos.begin(), s_.lidos.end(), r) - s_.lidos.begin());
    }
    uint32_t do_bloco(uint32_t indice) {
        const uint32_t p = m_.fazer(kAccessChain, m_.tipo(kTypePointer, {kUniform, v4_}), {ajustes_, m_.constante(inteiro_, {0}), indice});
        return m_.fazer(kLoad, v4_, {p});
    }

    // `a` avança para o próximo registrador.
    uint32_t ler(const uint32_t*& a) {
        const uint32_t p = *a++, tipo = tipo_de(p), r = numero_de(p), nossos = s_.dos_pontos ? kNossosDosPontos : kNossosDosVertices;
        uint32_t v = 0;
        const Shader::Fixo* fixo = nullptr;
        switch (tipo) {
            case rTemporario: v = m_.fazer(kLoad, v4_, {temporario(r)}); break;
            case rEntrada: v = entradas_[r] ? m_.fazer(kLoad, v4_, {entradas_[r]}) : zero4_; break;
            case rAjuste:
                if (por_endereco(p)) {
                    const uint32_t e = *a++, qual = e >> 16 & 3;
                    const uint32_t todo = m_.fazer(kLoad, m_.tipo(kTypeVector, {inteiro_, 4}), {endereco_});
                    const uint32_t soma = m_.fazer(kIAdd, inteiro_, {m_.fazer(kCompositeExtract, inteiro_, {todo, qual}), m_.constante(inteiro_, {nossos + r})});
                    v = do_bloco(m_.matematica(kSClamp, inteiro_, {soma, m_.constante(inteiro_, {nossos}), m_.constante(inteiro_, {nossos + kAjustesDosVertices - 1})}));
                } else {
                    for (const auto& f : s_.fixos) {
                        if (f.qual == r) fixo = &f;
                    }
                    v = fixo ? m_.constante(v4_, {um(fixo->v[0]), um(fixo->v[1]), um(fixo->v[2]), um(fixo->v[3])}) : do_bloco(m_.constante(inteiro_, {nossos + lugar_no_bloco(r)}));
                }
                break;
            case rOutros: v = r == 0 ? posicao_na_tela() : de_frente(); break;
            default: erro_ = com_numero("uma leitura do tipo", tipo); return zero4_;
        }
        const uint32_t troca = p >> 16 & 0xFF;
        if (troca != 0xE4) v = m_.fazer(kVectorShuffle, v4_, {v, v, troca & 3, troca >> 2 & 3, troca >> 4 & 3, troca >> 6 & 3});
        const uint32_t sinal = p >> 24 & 0xF;
        if (sinal == 11 || sinal == 12) v = m_.matematica(kFAbs, v4_, {v});
        if (sinal == 1 || sinal == 12) v = m_.fazer(kFNegate, v4_, {v});
        if (sinal != 0 && sinal != 1 && sinal != 11 && sinal != 12) erro_ = com_numero("um sinal", sinal);
        return v;
    }

    uint32_t posicao_na_tela() {
        if (!na_tela_) {
            na_tela_ = ligar(kInput, v4_);
            m_.decorar(na_tela_, kBuiltIn, {kFragCoord});
        }
        const uint32_t meio = um(0.5f), nada = um(0);  // no Direct3D 9 o centro do ponto é um número inteiro
        return m_.fazer(kFSub, v4_, {m_.fazer(kLoad, v4_, {na_tela_}), m_.constante(v4_, {meio, meio, nada, nada})});
    }
    uint32_t de_frente() {
        if (!frente_) {
            frente_ = ligar(kInput, logico_);
            m_.decorar(frente_, kBuiltIn, {kFrontFacing});
        }
        return espalhar(m_.fazer(kSelect, real_, {m_.fazer(kLoad, logico_, {frente_}), um(1), um(-1)}));
    }

    uint32_t variavel_de(uint32_t p) {
        const uint32_t r = numero_de(p);
        uint32_t* v = nullptr;
        switch (tipo_de(p)) {
            case rTemporario: return temporario(r);
            case rSaida: v = &saidas_[r]; break;
            case rCor: v = &cores_[r]; break;
            case rProfundidade: v = &profundidade_; break;
            default: erro_ = com_numero("uma escrita do tipo", tipo_de(p)); return temporario(0);
        }
        if (!*v) *v = local(v4_, zero4_);
        return *v;
    }
    void escrever(uint32_t p, uint32_t v) {
        if (p >> 20 & 1) v = m_.matematica(kNClamp, v4_, {v, zero4_, quatro(1)});
        const uint32_t onde = variavel_de(p), m = mascara_de(p);
        if (m != 0xF) {
            const uint32_t antes = m_.fazer(kLoad, v4_, {onde});
            v = m_.fazer(kVectorShuffle, v4_, {antes, v, m & 1 ? 4u : 0u, m & 2 ? 5u : 1u, m & 4 ? 6u : 2u, m & 8 ? 7u : 3u});
        }
        por(m_.codigo, kStore, {onde, v});
    }

    // ------------------------------------------------------------ uma instrução

    void instrucao(uint32_t p, const uint32_t* a) {
        const uint32_t qual = p & 0xFFFF, controle = p >> 16 & 0xFF;
        if (qual == iNada || qual == iDcl || qual == iDef || qual == iDefI) return;
        if (qual == iIf || qual == iIfc || qual == iElse || qual == iEndIf || qual == iRep || qual == iEndRep || qual == iSair || qual == iSairSe) return bloco(qual, controle, a);
        if (qual == iTexKill) {
            const uint32_t m = mascara_de(a[0]), v = m_.fazer(kLoad, v4_, {variavel_ou_entrada(a[0])});
            const uint32_t nunca = zero4_;  // as partes fora da máscara não contam
            const uint32_t so = m == 0xF ? v : m_.fazer(kVectorShuffle, v4_, {v, nunca, m & 1 ? 0u : 4u, m & 2 ? 1u : 5u, m & 4 ? 2u : 6u, m & 8 ? 3u : 7u});
            return descartar_se(m_.fazer(kAny, logico_, {m_.fazer(kFLess, logico4_, {so, zero4_})}));
        }
        const uint32_t para = *a++, m = mascara_de(para);
        if (qual == iMova) {
            const uint32_t v4i = m_.tipo(kTypeVector, {inteiro_, 4});
            uint32_t v = m_.fazer(kConvertFToS, v4i, {m_.matematica(kRoundEven, v4_, {ler(a)})});
            if (m != 0xF) {
                const uint32_t antes = m_.fazer(kLoad, v4i, {endereco_});
                v = m_.fazer(kVectorShuffle, v4i, {antes, v, m & 1 ? 4u : 0u, m & 2 ? 5u : 1u, m & 4 ? 6u : 2u, m & 8 ? 7u : 3u});
            }
            por(m_.codigo, kStore, {endereco_, v});
            return;
        }
        const auto escolher = [&](Op op, uint32_t x, uint32_t y, uint32_t sim, uint32_t nao) {
            return m_.fazer(kSelect, v4_, {m_.fazer(op, logico4_, {x, y}), sim, nao});
        };
        uint32_t r = 0;
        switch (qual) {
            case iMov: r = ler(a); break;
            case iAdd: { const uint32_t x = ler(a), y = ler(a); r = mais(x, y); break; }
            case iSub: { const uint32_t x = ler(a), y = ler(a); r = m_.fazer(kFSub, v4_, {x, y}); break; }
            case iMul: { const uint32_t x = ler(a), y = ler(a); r = vezes(x, y); break; }
            case iMad: { const uint32_t x = ler(a), y = ler(a), z = ler(a); r = mais(vezes(x, y), z); break; }
            case iRcp: r = ate_o_maior(m_.fazer(kFDiv, v4_, {quatro(1), ler(a)})); break;
            case iRsq: r = espalhar(inverso_da_raiz(parte(ler(a), 0))); break;
            case iDp3: { const uint32_t x = ler(a), y = ler(a); r = espalhar(escalar(x, y, 3)); break; }
            case iDp4: { const uint32_t x = ler(a), y = ler(a); r = espalhar(escalar(x, y, 4)); break; }
            case iDp2Add: { const uint32_t x = ler(a), y = ler(a), z = ler(a); r = espalhar(m_.fazer(kFAdd, real_, {escalar(x, y, 2), parte(z, 0)})); break; }
            case iMin: { const uint32_t x = ler(a), y = ler(a); r = m_.matematica(kNMin, v4_, {x, y}); break; }
            case iMax: { const uint32_t x = ler(a), y = ler(a); r = m_.matematica(kNMax, v4_, {x, y}); break; }
            case iSlt: { const uint32_t x = ler(a), y = ler(a); r = escolher(kFLess, x, y, quatro(1), zero4_); break; }
            case iSge: { const uint32_t x = ler(a), y = ler(a); r = escolher(kFGreaterEqual, x, y, quatro(1), zero4_); break; }
            case iExp: r = ate_o_maior(m_.matematica(kExp2, v4_, {ler(a)})); break;
            case iLog: r = m_.matematica(kNMax, v4_, {m_.matematica(kLog2, v4_, {m_.matematica(kFAbs, v4_, {ler(a)})}), quatro(-kMaior)}); break;
            case iLrp: {
                const uint32_t t = ler(a), x = ler(a), y = ler(a);
                r = mais(vezes(t, m_.fazer(kFSub, v4_, {x, y})), y);
                break;
            }
            case iFrc: r = m_.matematica(kFract, v4_, {ler(a)}); break;
            case iAbs: r = m_.matematica(kFAbs, v4_, {ler(a)}); break;
            case iPow: {
                const uint32_t x = ler(a), y = ler(a);
                const uint32_t elevado = m_.matematica(kPow, v4_, {m_.matematica(kFAbs, v4_, {x}), y});
                r = m_.fazer(kSelect, v4_, {m_.fazer(kFEqual, logico4_, {y, zero4_}), quatro(1), elevado});
                break;
            }
            case iNrm: {
                const uint32_t x = ler(a);
                r = vezes(x, espalhar(inverso_da_raiz(escalar(x, x, 3))));
                break;
            }
            case iSinCos: {
                const uint32_t x = parte(ler(a), 0), nada = um(0);
                r = m_.fazer(kCompositeConstruct, v4_, {m_.matematica(kCos, real_, {x}), m_.matematica(kSin, real_, {x}), nada, nada});
                break;
            }
            case iCmp: { const uint32_t x = ler(a), y = ler(a), z = ler(a); r = escolher(kFGreaterEqual, x, zero4_, y, z); break; }
            case iDsx: r = m_.fazer(kDPdx, v4_, {ler(a)}); break;
            case iDsy: r = m_.fazer(kDPdy, v4_, {ler(a)}); break;
            case iTex: case iTexLdl: case iTexLdd: r = textura(qual, controle, a); break;
            default: erro_ = com_numero("a instrucao", qual); return;
        }
        if (erro_.empty()) escrever(para, r);
    }

    uint32_t variavel_ou_entrada(uint32_t p) { return tipo_de(p) == rEntrada && entradas_[numero_de(p)] ? entradas_[numero_de(p)] : variavel_de(p); }

    uint32_t textura(uint32_t qual, uint32_t controle, const uint32_t* a) {
        const uint32_t onde = ler(a), p = *a++;
        const uint32_t t = numero_de(p);
        if (tipo_de(p) != rTextura || !texturas_[t]) return erro_ = "uma textura sem declaracao", zero4_;
        const bool plana = s_.formas[t] == 2;
        const auto cortar = [&](uint32_t v) {
            return plana ? m_.fazer(kVectorShuffle, v2_, {v, v, 0, 1}) : m_.fazer(kVectorShuffle, v3_, {v, v, 0, 1, 2});
        };
        uint32_t ponto = cortar(onde), cor = 0;
        const uint32_t imagem = m_.fazer(kLoad, amostravel(t), {texturas_[t]});
        if (qual == iTexLdl) {
            cor = m_.fazer(kSampleExplicit, v4_, {imagem, ponto, 2, parte(onde, 3)});
        } else if (qual == iTexLdd) {
            const uint32_t x = cortar(ler(a)), y = cortar(ler(a));
            cor = m_.fazer(kSampleExplicit, v4_, {imagem, ponto, 4, x, y});
        } else if (!s_.dos_pontos || controle > 2) {
            return erro_ = "um jeito desconhecido de ler textura", zero4_;
        } else {
            if (controle == 1) ponto = cortar(m_.fazer(kFDiv, v4_, {onde, m_.fazer(kVectorShuffle, v4_, {onde, onde, 3, 3, 3, 3})}));
            cor = controle == 2 ? m_.fazer(kSampleImplicit, v4_, {imagem, ponto, 1, parte(onde, 3)}) : m_.fazer(kSampleImplicit, v4_, {imagem, ponto});
        }
        const uint32_t troca = p >> 16 & 0xFF;
        return troca == 0xE4 ? cor : m_.fazer(kVectorShuffle, v4_, {cor, cor, troca & 3, troca >> 2 & 3, troca >> 4 & 3, troca >> 6 & 3});
    }

    void descartar_se(uint32_t sim) {
        descarta_ = true;
        const uint32_t dentro = m_.novo(), depois = m_.novo();
        por(m_.codigo, kSelectionMerge, {depois, 0});
        por(m_.codigo, kBranchConditional, {sim, dentro, depois});
        por(m_.codigo, kLabel, {dentro});
        por(m_.codigo, kDemote, {});
        por(m_.codigo, kBranch, {depois});
        por(m_.codigo, kLabel, {depois});
    }

    static bool comparacao(uint32_t qual, Op& op) {  // D3DCMP: 1 maior, 2 igual, 3 maior ou igual, 4 menor, 5 diferente, 6 menor ou igual
        constexpr Op ops[] = {kFGreater, kFEqual, kFGreaterEqual, kFLess, kFNotEqual, kFLessEqual};
        if (qual < 1 || qual > 6) return false;
        op = ops[qual - 1];
        return true;
    }

    void bloco(uint32_t qual, uint32_t controle, const uint32_t* a) {
        const auto ir = [&](uint32_t para) { por(m_.codigo, kBranch, {para}); };
        const auto aqui = [&](uint32_t id) { por(m_.codigo, kLabel, {id}); };
        if (qual == iIf || qual == iIfc) {
            uint32_t sim = 0;
            if (qual == iIfc) {
                Op op = kFEqual;
                if (!comparacao(controle, op)) return void(erro_ = "uma comparacao desconhecida");
                const uint32_t x = parte(ler(a), 0), y = parte(ler(a), 0);
                sim = m_.fazer(op, logico_, {x, y});
            } else {
                const uint32_t r = numero_de(a[0]), sinal = a[0] >> 24 & 0xF;
                if (tipo_de(a[0]) != rSimOuNao || s_.dos_pontos || (sinal != 0 && sinal != 13)) return void(erro_ = "uma condicao desconhecida");
                const uint32_t v = parte(do_bloco(m_.constante(inteiro_, {kPlanos + r / 4})), r % 4);
                sim = m_.fazer(sinal ? kFEqual : kFNotEqual, logico_, {v, um(0)});
            }
            Bloco b = {false, m_.novo(), m_.novo(), 0, 0, 0, false};
            const uint32_t entao = m_.novo();
            por(m_.codigo, kSelectionMerge, {b.fim, 0});
            por(m_.codigo, kBranchConditional, {sim, entao, b.senao});
            aqui(entao);
            blocos_.push_back(b);
        } else if (qual == iRep) {
            const uint32_t r = numero_de(a[0]);
            const auto quantas = std::find_if(s_.inteiros.begin(), s_.inteiros.end(), [&](const auto& i) { return i[0] == r; });
            if (tipo_de(a[0]) != rInteiro || quantas == s_.inteiros.end()) return void(erro_ = "uma repeticao sem numero fixo");
            Bloco b = {true, 0, m_.novo(), m_.novo(), m_.novo(), local(inteiro_, kSemId), false};
            const uint32_t testar = m_.novo(), dentro = m_.novo();
            por(m_.codigo, kStore, {b.conta, m_.constante(inteiro_, {0})});
            ir(b.cabeca);
            aqui(b.cabeca);
            por(m_.codigo, kLoopMerge, {b.fim, b.volta, 0});
            ir(testar);
            aqui(testar);
            const uint32_t limite = m_.constante(inteiro_, {std::min((*quantas)[1], 255u)});
            por(m_.codigo, kBranchConditional, {m_.fazer(kSLessThan, logico_, {m_.fazer(kLoad, inteiro_, {b.conta}), limite}), dentro, b.fim});
            aqui(dentro);
            blocos_.push_back(b);
        } else if (qual == iSair || qual == iSairSe) {
            const auto laco = std::find_if(blocos_.rbegin(), blocos_.rend(), [](const Bloco& b) { return b.repete; });
            if (laco == blocos_.rend()) return void(erro_ = "uma saida fora de uma repeticao");
            const uint32_t depois = m_.novo();
            if (qual == iSairSe) {
                Op op = kFEqual;
                if (!comparacao(controle, op)) return void(erro_ = "uma comparacao desconhecida");
                const uint32_t x = parte(ler(a), 0), y = parte(ler(a), 0), sim = m_.fazer(op, logico_, {x, y});
                por(m_.codigo, kSelectionMerge, {depois, 0});
                por(m_.codigo, kBranchConditional, {sim, laco->fim, depois});
            } else {
                ir(laco->fim);
            }
            aqui(depois);
        } else {
            if (blocos_.empty() || blocos_.back().repete != (qual == iEndRep)) return void(erro_ = "um bloco fora do lugar");
            Bloco& b = blocos_.back();
            if (qual == iElse) {
                if (b.tem_senao) return void(erro_ = "um bloco fora do lugar");
                b.tem_senao = true;
                ir(b.fim);
                aqui(b.senao);
                return;
            }
            if (qual == iEndRep) {
                ir(b.volta);
                aqui(b.volta);
                por(m_.codigo, kStore, {b.conta, m_.fazer(kIAdd, inteiro_, {m_.fazer(kLoad, inteiro_, {b.conta}), m_.constante(inteiro_, {1})})});
                ir(b.cabeca);
            } else {
                ir(b.fim);
                if (!b.tem_senao) {
                    aqui(b.senao);
                    ir(b.fim);
                }
            }
            aqui(b.fim);
            blocos_.pop_back();
        }
    }

    // ------------------------------------------------------------ o que sai

    void terminar_vertices() {
        uint32_t posicao = zero4_, escritos = 0;
        for (const auto& s : s_.saidas) {
            const uint32_t v = saidas_[s.registrador] ? m_.fazer(kLoad, v4_, {saidas_[s.registrador]}) : zero4_;
            if (s.uso == 0 && s.numero == 0) {
                posicao = v;
                continue;
            }
            const uint32_t lugar = lugar_entre(s.uso, s.numero);
            if (!(j_.le >> lugar & 1) || (escritos >> lugar & 1)) continue;
            escritos |= 1u << lugar;
            sair(lugar, v);
        }
        // O que o shader de pontos lê e este não escreve vale zero, em vez de lixo.
        for (uint32_t lugar = 0; lugar < 32; ++lugar) {
            if ((j_.le & ~escritos) >> lugar & 1) sair(lugar, zero4_);
        }
        const uint32_t p = ligar(kOutput, v4_);
        m_.decorar(p, kBuiltIn, {kPosition});
        por(m_.codigo, kStore, {p, posicao});
        if (!j_.planos) return;
        const uint32_t natural = m_.tipo(kTypeInt, {32, 0});
        uint32_t quantos = 0;
        for (uint32_t i = 0; i < kPlanos; ++i) quantos += j_.planos >> i & 1;
        const uint32_t c = ligar(kOutput, m_.tipo(kTypeArray, {real_, m_.constante(natural, {quantos})}));
        m_.decorar(c, kBuiltIn, {kClipDistance});
        for (uint32_t i = 0, k = 0; i < kPlanos; ++i) {
            if (!(j_.planos >> i & 1)) continue;
            const uint32_t d = m_.fazer(kDot, real_, {posicao, do_bloco(m_.constante(inteiro_, {i}))});
            por(m_.codigo, kStore, {m_.fazer(kAccessChain, m_.tipo(kTypePointer, {kOutput, real_}), {c, m_.constante(inteiro_, {k++})}), d});
        }
    }
    void sair(uint32_t lugar, uint32_t v) {
        const uint32_t o = ligar(kOutput, v4_);
        m_.decorar(o, kLocation, {lugar});
        por(m_.codigo, kStore, {o, v});
    }

    void terminar_pontos() {
        if (j_.teste_de_alfa != 8 && cores_[0]) {
            uint32_t alfa = parte(m_.fazer(kLoad, v4_, {cores_[0]}), 3), limite = parte(do_bloco(m_.constante(inteiro_, {0})), 0);
            if (j_.bits_do_alfa) {
                // O alvo guarda o alfa em poucos bits, e a comparação é com o número já arredondado.
                const uint32_t maximo = um(static_cast<float>((1u << j_.bits_do_alfa) - 1));
                const auto arredondar = [&](uint32_t x) {
                    return m_.matematica(kRoundEven, real_, {m_.fazer(kFMul, real_, {m_.matematica(kNClamp, real_, {x, um(0), um(1)}), maximo})});
                };
                alfa = arredondar(alfa);
                limite = arredondar(limite);
            }
            // D3DCMPFUNC: 1 nunca, 2 menor, 3 igual, 4 menor ou igual, 5 maior, 6 diferente, 7 maior ou igual. Aqui, o contrário: quem sai.
            constexpr Op sai[] = {kFGreaterEqual, kFNotEqual, kFGreater, kFLessEqual, kFEqual, kFLess};
            const uint32_t f = j_.teste_de_alfa;
            if (f < 1 || f > 7) return void(erro_ = "um teste de alfa desconhecido");
            descartar_se(f == 1 ? m_.fazer(kFEqual, logico_, {um(0), um(0)}) : m_.fazer(sai[f - 2], logico_, {alfa, limite}));
        }
        for (uint32_t i = 0; i < 4; ++i) {
            if (cores_[i] && (j_.cores >> i & 1)) sair(i, m_.fazer(kLoad, v4_, {cores_[i]}));
        }
        if (profundidade_) {
            const uint32_t d = ligar(kOutput, real_);
            m_.decorar(d, kBuiltIn, {kFragDepth});
            por(m_.codigo, kStore, {d, parte(m_.fazer(kLoad, v4_, {profundidade_}), 0)});
        }
    }

    const Shader& s_;
    const Jeito j_;
    Modulo m_;
    std::string erro_;
    uint32_t nada_ = 0, logico_ = 0, logico4_ = 0, real_ = 0, inteiro_ = 0, v2_ = 0, v3_ = 0, v4_ = 0, zero4_ = 0;
    uint32_t principal_ = 0, ajustes_ = 0, endereco_ = 0, na_tela_ = 0, frente_ = 0, profundidade_ = 0;
    uint32_t texturas_[16] = {}, entradas_[16] = {}, saidas_[12] = {}, cores_[4] = {}, temporarios_[32] = {};
    Palavras interface_, locais_;
    size_t locais_em_ = 0;
    std::vector<Bloco> blocos_;
    bool descarta_ = false;
};

}  // namespace

std::string traduzir(const Shader& s, const Jeito& j, std::vector<uint32_t>& spirv) { return Tradutor(s, j).rodar(spirv); }

}  // namespace arc
