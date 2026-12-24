// Os efeitos, em uma passada so por cima do quadro pronto. Shader Model 3, do Direct3D 9.
// Sem acentos, porque o compilador de shaders da Microsoft so garante ASCII.
//
// Os ajustes chegam pelos vertices, e nao por constantes do shader: assim nao tocamos nas
// constantes do jogo, que e onde ficam a neblina, o ceu e as luzes.

// Realca o ponto em relacao aos quatro vizinhos. A ideia e a do CAS, da AMD: realcar menos onde
// ja ha muito contraste, para nao criar contorno claro em volta das coisas.
float3 realcar(float3 centro, float3 cima, float3 baixo, float3 esquerda, float3 direita, float forca) {
    float menor = min(centro.g, min(min(cima.g, baixo.g), min(esquerda.g, direita.g)));
    float maior = max(centro.g, max(max(cima.g, baixo.g), max(esquerda.g, direita.g)));
    float folga = saturate(min(menor, 1.0 - maior) / max(maior, 0.004));  // quanto da para mexer sem estourar
    float peso = sqrt(folga) * forca * -0.2;
    return saturate((centro + (cima + baixo + esquerda + direita) * peso) / (1.0 + 4.0 * peso));
}

// Brilho, contraste e saturacao, de -1 a 1. Com tudo em zero a cor sai igual, e preto e branco
// continuam preto e branco: nenhum dos tres corta as pontas.
float3 colorir(float3 cor, float brilho, float contraste, float saturacao) {
    cor = pow(max(cor, 0.0000001), exp2(-brilho));  // nunca zero, que a placa nao eleva
    float3 curva = cor * cor * (3.0 - 2.0 * cor);
    cor = lerp(cor, curva, contraste);
    float cinza = dot(cor, float3(0.2126, 0.7152, 0.0722));
    return saturate(lerp(float3(cinza, cinza, cinza), cor, 1.0 + saturacao));
}

// Catmull-Rom: o peso de cada um dos 4 pontos em volta do ponto procurado, que fica a uma
// distancia f (de 0 a 1) depois do segundo deles. Os quatro somam 1, e uma rampa sai reta.
float peso_cr0(float f) { return f * (-0.5 + f * (1.0 - 0.5 * f)); }
float peso_cr1(float f) { return 1.0 + f * f * (-2.5 + 1.5 * f); }
float peso_cr2(float f) { return f * (0.5 + f * (2.0 - 1.5 * f)); }
float peso_cr3(float f) { return f * f * (-0.5 + 0.5 * f); }

// ---- entrada
sampler2D tela : register(s0);

struct Canto {
    float4 posicao : POSITION0;
    float4 uv : TEXCOORD0;       // xy: onde ler; zw: o tamanho de um ponto
    float4 ajustes : TEXCOORD1;  // nitidez, brilho, contraste, saturacao
};

Canto vertices_da_tela(Canto canto) { return canto; }

float4 pixels_da_tela(float4 uv : TEXCOORD0, float4 ajustes : TEXCOORD1) : COLOR0 {
    float2 dx = float2(uv.z, 0.0);
    float2 dy = float2(0.0, uv.w);
    float3 centro = tex2D(tela, uv.xy).rgb;
    float3 cor = realcar(centro, tex2D(tela, uv.xy - dy).rgb, tex2D(tela, uv.xy + dy).rgb, tex2D(tela, uv.xy - dx).rgb,
                         tex2D(tela, uv.xy + dx).rgb, ajustes.x);
    return float4(colorir(cor, ajustes.y, ajustes.z, ajustes.w), 1.0);
}

// ---- escala: o quadro do jogo e menor que a tela e e ampliado aqui, junto com os efeitos

// Le o ponto `uv` pela curva de Catmull-Rom, que olha os 16 pontos em volta. A placa mistura dois
// pontos vizinhos de graca numa leitura suave, entao os dois do meio de cada linha viram uma so:
// 9 leituras no lugar de 16. `ponto` e o tamanho de um ponto do quadro do jogo.
float3 ler_ampliado(float2 uv, float2 ponto) {
    float2 pos = uv / ponto - 0.5;  // em pontos, com o centro do ponto i em i
    float2 base = floor(pos);
    float2 f = pos - base;
    float2 w0 = float2(peso_cr0(f.x), peso_cr0(f.y));
    float2 w1 = float2(peso_cr1(f.x), peso_cr1(f.y));
    float2 w2 = float2(peso_cr2(f.x), peso_cr2(f.y));
    float2 w3 = float2(peso_cr3(f.x), peso_cr3(f.y));
    float2 w12 = w1 + w2;                        // nunca menos que 1
    float2 t0 = (base - 0.5) * ponto;            // centro do ponto base - 1
    float2 t12 = (base + 0.5 + w2 / w12) * ponto;  // entre base e base + 1
    float2 t3 = (base + 2.5) * ponto;            // centro do ponto base + 2
    float3 cor = tex2D(tela, float2(t0.x, t0.y)).rgb * (w0.x * w0.y);
    cor += tex2D(tela, float2(t12.x, t0.y)).rgb * (w12.x * w0.y);
    cor += tex2D(tela, float2(t3.x, t0.y)).rgb * (w3.x * w0.y);
    cor += tex2D(tela, float2(t0.x, t12.y)).rgb * (w0.x * w12.y);
    cor += tex2D(tela, float2(t12.x, t12.y)).rgb * (w12.x * w12.y);
    cor += tex2D(tela, float2(t3.x, t12.y)).rgb * (w3.x * w12.y);
    cor += tex2D(tela, float2(t0.x, t3.y)).rgb * (w0.x * w3.y);
    cor += tex2D(tela, float2(t12.x, t3.y)).rgb * (w12.x * w3.y);
    cor += tex2D(tela, float2(t3.x, t3.y)).rgb * (w3.x * w3.y);
    return saturate(cor);  // a curva pode passar um pouco do branco e do preto nas bordas
}

// Os vizinhos da nitidez ficam a um ponto do quadro do jogo, lidos de forma suave.
float4 pixels_ampliados(float4 uv : TEXCOORD0, float4 ajustes : TEXCOORD1) : COLOR0 {
    float2 dx = float2(uv.z, 0.0);
    float2 dy = float2(0.0, uv.w);
    float3 centro = ler_ampliado(uv.xy, uv.zw);
    float3 cor = realcar(centro, tex2D(tela, uv.xy - dy).rgb, tex2D(tela, uv.xy + dy).rgb, tex2D(tela, uv.xy - dx).rgb,
                         tex2D(tela, uv.xy + dx).rgb, ajustes.x);
    return float4(colorir(cor, ajustes.y, ajustes.z, ajustes.w), 1.0);
}
