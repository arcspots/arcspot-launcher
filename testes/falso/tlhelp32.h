// A lista de threads e programas do Windows de mentira.
#pragma once
#include "windows.h"

#define TH32CS_SNAPPROCESS 2ul
#define TH32CS_SNAPTHREAD 4ul
struct THREADENTRY32 { DWORD dwSize, th32ThreadID, th32OwnerProcessID; size_t onde; };
struct PROCESSENTRY32W { DWORD dwSize, th32ProcessID; wchar_t szExeFile[MAX_PATH]; size_t onde; };
inline HANDLE CreateToolhelp32Snapshot(DWORD, DWORD) { return fopen("/dev/null", "rb"); }
inline BOOL Thread32Next(HANDLE, THREADENTRY32* t) {
    if (t->onde >= g_falso.threads.size()) return FALSE;
    t->th32ThreadID = g_falso.threads[t->onde++].numero;
    t->th32OwnerProcessID = t->th32ThreadID == 1 ? 13 : 42;  // a thread 1 é de outro programa
    return TRUE;
}
inline BOOL Thread32First(HANDLE h, THREADENTRY32* t) { t->onde = 0; return Thread32Next(h, t); }
inline BOOL Process32NextW(HANDLE, PROCESSENTRY32W* p) {
    if (p->onde >= g_falso.programas.size()) return FALSE;
    const Falso::Quem& q = g_falso.programas[p->onde++];
    p->th32ProcessID = q.numero;
    wcscpy(p->szExeFile, q.nome);
    return TRUE;
}
inline BOOL Process32FirstW(HANDLE h, PROCESSENTRY32W* p) { p->onde = 0; return Process32NextW(h, p); }
