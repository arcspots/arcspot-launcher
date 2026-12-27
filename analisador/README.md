# arcspot-analisar

Lê um `quadro.arcq`, gravado no jogo pela camada, e mostra onde está o trabalho do quadro: quantos desenhos e triângulos vão para cada alvo, o que cada etapa lê, e quem usa o resultado dela. Não precisa do jogo, do Direct3D nem de placa de vídeo.

## Usar

O jeito mais fácil é o botão **Analisar quadro** do launcher. Também dá para usar sozinho.

No Windows, arraste o `quadro.arcq` para cima do `arcspot-analisar.exe`. A página com o relatório abre sozinha. No terminal:

```
arcspot-analisar quadro.arcq [--tempos linha_do_tempo.json] [--html saida.html]
```

O quadro gravado não tem tempos, porque gravar deixa tudo lento. Com uma `linha_do_tempo.json` na mesma pasta, ou no `--tempos`, entram os milissegundos do processador e da placa em cada tipo de alvo. Eles são de outro momento do jogo: compare a coluna de desenhos da medição com a do quadro antes de juntar os dois.

## Compilar

Instale o Rust pelo [rustup](https://rustup.rs) e, nesta pasta:

```
cargo build --release
cargo test
```

O programa sai em `target/release`.

## Como funciona

| Arquivo | O que faz |
|---|---|
| `src/leitor.rs` | Anda pelos blocos do arquivo e pula o conteúdo das texturas |
| `src/formato.rs` | Os números do formato, iguais aos de `camada/gravacao.h` |
| `src/shader.rs` | Lê no código compilado de cada shader quais texturas ele usa |
| `src/quadro.rs` | Refaz os pedidos sem desenhar e liga as etapas umas nas outras |
| `src/tempos.rs` | Lê a linha do tempo |
| `src/texto.rs`, `src/pagina.rs` | O resumo do terminal e a página |

- **Quem usa o quê.** Uma textura ligada só conta como lida se o shader do desenho declara que usa ela. Sem isso, uma sobra de um desenho anterior pareceria uma dependência.
- **Etapas que ninguém usa.** O programa anda do fim do quadro para o começo, a partir da tela e do que este quadro leu do anterior. Uma etapa que não escreve nada de que alguém ainda precise aparece como "ninguém usa". Um quadro só não prova que ela é inútil: o jogo pode usar o resultado dois quadros depois.
- **O que ele não vê.** Se um desenho aparece na tela ou fica escondido atrás de outro. Isso quem responde é o ArcspotRepetir, que redesenha o quadro.
- **Arquivo estragado.** Todo tamanho é conferido antes de reservar memória. Os testes cortam o arquivo em cada byte e trocam cada byte por outros valores. Não há `unsafe`.
