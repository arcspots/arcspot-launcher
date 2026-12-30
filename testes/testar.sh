#!/bin/bash
# Roda todos os testes no Linux ou no WSL. Não precisa do jogo nem de placa de vídeo.
#   sudo apt install g++-multilib mono-mcs mono-runtime
set -euo pipefail
cd "$(dirname "$0")"
saida=$(mktemp -d)
trap 'rm -rf "$saida"' EXIT

# A conta dos efeitos, tirada do mesmo arquivo que vai para a placa.
sed '/^\/\/ ---- entrada/,$d' ../camada/efeitos.hlsl > "$saida/efeitos_conta.inc"

comum=(-m32 -std=c++17 -I. -Ifalso -I"$saida" -fcf-protection=none)
avisos=(-Wall -Wextra -Wshadow -Wconversion -Wno-ignored-attributes)
camada=(../camada/*.cpp)

compilar() { g++ "${comum[@]}" "$@"; }

echo "Todo arquivo da camada esta no compilar.bat"
for f in "${camada[@]}"; do
    grep -q "camada\\\\$(basename "$f")" ../compilar.bat || { echo "  FALTA $(basename "$f") no compilar.bat"; exit 1; }
done
echo "  sim"

echo "O repetidor e o motor tambem"
for f in ../repetidor/*.cpp ../motor/*.cpp ../motor/direct3d/*.cpp; do
    grep -q "$(basename "$(dirname "$f")")\\\\$(basename "$f")" ../compilar.bat || { echo "  FALTA $(basename "$f") no compilar.bat"; exit 1; }
done
echo "  sim"

echo "Os shaders compilam"
# O fxc so existe no Windows; o glslang le o mesmo HLSL e pega erro de escrita antes do compilar.bat.
if command -v glslangValidator >/dev/null; then
    for e in vertices_da_tela:vert pixels_da_tela:frag pixels_ampliados:frag; do
        glslangValidator -D -S "${e#*:}" -e "${e%%:*}" -V -o "$saida/${e%%:*}.spv" ../camada/efeitos.hlsl >"$saida/glslang.txt" ||
            { cat "$saida/glslang.txt"; exit 1; }
    done
    echo "  sim"
else
    echo "  sem o glslangValidator aqui (sudo apt install glslang-tools); o compilar.bat confere"
fi

echo "Avisos do compilador"
for f in "${camada[@]}"; do compilar "${avisos[@]}" -Werror -O2 -c "$f" -o "$saida/$(basename "$f" .cpp).o"; done
echo "  nenhum"

echo "Logica"
compilar -O2 -w teste_logica.cpp ../camada/diagnostico.cpp -o "$saida/logica"  # roda daqui, por causa de dados/
"$saida/logica"

echo "O quadro gravado, vigiando a memoria"
compilar "${avisos[@]}" -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined teste_quadro.cpp \
    ../repetidor/leitura.cpp ../repetidor/relatorio.cpp -o "$saida/quadro"
ASAN_OPTIONS=detect_leaks=0 "$saida/quadro"

echo "O motor, sem placa, vigiando a memoria"
compilar "${avisos[@]}" -Werror -O1 -fsyntax-only ../motor/placa.cpp ../motor/motor.cpp motor.cpp
compilar "${avisos[@]}" -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined teste_motor.cpp \
    ../motor/tradutor.cpp ../motor/fixa.cpp ../motor/formatos.cpp -o "$saida/motor"
mkdir "$saida/spv"
ASAN_OPTIONS=detect_leaks=0 "$saida/motor" "$saida/spv"
if command -v spirv-val >/dev/null; then
    for f in "$saida"/spv/*.spv; do spirv-val --target-env vulkan1.3 "$f" || { echo "  $f"; exit 1; }; done
    echo "  o validador aceita os $(ls "$saida/spv" | wc -l) shaders"
else
    echo "  sem o spirv-val aqui (sudo apt install spirv-tools)"
fi

echo "Camada inteira"
compilar -O2 -w teste_camada.cpp "$saida"/*.o -o "$saida/camada"
"$saida/camada"

echo "A linha do tempo abre no Perfetto"
python3 conferir_linha_do_tempo.py /tmp/arcspot_teste/arcspot/linha_do_tempo.json 1.1  # 110 desenhos de 0,01 ms

echo "Camada inteira, vigiando a memoria"
compilar -g -O1 -w -fsanitize=address,undefined -fno-sanitize=vptr teste_camada.cpp "${camada[@]}" -o "$saida/camada_asan"
ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1 "$saida/camada_asan"

echo "Outros programas pendurados no jogo"
compilar -O1 -w -fno-omit-frame-pointer -fno-pie -no-pie teste_vigia.cpp "${camada[@]}" -o "$saida/vigia"
"$saida/vigia"

echo "Launcher"
mcs -langversion:5 -out:"$saida/launcher.exe" TesteLauncher.cs ../launcher/Jogo.cs
mono "$saida/launcher.exe"

echo
echo "TUDO CERTO"
