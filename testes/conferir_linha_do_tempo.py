#!/usr/bin/env python3
"""Confere se a linha_do_tempo.json é o que o Perfetto espera: JSON válido, tempos sem números
negativos e, em cada thread, cada trecho inteiro dentro do trecho de fora (senão o Perfetto
desenha as camadas trocadas)."""
import json
import sys
from collections import defaultdict

caminho = sys.argv[1]
dados = json.load(open(caminho, encoding="utf-8"))
eventos = dados["traceEvents"]
trechos = [e for e in eventos if e["ph"] == "X"]
nomes = {e["tid"]: e["args"]["name"] for e in eventos if e["ph"] == "M" and e["name"] == "thread_name"}

assert trechos, "nenhum trecho"
assert all(e["dur"] >= 0 and e["ts"] >= -0.01 for e in trechos), "tempo negativo"

por_thread = defaultdict(list)
for e in trechos:
    por_thread[e["tid"]].append(e)
for tid, lista in por_thread.items():
    assert tid in nomes, f"thread {tid} sem nome"
    lista.sort(key=lambda e: (e["ts"], -e["dur"]))
    pilha = []
    for e in lista:
        while pilha and e["ts"] >= pilha[-1]["ts"] + pilha[-1]["dur"] - 0.002:
            pilha.pop()
        if pilha:
            pai = pilha[-1]
            assert e["ts"] + e["dur"] <= pai["ts"] + pai["dur"] + 0.002, f"'{e['name']}' sai de dentro de '{pai['name']}'"
        pilha.append(e)

quadros = [e for e in por_thread[1] if e["name"].startswith("quadro ")]
etapas = [e for e in por_thread[1] if e["name"].startswith("etapa ")]
placa = [e for e in por_thread.get(2, []) if e["name"].startswith("etapa ")]
# Na placa, o quadro é a soma das suas etapas, e cada desenho do jogo falso leva 0,01 ms.
quadros_na_placa = [e for e in por_thread.get(2, []) if e["name"].endswith(" na placa")]
for q in quadros_na_placa:
    dentro = [e for e in placa if q["ts"] - 0.002 <= e["ts"] and e["ts"] + e["dur"] <= q["ts"] + q["dur"] + 0.002]
    assert abs(sum(e["dur"] for e in dentro) - q["dur"]) < 0.01, f"'{q['name']}' nao fecha com as etapas"
if len(sys.argv) > 2:
    esperado = float(sys.argv[2])
    assert quadros_na_placa and all(abs(q["dur"] / 1000 - esperado) < 0.01 for q in quadros_na_placa), "tempo da placa errado"
print(f"  {len(quadros)} quadros, {len(etapas)} etapas, {len(placa)} etapas na placa, {len(nomes)} threads: JSON certo")

# O diagnóstico ao lado tem que bater com os mesmos quadros.
import os
import re
import statistics

texto_do_diagnostico = os.path.splitext(caminho)[0] + ".txt"
diag = open(texto_do_diagnostico, encoding="utf-8").read()
achado = re.search(r"(\d+) quadros, [\d.]+ FPS de media, quadro ([\d.]+) ms", diag)
assert achado, "o diagnostico nao tem a linha do quadro"
assert int(achado.group(1)) == len(quadros), "o diagnostico contou outros quadros"
dur = sorted(e["args"]["quadro_ms"] for e in quadros)
assert abs(float(achado.group(2)) - dur[len(dur) // 2]) < 0.006, "a mediana do diagnostico nao bate com o JSON"
assert "QUEM SEGURA O QUADRO" in diag and "ONDE VAI O TEMPO" in diag
print(f"  diagnostico bate com o JSON: quadro {achado.group(2)} ms, {achado.group(1)} quadros")
