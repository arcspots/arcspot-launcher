// O bastante de HLSL para compilar em C++ a parte de cima do efeitos.hlsl, que é só conta.
// Assim o teste confere o mesmo texto que vai para a placa, e não uma cópia dele.
#pragma once
#include <algorithm>
#include <cmath>

namespace hlsl {

struct float3 {
    float r, g, b;
    float3(float r, float g, float b) : r(r), g(g), b(b) {}
};
inline float3 operator+(float3 a, float3 b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline float3 operator-(float a, float3 b) { return {a - b.r, a - b.g, a - b.b}; }
inline float3 operator*(float3 a, float3 b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline float3 operator*(float3 a, float b) { return {a.r * b, a.g * b, a.b * b}; }
inline float3 operator*(float a, float3 b) { return b * a; }
inline float3 operator/(float3 a, float b) { return {a.r / b, a.g / b, a.b / b}; }

inline float min(float a, float b) { return std::fmin(a, b); }
inline float max(float a, float b) { return std::fmax(a, b); }
inline float3 max(float3 a, float b) { return {max(a.r, b), max(a.g, b), max(a.b, b)}; }
inline float saturate(float a) { return min(max(a, 0), 1); }
inline float3 saturate(float3 a) { return {saturate(a.r), saturate(a.g), saturate(a.b)}; }
inline float sqrt(float a) { return std::sqrt(a); }
inline float exp2(float a) { return std::exp2(a); }
inline float3 pow(float3 a, float b) { return {std::pow(a.r, b), std::pow(a.g, b), std::pow(a.b, b)}; }
inline float dot(float3 a, float3 b) { return a.r * b.r + a.g * b.g + a.b * b.b; }
inline float lerp(float a, float b, float t) { return a + t * (b - a); }
inline float3 lerp(float3 a, float3 b, float t) { return {lerp(a.r, b.r, t), lerp(a.g, b.g, t), lerp(a.b, b.b, t)}; }

#include "efeitos_conta.inc"  // o testar.sh recorta do efeitos.hlsl, até a linha "---- entrada"

}  // namespace hlsl
