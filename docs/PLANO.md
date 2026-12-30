# Plano técnico: do quadro gravado ao motor próprio

O objetivo final é um motor gráfico próprio para o GTA IV. Mexer nele direto dentro do jogo seria lento e difícil de provar: a cena muda a cada quadro, e um erro derruba o jogo. Por isso a 1.0 tira um quadro de dentro do jogo. Tudo que vem depois é feito e provado nesse quadro, e só então volta para o jogo.

| Versão | O que entra | Situação |
|---|---|---|
| **1.0** | Gravar um quadro e repetir fora do jogo | **Pronta.** Um quadro da rua (6.706 desenhos) se repete no PC do jogo com 100% dos pontos idênticos |
| **2.0** | Desenhar o mesmo quadro com menos trabalho | Em andamento: o reflexo da água já pode ser pulado |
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
- Se a placa não devolver os blocos das texturas comprimidas, elas são gravadas abertas, de 4 a 8 vezes maiores. No DXVK e no Wine ela devolve. O relatório avisa.
- A profundidade que sobrou do quadro anterior não pode ser lida no Direct3D 9. Se o quadro depender dela, a imagem sai diferente. O relatório avisa.
- O que não der para guardar aparece no relatório como aviso, e não some calado.

## 2.0: menos trabalho para o mesmo quadro

O processador segura o quadro, então o caminho é pedir menos. O primeiro quadro gravado na rua (6.706 desenhos, 41.112 pedidos, 1920x1080) mostrou onde vale a pena mexer:

| Ideia | O que o quadro mostrou |
|---|---|
| Tirar pedidos que não mudam nada | Só 3,7% dos pedidos, e 0,08 ms de 2,54 ms no PC do jogo. Não ajuda |
| Juntar desenhos iguais, um atrás do outro ou não | Só 150 de 6.207 desenhos indexados (2,4%) têm a mesma geometria, o mesmo material e os mesmos ajustes. Quase não ajuda |
| Os quatro mapas de sombra, de 256x256 cada | 3.099 desenhos indexados, metade do quadro, para imagens bem pequenas. Sem eles, 9,5% dos pontos mudam: são sombras de verdade |
| O mapa de 640x256, que é o reflexo da água | 1.156 desenhos indexados. Sem eles, a imagem deste quadro não muda: só um ponto, em 1/255 |

Numa linha do tempo gravada na rua, as sombras levaram 3,8 ms e o reflexo 2,9 ms dos 17,0 ms do processador. 

Repetido no PC do jogo, sem a lógica dele, o quadro ainda ocupa a placa por 17,2 ms. Então os dois lados estão perto do limite, e o que só aliviar o processador não basta: cada passo precisa tirar trabalho dos dois. Pular desenhos faz isso. A ordem é:

1. **Não desenhar o reflexo quando nada o mostra.** Entrou na 1.2.0, desligado de fábrica; falta medir no jogo. O mapa de 640x256 é lido por um shader só, o da água. No quadro da rua, a água é desenhada 241 vezes e nenhum ponto dela aparece. Num quadro de frente para o mar, a placa conta 236 mil pontos. É essa conta que a camada usa: 30 quadros seguidos com zero, e os desenhos do mapa são pulados. Os dois quadros, repetidos com a camada no meio, deram a mesma imagem.
2. **Cortar das sombras o que fica fora do mapa.** Nos dois quadros estudados, 64% (rua) e 50% (carro e mar) dos desenhos de sombra não pintam nenhum ponto, e sem eles a imagem só muda no arredondamento. Uma caixa em volta de cada malha, projetada com as matrizes do próprio desenho, reconhece antes de desenhar 1.158 dos 3.103 desenhos da rua e 257 dos 1.092 do outro quadro, sem errar nenhum. Cortar também o que é menor que um ponto acrescentaria só 70 e 36. Entrou na 1.3.0, desligado de fábrica: com uma folga de dois pontos na borda, pula 1.127 e 206. Um terceiro quadro, numa rua mais cheia (9.505 desenhos, 6.107 deles de sombra), mostrou que ali muitos objetos cabem entre dois pontos do mapa. A 1.3.1 pula esses também: 1.220, 251 e 1.510 desenhos nos três quadros, com a mesma imagem. Medido no jogo, a 33 FPS e sem espera pela placa: 29,28 ms pulando e 29,17 ms desenhando tudo, mais rápido em 15 de 32 trocas. Não há ganho. Só a conta das caixas de 6.107 desenhos levou uns 0,6 ms aqui, perto do que se economiza. Pela regra do fim desta seção, fica desligado de fábrica.
3. **O mesmo para as sombras distantes:** atualizar em quadros alternados.

Isso muda um pouco a imagem, então cada passo vira uma opção que se desliga, com a diferença medida ponto a ponto no quadro repetido.

Aquela medição também muda a ordem do trabalho. O quadro da rua inteiro, repetido no mesmo PC sem o jogo, usa 2,5 ms de processador na thread que desenha; no jogo, um quadro ali leva 29 ms. A maior parte desse tempo não parece ser dos desenhos (são lugares diferentes, então é uma estimativa). A 1.5.0 mede quem usa o processador, para saber se é a thread que desenha, outra thread do jogo ou outro programa.

**Pronta quando:** o tempo do processador cai no quadro repetido e numa medição dentro do jogo, e a diferença na imagem não se nota jogando. O que não der ganho mensurável não entra.

## 3.0: motor próprio

1. **Um repetidor em Vulkan.** Lê o mesmo `quadro.arcq` e desenha sem Direct3D 9.
2. **Tradutor de shaders**, do código do Direct3D 9 (shader model 3) para SPIR-V. É a parte mais difícil. O DXVK serve de referência para conferir o resultado.
3. **Estados, texturas e alvos**: as combinações que o GTA IV usa, tiradas dos quadros gravados, e não todas que existem.
4. **Várias threads** gravando comandos, que é o que o Direct3D 9 não deixa fazer.
5. **Dentro do jogo**, atrás de uma opção, com o caminho atual como reserva.

O começo entrou na 1.6.0, na pasta `motor`: os passos 1, 2 e 3 para quadros gravados. Os cinco quadros do jogo têm 809 shaders, contando os repetidos, todos do modelo 3, e todos passam pelo tradutor e pelo validador do SPIR-V. Cada quadro sai inteiro, sem reclamação da camada de conferência do Vulkan. Na mesma placa simulada, a 1.6.1 fica a no máximo 4 em 255 do DXVK em cinco quadros (0, 2, 4, 3 e 1).

Na GTX 1050, a 1.6.0 levou 28,0 ms no quadro pesado contra 25,0 do Direct3D 9 pelo DXVK, e 12,6 contra 12,5 num apartamento. O processador do motor gastou 10,4 ms no pesado. Ele mandava 2 KB de números por desenho, quase todos sem uso, e repetia pedidos ao driver; a 1.6.1 corta isso, e na mesma placa ficou em 19,0 ms contra 17,9 numa rua de dia com 7.745 desenhos (processador: 6,7 ms). O DXVK usa uma segunda thread que não entra na conta dele, então o que vale comparar é o total.

Duas lições. A primeira: tudo saía 1/128 de ponto fora do lugar, porque o motor usava um pouco menos que meio ponto onde o Direct3D 9 pede meio ponto exato. Num desenho não se vê, mas cada passagem de tela cheia soma o erro, e as bordas mudavam. A segunda: o motor primeiro saiu mais claro que o jogo. Quando o vértice já vem em pontos da tela, o Direct3D 9 ignora o shader de vértices ligado, e o jogo faz isso em passagens de tela cheia. O motor rodava o shader, e elas não pintavam nada.

Uma medição no jogo (29/12/2026, versão 1.5.0, Vulkan, 1920x1080, sem efeitos) ajuda a dizer o que o motor precisa atacar: 40 FPS, espera de 0,01 ms na entrega, a thread que desenha trabalhando 89% do tempo e a `dxvk-cs`, que transforma os pedidos em Vulkan, 90% de um núcleo. As duas estão quase cheias ao mesmo tempo. Trocar só a parte do DXVK não basta se a lógica do jogo continuar segurando a primeira; por isso o ganho só vai ser prometido depois de medido.

Outra medição, 39 minutos depois, provavelmente em outra cena (1.6.0, com efeitos), mostrou o contrário: 49 FPS, a thread que desenha em 36%, a `dxvk-cs` em 31% e nenhuma thread cheia. Ali quem desenha passa a maior parte do quadro esperando, fora do `Present`, e a medição não diz por quem. Pode ser outra thread do jogo ou a placa. Nessa cena, aliviar a `dxvk-cs` deve render pouco. Falta uma linha do tempo no mesmo lugar para saber.

A linha do tempo de 29/12/2026, 22:42 (1.6.1, 30 FPS, 15.911 desenhos por quadro) dá o teto do ganho. A thread que desenha trabalha 31,5 ms por quadro. No máximo 13,9 ms são dentro do Direct3D e do DXVK, já com o custo de medir, e é isso que o motor pode diminuir. Uns 16 ms são do próprio jogo, entre um pedido e outro. A placa precisa de uns 25,5 ms, então nem um motor de custo zero passaria de uns 39 FPS ali.

O passo 4 entrou na 1.7.0. Uma thread anda pelos pedidos só para saber o estado e, a cada 600 desenhos mais ou menos, entrega uma fatia para outra gravar, com comandos e memória só dela. É o desenho que serve dentro do jogo: a thread do jogo só anota, e as outras gravam. Na GTX 1050, numa rua com 10.353 desenhos (99 repetições), o total ficou em 18,8 ms com quatro núcleos, contra 21,9 com um e 21,5 do Direct3D 9 pelo DXVK: 12% a menos. Em 99,98% dos pontos a imagem fica a até 2 em 255.

O passo 5 entrou na 1.8.0, desligado de fábrica. O motor virou uma DLL que faz o papel do Direct3D 9, em vez de um atalho por dentro da camada. Assim a mesma peça roda no jogo, nos jogos de teste e no Repetir quadro, e a resposta certa é sempre a do DXVK. Os seis quadros gravados saem iguais por ela, e um jogo de teste que mexe em tudo no meio do quadro recebe as mesmas respostas. Aqui, na thread que desenha, os 9.505 desenhos do quadro pesado custam 1,8 ms pela DLL e 3,9 pelo DXVK.

Outra linha do tempo, de 30/12/2026 às 05:09 (1.7.0, 43,5 FPS, 10.567 desenhos por quadro), dá 22,4 ms na thread que desenha, no máximo 9,4 deles dentro do Direct3D e do DXVK, e uns 19 ms de placa. O teto ali é de uns 52 FPS.

A primeira vez no GTA IV foi em 30/12/2026, com a 1.8.0. O motor abriu e foi até o fim, mas a imagem saiu distorcida e o jogo ficou em 32,8 FPS, com a thread que desenha em 97%. Dois defeitos explicam o que dá para explicar daqui, e estão em `DEFEITOS.md` (9 e 10). A 1.8.1 corrige os dois.

A segunda vez, com a 1.8.1, foi a 47,6 FPS, com a thread que desenha em 49% e o limite na placa. A imagem ainda saía distorcida, e o quadro gravado mostrou o motivo (defeito 11), corrigido na 1.8.2.

A terceira vez, com a 1.8.2, saiu sem distorção, com travadinhas. A 1.8.3 anota os pipelines que o jogo usa e os prepara no carregamento da próxima vez, como o DXVK antigo fazia com o cache de estados. O `motor.log` diz, para cada quadro lento, se havia material novo por perto.

Falta ver no jogo se as travadas eram isso, e medir com o F9 no mesmo lugar, com e sem o motor. Também falta o antisserrilhado (MSAA).

**Pronta quando:** vários quadros gravados em lugares e horas diferentes saem iguais nos dois caminhos, com a camada de validação do Vulkan sem erros.

## 4.0: gráficos novos

Só faz sentido com o motor próprio, que sabe o que cada etapa desenha: sombras melhores, e ampliação temporal, que precisa do movimento de cada ponto entre dois quadros. Cada efeito novo entra com o custo medido no mesmo quadro.

## O que já foi medido e o próximo passo

No PC do jogo, o quadro da rua repetido leva 17,59 ms. Sem os desenhos do reflexo, 1,77 ms a menos (10%), e a imagem não muda. Sem os das quatro sombras, 1,89 ms a menos (11%), mas 9,5% dos pontos mudam. Sem os dois, 3,47 ms (20%).

Dentro do jogo, com o vsync segurando em 60 FPS, alternar com e sem o reflexo mudou em 0,7 ms o trabalho do processador fora do `Present`, de 6,7 ms por quadro (980 desenhos pulados, 183 trocas, 163 para o mesmo lado). O FPS não mudou, porque o limite ali era o monitor. Num lugar pesado, a 42 FPS e com a placa de vídeo no limite (6,3 ms de espera no `Present`), pular o reflexo encurtou o quadro em 0,42 ms de 23,9 (22 de 27 trocas). Depois, um quadro com água perto de prédios diz se dá para atualizar o reflexo em quadros alternados.
