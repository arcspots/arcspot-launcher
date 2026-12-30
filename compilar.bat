@echo off
rem Compila a camada (z_arcspot.asi, 32 bits), o motor proprio, o repetidor de quadros e o launcher. Pode dar dois cliques: ele acha o Visual Studio.
setlocal
cd /d "%~dp0"
if not exist build mkdir build
if not exist pronto mkdir pronto
if exist pronto\d3d9.dll del pronto\d3d9.dll
if exist pronto\ArcspotLauncher.exe del pronto\ArcspotLauncher.exe >nul 2>nul
if exist pronto\ArcspotLauncher.exe goto aberto

if /i "%VSCMD_ARG_TGT_ARCH%"=="x86" goto camada
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto sem_vs
set "VS="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto sem_vs
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul
if /i not "%VSCMD_ARG_TGT_ARCH%"=="x86" goto sem_vs

:camada
where fxc >nul 2>nul
if errorlevel 1 goto sem_fxc
echo [1/6] Efeitos: efeitos.hlsl
fxc /nologo /O3 /T vs_3_0 /E vertices_da_tela /Vn kEfeitosVS /Fh build\efeitos_vs.h camada\efeitos.hlsl
if errorlevel 1 goto erro
fxc /nologo /O3 /T ps_3_0 /E pixels_da_tela /Vn kEfeitosPS /Fh build\efeitos_ps.h camada\efeitos.hlsl
if errorlevel 1 goto erro
fxc /nologo /O3 /T ps_3_0 /E pixels_ampliados /Vn kAmpliarPS /Fh build\efeitos_ampliar_ps.h camada\efeitos.hlsl
if errorlevel 1 goto erro

echo [2/6] Camada: z_arcspot.asi
rem Um por um, de proposito: um arquivo esquecido de uma versao velha nao entra.
set "FONTES=camada\entrada.cpp camada\direct3d.cpp camada\capa.cpp camada\quadro.cpp"
set "FONTES=%FONTES% camada\efeitos.cpp camada\placa.cpp camada\arquivos.cpp camada\queda.cpp"
set "FONTES=%FONTES% camada\raio_x.cpp camada\linha_do_tempo.cpp camada\escala.cpp camada\diagnostico.cpp"
set "FONTES=%FONTES% camada\captura.cpp camada\reflexo.cpp camada\sombras.cpp camada\processador.cpp camada\motor_proprio.cpp"
if exist pronto\z_arcspot.asi del pronto\z_arcspot.asi
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Ibuild /LD %FONTES% /Fobuild\ /Fepronto\z_arcspot.asi /link /IMPLIB:build\arcspot.lib user32.lib
if errorlevel 1 goto erro
dumpbin /nologo /headers pronto\z_arcspot.asi | findstr /c:"machine (x86)" >nul
if errorlevel 1 goto erro_bits

echo [3/6] Repetidor: ArcspotRepetir.exe
rem Tambem em 32 bits: ele abre a mesma vulkan.dll que o jogo usa.
set "FONTES=repetidor\principal.cpp repetidor\repetir.cpp repetidor\leitura.cpp repetidor\relatorio.cpp"
set "FONTES=%FONTES% motor\motor.cpp motor\placa.cpp motor\tradutor.cpp motor\fixa.cpp motor\formatos.cpp"
if not exist build\repetidor mkdir build\repetidor
if exist pronto\ArcspotRepetir.exe del pronto\ArcspotRepetir.exe
cl /nologo /std:c++17 /utf-8 /O2 /MT /EHsc /W4 /DUNICODE /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DWIN32_LEAN_AND_MEAN %FONTES% /Fobuild\repetidor\ /Fepronto\ArcspotRepetir.exe /link /LARGEADDRESSAWARE user32.lib ole32.lib windowscodecs.lib
if errorlevel 1 goto erro

echo [4/6] Motor proprio: arcspot_motor.dll
set "FONTES=motor\direct3d\entrada.cpp motor\direct3d\dispositivo.cpp motor\direct3d\objetos.cpp repetidor\leitura.cpp"
set "FONTES=%FONTES% motor\placa.cpp motor\tradutor.cpp motor\fixa.cpp motor\formatos.cpp"
if not exist build\motor mkdir build\motor
if exist pronto\arcspot_motor.dll del pronto\arcspot_motor.dll
cl /nologo /std:c++17 /utf-8 /O2 /Gw /MT /EHsc /W4 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DWIN32_LEAN_AND_MEAN /LD %FONTES% /Fobuild\motor\ /Fepronto\arcspot_motor.dll /link /DEF:motor\direct3d\arcspot_motor.def /IMPLIB:build\motor\arcspot_motor.lib user32.lib dxguid.lib
if errorlevel 1 goto erro

echo [5/6] Launcher: ArcspotLauncher.exe
set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
if not exist "%CSC%" goto sem_csc
"%CSC%" /nologo /codepage:65001 /optimize+ /target:winexe /r:System.Windows.Forms.dll /r:System.Drawing.dll /out:pronto\ArcspotLauncher.exe launcher\*.cs
if errorlevel 1 goto erro

echo [6/6] Analisador: arcspot-analisar.exe
rem O zip da versao ja traz ele pronto, porque quase ninguem tem o Rust. Sem o zip, compila se houver o Rust.
rem Se nao der, o resto funciona igual: so o botao Analisar quadro avisa que falta.
if exist pronto\arcspot-analisar.exe del pronto\arcspot-analisar.exe
if exist analisador\pronto\arcspot-analisar.exe copy /y analisador\pronto\arcspot-analisar.exe pronto\ >nul
if exist pronto\arcspot-analisar.exe goto analisador_ok
where cargo >nul 2>nul
if errorlevel 1 goto sem_analisador
cargo build --release --locked --manifest-path analisador\Cargo.toml --target-dir build\analisador
if errorlevel 1 goto sem_analisador
copy /y build\analisador\release\arcspot-analisar.exe pronto\ >nul
if exist pronto\arcspot-analisar.exe goto analisador_ok
:sem_analisador
echo Aviso: sem o analisador. O botao Analisar quadro nao vai funcionar; o resto, sim.
:analisador_ok

echo.
if defined CI echo PRONTO.
if defined CI exit /b 0
echo PRONTO. Abrindo o launcher...
start "" "pronto\ArcspotLauncher.exe"
pause
exit /b 0

:aberto
echo O launcher esta aberto. Feche a janela dele e rode o compilar.bat de novo.
goto fim_ruim
:sem_vs
echo Nao achei o Visual Studio com C++. No Visual Studio Installer, marque "Desenvolvimento para desktop com C++".
goto fim_ruim
:sem_fxc
echo Nao achei o fxc, que compila os efeitos. No Visual Studio Installer, marque o "SDK do Windows 10" ou "11".
goto fim_ruim
:sem_csc
echo Nao achei o csc.exe. Ligue o .NET Framework 4.8 em "Ativar ou desativar recursos do Windows".
goto fim_ruim
:erro_bits
echo A camada saiu em 64 bits e o GTA IV precisa de 32. Feche este terminal e de dois cliques no compilar.bat.
goto fim_ruim
:erro
echo Nao compilou. Copie as mensagens acima.
:fim_ruim
if not defined CI pause
exit /b 1
