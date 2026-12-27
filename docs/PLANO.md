# Plano técnico: do quadro gravado ao motor próprio

O objetivo final é um motor gráfico próprio para o GTA IV. Mexer nele direto dentro do jogo seria lento e difícil de provar: a cena muda a cada quadro, e um erro derruba o jogo. Por isso a 1.0 tira um quadro de dentro do jogo. Tudo que vem depois é feito e provado nesse quadro, e só então volta para o jogo.

| Versão | O que entra | Situação |
|---|---|---|
| **1.0** | Gravar um quadro e repetir fora do jogo | Um quadro leve do GTA IV (532 desenhos) já se repete em outra placa. Falta um pesado, no mesmo PC do jogo |
| **2.0** | Desenhar o mesmo quadro com menos trabalho | Plano |
| **3.0** | Motor próprio, de Direct3D 9 para Vulkan | Plano |
| **4.0** | Gráficos novos | Plano |

## 1.0: gravar e repetir

### O que é gravado

Um quadro só pode ser redesenhado com tudo que ele usa:

1. **O que já estava na placa** quando o quadro começou: alvos, texturas, shaders, constantes e ajustes.
2. **Os pedidos do jogo**, na ordem em que foram feitos.
3. **Os recursos usados.** Cada um é lido na primeira vez que o quadro usa ele. O que o quadro não usa não entra.
4. **O que sobrou do quadro anterior** nos alvos de desenho. Se o jogo limpa o alvo inteiro antes de usar, ele não é guardado.
5. **O que muda sem passar pelo device.** Um bloco de estado troca vários ajustes de uma vez, por outro objeto. Antes de cada desenho, tudo é lido de novo e comparado com um espelho.
6. **O que o jogo reescreve no meio do quadro.** Buffers dinâmicos são comparados com uma cópia antes de cada desenho, e só os bytes que mudaram vão para o arquivo.
7. **A imagem pronta**, para conferir depois.

### O arquivo

`quadro.arcq` começa com a marca `ARCQUADR` e o número do formato. Depois vem uma fila de blocos, cada um com tipo, tamanho e dados.

| Tipo | O que é |
|---|---|
| 0 a 133 | Um pedido: o número é a posição da função no device do Direct3D 9 |
| 1000 `kRecurso` | Uma textura, um buffer, um alvo ou um shader |
| 1001 `kConteudo` | Os pontos ou bytes dele |
| 1002 `kMudou` | Os bytes que mudaram num buffer |
| 1003 `kComeco` | Antes daqui, ajustes que já estavam na placa; depois, pedidos do jogo |
| 1004 `kImagem` | A imagem que o jogo entregou |
| 1005 `kTexto` | Versão, resolução, API, DLL, mods e avisos |
| 1006 `kFim` | A gravação acabou bem |

O arquivo é escrito aos poucos, porque o jogo tem só 32 bits de memória, e com outro nome até ficar pronto. O leitor confere cada tamanho e cada número antes de usar.

### Como provar que é o mesmo quadro

- **Contra o jogo:** a imagem redesenhada é comparada ponto a ponto com a gravada. O relatório traz a parte de pontos idênticos, a maior diferença e o PSNR.
- **Contra ela mesma:** a primeira e a última repetição têm que dar a mesma imagem. Se não derem, alguma coisa passa de uma repetição para a outra.
- **Sem os pedidos repetidos:** tirar um pedido que não muda nada não pode mudar a imagem.

Se a imagem não bate, os tempos não valem.

### Como o tempo é medido

O quadro é repetido muitas vezes, sem escrever nada em buffers no caminho: cada versão de um buffer reescrito já está pronta na placa. O relatório traz as medianas do processador, da placa e do total. As repetições com e sem os pedidos repetidos se alternam, para o aquecimento da placa não favorecer uma delas.

### Limites conhecidos

- Os tempos não viram FPS. Falta a lógica do jogo e o que ele gasta escrevendo nos buffers.
- Texturas comprimidas que só existem na placa são gravadas sem compressão. A imagem é a mesma, mas elas ocupam mais memória e podem deixar a repetição mais lenta. O relatório avisa.
- A profundidade que sobrou do quadro anterior não pode ser lida no Direct3D 9. Se o quadro depender dela, a imagem sai diferente. O relatório avisa.
- O que não der para guardar aparece no relatório como aviso, e não some calado.

## 2.0: menos trabalho para o mesmo quadro

A gravação de 1920x1080 mostrou o processador segurando o quadro, com uns 9.600 desenhos em cada um. O caminho é pedir menos.

1. **Tirar pedidos que não mudam nada.** O relatório da 1.0 já conta quantos são e mede o quadro sem eles. O DXVK também ignora boa parte deles, então o ganho pode ser pequeno. É a primeira coisa a medir.
2. **Juntar desenhos parecidos** com instâncias: o mesmo objeto, com o mesmo material, em posições diferentes. Para isso é preciso entender em que constantes do shader o jogo põe a posição.
3. **Ordenar desenhos** dentro de uma etapa, só onde a ordem não muda a imagem (sem transparência).
4. **Levar para o jogo**, ao vivo, só o que ganhou tempo no quadro repetido e manteve a imagem.

**Pronta quando:** a imagem continua igual, e o tempo do processador cai no quadro repetido e numa medição dentro do jogo. Se o passo 1 não der ganho mensurável, ele não entra.

## 3.0: motor próprio

1. **Um repetidor em Vulkan.** Lê o mesmo `quadro.arcq` e desenha sem Direct3D 9.
2. **Tradutor de shaders**, do código do Direct3D 9 (shader model 3) para SPIR-V. É a parte mais difícil. O DXVK serve de referência para conferir o resultado.
3. **Estados, texturas e alvos**: as combinações que o GTA IV usa, tiradas dos quadros gravados, e não todas que existem.
4. **Várias threads** gravando comandos, que é o que o Direct3D 9 não deixa fazer.
5. **Dentro do jogo**, atrás de uma opção, com o caminho atual como reserva.

**Pronta quando:** vários quadros gravados em lugares e horas diferentes saem iguais nos dois caminhos, com a camada de validação do Vulkan sem erros.

## 4.0: gráficos novos

Só faz sentido com o motor próprio, que sabe o que cada etapa desenha: sombras melhores, e ampliação temporal, que precisa do movimento de cada ponto entre dois quadros. Cada efeito novo entra com o custo medido no mesmo quadro.

## O próximo passo

Gravar dois ou três quadros no GTA IV, em lugares diferentes, e conferir se a imagem repetida bate. O `quadro.txt` deles decide por onde a 2.0 começa.
