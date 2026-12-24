// O relógio do processador, de mentira: anda junto com o relógio do teste, 1 ciclo por nanossegundo.
#pragma once
#include <windows.h>

inline unsigned long long __rdtsc() { return static_cast<unsigned long long>(g_falso.relogio_ms * 1e6); }
