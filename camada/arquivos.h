// Tudo que a camada lê e grava fica em <pasta do jogo>\arcspot.
#pragma once
#include <windows.h>

#include <string>

namespace arc {

// Onde está o GTAIV.exe, terminando em barra.
const std::wstring& pasta_do_jogo();
const std::wstring& pasta_arcspot();

bool gravar(const std::wstring& caminho, const std::string& texto, bool acrescentar);
bool ler(const std::wstring& caminho, std::string& texto);

// Acrescenta uma linha a uma tabela .csv. Se a tabela é de uma versão com outras colunas, troca só
// o cabeçalho, sem perder nenhuma linha.
bool acrescentar_na_tabela(const std::wstring& caminho, const std::string& cabecalho, const std::string& linha);
std::string formatar(const char* molde, ...);
std::string estreito(const std::wstring& texto);  // para UTF-8

// Uma linha no camada.log, que recomeça a cada vez que o jogo abre.
void registrar(const std::string& linha);

// arcspot.ini
int ler_opcao(const wchar_t* secao, const wchar_t* nome, int padrao);
bool gravar_opcao(const wchar_t* secao, const wchar_t* nome, int valor);

// Uma linha curta que o launcher deixa dizendo quais mods estão ligados.
std::string ler_rotulo();

}  // namespace arc
