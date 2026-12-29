// Escrever um módulo SPIR-V, palavra por palavra: os números das instruções e a ordem das partes.
// Só tem o que o tradutor de shaders usa.
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace arc {
namespace spv {

enum Op : uint32_t {
    kExtension = 10, kExtInstImport = 11, kExtInst = 12, kMemoryModel = 14, kEntryPoint = 15, kExecutionMode = 16, kCapability = 17,
    kTypeVoid = 19, kTypeBool = 20, kTypeInt = 21, kTypeFloat = 22, kTypeVector = 23, kTypeImage = 25, kTypeSampledImage = 27,
    kTypeArray = 28, kTypeStruct = 30, kTypePointer = 32, kTypeFunction = 33, kConstant = 43, kConstantComposite = 44,
    kFunction = 54, kFunctionEnd = 56, kVariable = 59, kLoad = 61, kStore = 62, kAccessChain = 65, kDecorate = 71,
    kMemberDecorate = 72, kVectorShuffle = 79, kCompositeConstruct = 80, kCompositeExtract = 81, kSampleImplicit = 87,
    kSampleExplicit = 88, kConvertFToS = 110, kFNegate = 127, kIAdd = 128, kFAdd = 129, kFSub = 131, kFMul = 133, kFDiv = 136,
    kDot = 148, kAny = 154, kSelect = 169, kSLessThan = 177, kFEqual = 180, kFNotEqual = 183, kFLess = 184,
    kFGreater = 186, kFLessEqual = 188, kFGreaterEqual = 190, kDPdx = 207, kDPdy = 208, kLoopMerge = 246, kSelectionMerge = 247,
    kLabel = 248, kBranch = 249, kBranchConditional = 250, kReturn = 253, kDemote = 5380
};
enum Glsl : uint32_t {
    kRoundEven = 2, kFAbs = 4, kFract = 10, kSin = 13, kCos = 14, kPow = 26, kExp2 = 29, kLog2 = 30, kInverseSqrt = 32,
    kSClamp = 45, kNMin = 79, kNMax = 80, kNClamp = 81
};
enum Decoracao : uint32_t {
    kBlock = 2, kArrayStride = 6, kBuiltIn = 11, kLocation = 30, kBinding = 33, kDescriptorSet = 34, kOffset = 35
};
enum BuiltIn : uint32_t { kPosition = 0, kClipDistance = 3, kFragCoord = 15, kFrontFacing = 17, kFragDepth = 22 };
enum Lugar : uint32_t { kUniformConstant = 0, kInput = 1, kUniform = 2, kOutput = 3, kFunctionLocal = 7 };

using Palavras = std::vector<uint32_t>;

inline void por(Palavras& onde, Op op, std::initializer_list<uint32_t> a, const Palavras& mais = {}) {
    onde.push_back(static_cast<uint32_t>(1 + a.size() + mais.size()) << 16 | op);
    onde.insert(onde.end(), a);
    onde.insert(onde.end(), mais.begin(), mais.end());
}
inline Palavras texto(const char* s) {
    const size_t n = std::strlen(s);
    Palavras p(n / 4 + 1);
    std::memcpy(p.data(), s, n);
    return p;
}

class Modulo {
public:
    // As partes, na ordem que o SPIR-V exige.
    Palavras capacidades, extensoes, entrada, decoracoes, globais, codigo;
    const uint32_t glsl = 1;  // as funções prontas do GLSL: seno, raiz...

    uint32_t novo() { return ultimo_++; }

    // Um tipo ou uma constante: o mesmo pedido devolve sempre o mesmo número, como o SPIR-V manda.
    uint32_t tipo(Op op, std::initializer_list<uint32_t> a) {
        Palavras chave{op};
        chave.insert(chave.end(), a);
        uint32_t& id = feitos_[chave];
        if (!id) {
            id = novo();
            por(globais, op, {id}, Palavras(a));
        }
        return id;
    }
    uint32_t constante(uint32_t t, std::initializer_list<uint32_t> valor) {
        const Op op = valor.size() > 1 ? kConstantComposite : kConstant;
        Palavras chave{op, t};
        chave.insert(chave.end(), valor);
        uint32_t& id = feitos_[chave];
        if (!id) {
            id = novo();
            por(globais, op, {t, id}, Palavras(valor));
        }
        return id;
    }
    uint32_t global(uint32_t ponteiro, Lugar lugar) {
        const uint32_t id = novo();
        por(globais, kVariable, {ponteiro, id, lugar});
        return id;
    }
    // Uma instrução que dá um resultado.
    uint32_t fazer(Op op, uint32_t t, std::initializer_list<uint32_t> a, const Palavras& mais = {}) {
        const uint32_t id = novo();
        Palavras todos(a);
        todos.insert(todos.end(), mais.begin(), mais.end());
        por(codigo, op, {t, id}, todos);
        return id;
    }
    uint32_t matematica(Glsl qual, uint32_t t, std::initializer_list<uint32_t> a) { return fazer(kExtInst, t, {glsl, qual}, Palavras(a)); }
    void decorar(uint32_t id, Decoracao d, std::initializer_list<uint32_t> a = {}) { por(decoracoes, kDecorate, {id, d}, Palavras(a)); }

    Palavras juntar() const {
        Palavras m = {0x07230203, 0x00010300, 0, ultimo_, 0};  // SPIR-V 1.3
        for (const Palavras* p : {&capacidades, &extensoes}) m.insert(m.end(), p->begin(), p->end());
        por(m, kExtInstImport, {glsl}, texto("GLSL.std.450"));
        por(m, kMemoryModel, {0, 1});
        for (const Palavras* p : {&entrada, &decoracoes, &globais, &codigo}) m.insert(m.end(), p->begin(), p->end());
        return m;
    }

private:
    uint32_t ultimo_ = 2;
    std::map<Palavras, uint32_t> feitos_;
};

}  // namespace spv
}  // namespace arc
