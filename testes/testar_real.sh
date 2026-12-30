#!/bin/bash
# Grava um quadro de um jogo pequeno, repete fora dele e exige a mesma imagem, ponto por ponto. Usa um
# Direct3D 9 de verdade, no Linux ou no WSL: o do Wine e, se vier o caminho da d3d9.dll de 32 bits do
# DXVK, também ele, que é o que o FusionFix usa no modo Vulkan. Não precisa de placa de vídeo.
#   sudo dpkg --add-architecture i386 && sudo apt update
#   sudo apt install g++-mingw-w64-i686 wine wine32:i386 libgl1:i386 mesa-vulkan-drivers:i386 xvfb \
#       g++ mesa-vulkan-drivers vulkan-validationlayers
#   testes/testar_real.sh [caminho/x32/d3d9.dll]
set -euo pipefail
dxvk=${1:+$(realpath "$1")}
cd "$(dirname "$0")/.."
raiz=$PWD
saida=$(mktemp -d)
limpar() {
    [ -z "${tela:-}" ] || kill "$tela" 2>/dev/null || true
    # O servidor do Wine ainda escreve na pasta por um instante.
    env -i PATH="$PATH" HOME="$saida" WINEPREFIX="$saida/wine" timeout 20 wineserver -k 2>/dev/null || true
    rm -rf "$saida" 2>/dev/null || { sleep 2; rm -rf "$saida"; }
}
trap limpar EXIT

echo "Compilando para o Windows, em 32 bits"
opcoes=(-std=c++17 -O2 -Wall -Wextra -Werror -DNOMINMAX -DWIN32_LEAN_AND_MEAN -static)
i686-w64-mingw32-g++ "${opcoes[@]}" -shared -I testes/real/sem_efeitos camada/*.cpp -o "$saida/z_arcspot.asi" -luser32 &
p1=$!
i686-w64-mingw32-g++ "${opcoes[@]}" -DUNICODE -municode repetidor/*.cpp motor/*.cpp -o "$saida/ArcspotRepetir.exe" -lole32 -lwindowscodecs -luuid -luser32 &
p2=$!
i686-w64-mingw32-g++ "${opcoes[@]}" testes/real/jogo.cpp -o "$saida/jogo.exe" -ld3d9 -luser32 &
p3=$!
g++ -std=c++17 -O2 -Wall -Wextra -Werror motor/*.cpp repetidor/leitura.cpp repetidor/relatorio.cpp testes/motor.cpp -o "$saida/motor" -ldl -pthread &
p4=$!
wait $p1; wait $p2; wait $p3; wait $p4
echo "  ok"

exec 9<>"$saida/numero"
Xvfb -displayfd 9 -screen 0 1280x1024x24 >/dev/null 2>&1 &
tela=$!
for _ in $(seq 50); do [ -s "$saida/numero" ] && break; sleep 0.1; done
numero=$(cat "$saida/numero")
[ -n "$numero" ] || { echo "  FALHOU: o Xvfb nao abriu"; exit 1; }

# Um ambiente limpo: há variáveis de fora que derrubam o Wine.
no_wine() {
    env -i PATH="$PATH" HOME="$saida" DISPLAY=":$numero" WINEPREFIX="$saida/wine" WINEDEBUG=-all DXVK_LOG_LEVEL=none DXVK_LOG_PATH=none \
        WINEDLLOVERRIDES="mscoree,mshtml=;d3d9=$1" timeout 120 wine "${@:2}"
}
falhou() { echo "  FALHOU: $1"; [ ! -f "$2" ] || cat "$2"; exit 1; }

conferir() {  # nome, de onde vem a d3d9.dll (b: do Wine, n: ao lado do jogo)
    echo "Gravar e repetir com $1"
    local pasta=$saida/$1
    mkdir -p "$pasta/sem"
    cp "$saida"/*.exe "$saida/z_arcspot.asi" "$pasta"
    cp "$saida/jogo.exe" "$saida/z_arcspot.asi" "$pasta/sem"
    [ "$2" = b ] || cp "$dxvk" "$pasta/d3d9.dll"
    [ "$2" = b ] || cp "$dxvk" "$pasta/sem/d3d9.dll"
    local com sem
    com=$(cd "$pasta" && no_wine "$2" jogo.exe | tr -d '\r') || falhou "o jogo parou: $com" "$pasta/arcspot/camada.log"
    [ -f "$pasta/arcspot/quadro.arcq" ] || falhou "nao gravou o quadro" "$pasta/arcspot/camada.log"
    echo "  gravou: $(grep -a 'quadro salvo' "$pasta/arcspot/camada.log" | cut -c11- | tr -d '\r')"
    sem=$(cd "$pasta/sem" && no_wine "$2" jogo.exe sem_gravar | tr -d '\r') || falhou "o jogo parou sem gravar: $sem" ""
    [ -n "$com" ] && [ "$com" = "$sem" ] || falhou "gravar mudou a imagem do jogo ($com / $sem)" ""
    echo "  gravar nao mudou nada nos quadros seguintes do jogo"
    (cd "$pasta" && no_wine "$2" ArcspotRepetir.exe arcspot/quadro.arcq -vezes 5 >/dev/null) || falhou "a repeticao" "$pasta/arcspot/quadro.txt"
    # As tres linhas de "A imagem"; o motor proprio vem depois, com a exigencia dele.
    [ "$(sed '/^O motor proprio/,$d' "$pasta/arcspot/quadro.txt" | grep -c ' IDENTICA: ')" = 3 ] || falhou "a imagem nao e identica" "$pasta/arcspot/quadro.txt"
    ! grep -q "nao deu para repetir" "$pasta/arcspot/quadro.txt" || falhou "algo ficou de fora" "$pasta/arcspot/quadro.txt"
    [ "$(tr -d '\r' <"$pasta/arcspot/quadro.txt" | sed -n '/nao conseguiu guardar/,$p' | sed 1d)" = "" ] ||
        falhou "a gravacao avisou de algo novo" "$pasta/arcspot/quadro.txt"
    for f in quadro_jogo.png quadro_repetido.png quadro_diferenca.png; do
        [ "$(head -c 4 "$pasta/arcspot/$f" | tail -c 3)" = PNG ] || falhou "$f nao saiu" ""
    done
    echo "  a imagem repetida e identica a do jogo, tambem sem os pedidos repetidos"
    conferir_motor "$pasta" "$1"
}

# O motor próprio, no mesmo quadro: dentro do ArcspotRepetir, em 32 bits, e com a camada de conferência do Vulkan,
# que só existe em 64. O Direct3D do Wine arredonda diferente; a comparação ponto por ponto é com o DXVK.
conferir_motor() {
    local texto=$1/arcspot/quadro.txt minimo=0
    [ "$2" != DXVK ] || minimo=99.9
    grep -q "^O motor proprio" "$texto" && ! grep -q "nao desenhou\|FALTA NO MOTOR" "$texto" || falhou "o motor proprio" "$texto"
    [ "$(head -c 4 "$1/arcspot/quadro_motor.png" | tail -c 3)" = PNG ] || falhou "quadro_motor.png nao saiu" ""
    timeout 120 "$saida/motor" "$1/arcspot/quadro.arcq" -validar -vezes 2 -minimo $minimo >"$1/motor.txt" || falhou "o motor com a camada de conferencia" "$1/motor.txt"
    if [ -n "${QUADRO_GRANDE:-}" ]; then
        timeout 300 "$saida/motor" "$QUADRO_GRANDE" -vezes 1 -saida "$1/um.ppm" >/dev/null &&
            timeout 300 "$saida/motor" "$QUADRO_GRANDE" -validar -vezes 2 -nucleos 4 -contra "$1/um.ppm" -minimo 99.99 >"$1/varios.txt" || falhou "o motor com varios nucleos" "$1/varios.txt"
    fi
    echo "  motor proprio: $(tail -n 1 "$1/motor.txt")"
}

conferir Wine b
if [ -n "$dxvk" ]; then conferir DXVK n; else echo "Sem o DXVK: passe a d3d9.dll dele para testar tambem o caminho do Vulkan"; fi
cd "$raiz"
echo
echo "TUDO CERTO"
