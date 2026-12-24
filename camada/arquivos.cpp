#include "arquivos.h"

#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <mutex>

namespace arc {

const std::wstring& pasta_do_jogo() {
    static const std::wstring pasta = [] {
        wchar_t nome[1024] = L"";
        const DWORD n = GetModuleFileNameW(nullptr, nome, 1024);
        const std::wstring p(nome, n < 1024 ? n : 0);
        const size_t barra = p.find_last_of(L"\\/");
        return barra == std::wstring::npos ? std::wstring(L".\\") : p.substr(0, barra + 1);
    }();
    return pasta;
}

const std::wstring& pasta_arcspot() {
    static const std::wstring pasta = [] {
        const std::wstring p = pasta_do_jogo() + L"arcspot";
        CreateDirectoryW(p.c_str(), nullptr);  // se já existe, tudo bem
        return p + L"\\";
    }();
    return pasta;
}

bool gravar(const std::wstring& caminho, const std::string& texto, bool acrescentar) {
    const HANDLE h = CreateFileW(caminho.c_str(), acrescentar ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ,
                                 nullptr, acrescentar ? OPEN_ALWAYS : CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD foi = 0;
    const BOOL ok = WriteFile(h, texto.data(), static_cast<DWORD>(texto.size()), &foi, nullptr);
    CloseHandle(h);
    return ok && foi == texto.size();
}

bool ler(const std::wstring& caminho, std::string& texto) {
    texto.clear();
    const HANDLE h = CreateFileW(caminho.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char bloco[4096];
    DWORD n = 0;
    bool ok = true;
    while ((ok = ReadFile(h, bloco, sizeof bloco, &n, nullptr) != FALSE) && n > 0) texto.append(bloco, n);
    CloseHandle(h);
    return ok;
}

bool acrescentar_na_tabela(const std::wstring& caminho, const std::string& cabecalho, const std::string& linha) {
    std::string antes;
    if (!ler(caminho, antes)) return gravar(caminho, cabecalho + "\r\n" + linha, false);
    const size_t fim = antes.find('\n');
    std::string primeira = antes.substr(0, fim);
    if (!primeira.empty() && primeira.back() == '\r') primeira.pop_back();
    if (primeira == cabecalho) return gravar(caminho, linha, true);

    // Cabeçalho de outra versão: grava tudo numa cópia e só então troca, para uma falha no meio
    // não estragar as medições que já existem.
    std::string resto = primeira.rfind("data;", 0) == 0 ? (fim == std::string::npos ? "" : antes.substr(fim + 1)) : antes;
    if (!resto.empty() && resto.back() != '\n') resto += "\r\n";
    const std::wstring copia = caminho + L".novo";
    return gravar(copia, cabecalho + "\r\n" + resto + linha, false) &&
           MoveFileExW(copia.c_str(), caminho.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

std::string formatar(const char* molde, ...) {
    char t[1024];
    va_list args;
    va_start(args, molde);
    const int n = std::vsnprintf(t, sizeof t, molde, args);
    va_end(args);
    return n < 0 ? std::string() : std::string(t);
}

std::string estreito(const std::wstring& texto) {
    const int tamanho = static_cast<int>(texto.size());
    const int n = WideCharToMultiByte(CP_UTF8, 0, texto.c_str(), tamanho, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, texto.c_str(), tamanho, &s[0], n, nullptr, nullptr);
    return s;
}

void registrar(const std::string& linha) {
    static std::mutex trava;
    static bool primeira = true;
    const std::lock_guard<std::mutex> guarda(trava);
    SYSTEMTIME s;
    GetLocalTime(&s);
    gravar(pasta_arcspot() + L"camada.log", formatar("%02d:%02d:%02d  ", s.wHour, s.wMinute, s.wSecond) + linha + "\r\n",
           !primeira);
    primeira = false;
}

int ler_opcao(const wchar_t* secao, const wchar_t* nome, int padrao) {
    // Como texto, porque a função que lê direto um número não promete aceitar negativos.
    wchar_t t[32] = L"";
    GetPrivateProfileStringW(secao, nome, L"", t, 32, (pasta_arcspot() + L"arcspot.ini").c_str());
    wchar_t* fim = t;
    const long valor = std::wcstol(t, &fim, 10);
    return fim == t ? padrao : static_cast<int>(valor);
}

bool gravar_opcao(const wchar_t* secao, const wchar_t* nome, int valor) {
    return WritePrivateProfileStringW(secao, nome, std::to_wstring(valor).c_str(),
                                      (pasta_arcspot() + L"arcspot.ini").c_str()) != FALSE;
}

std::string ler_rotulo() {
    const HANDLE h = CreateFileW((pasta_arcspot() + L"rotulo.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return "sem launcher";
    char t[200];
    DWORD n = 0;
    if (!ReadFile(h, t, sizeof t, &n, nullptr)) n = 0;
    CloseHandle(h);
    std::string s(t, n);
    s = s.substr(0, s.find_first_of("\r\n"));
    for (char& c : s) {
        if (c == ';') c = ',';  // o ponto e vírgula separa as colunas do medicoes.csv
    }
    return s.empty() ? "sem launcher" : s;
}

}  // namespace arc
