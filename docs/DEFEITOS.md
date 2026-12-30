# Defeitos que já apareceram

O que aconteceu, por que, e o que mudou no projeto por causa disso.

## 1. O launcher pediu para remover a DLL do FusionFix (0.1)

**O que se via:** "Já existe outra d3d9.dll nesta pasta".
**Causa:** a camada entrava com o nome `d3d9.dll`, que é do FusionFix.
**Correção (0.2):** a camada virou um plugin com nome próprio.
**Lição:** antes de usar um nome de arquivo, ver quem já usa.

## 2. O jogo fechava antes do primeiro quadro (0.2 e 0.2.1)

**O que se via:** o jogo fechava sem mensagem. O registro terminava em `QUEDA: codigo c00000fd`, que é pilha esgotada.
**Causa:** trocávamos o `Present` na tabela de funções que o Windows compartilha entre todos os devices. Outro programa criava um device pequeno só para ler a tabela, encontrava a nossa função e se pendurava nela, além de já estar pendurado na verdadeira. Como guardava um único "original", as duas passavam a se chamar sem fim.
**Correção (0.3):** a capa. A tabela do Windows fica intacta.
**Lição:** não somos os únicos dentro do jogo. O caso está em `testes/teste_vigia.cpp`.

## 3. Neblina, céu e luzes piscavam com o painel ligado (0.3)

**O que se via:** em vídeo, o fundo mudava de brilho cerca de 12 vezes por segundo, só com o painel ligado.
**Causa exata: não confirmada.** O painel era desenhado pela placa, e todos os ajustes do jogo eram guardados e devolvidos de uma vez com um bloco de estado.
**Correção (0.3.1):** o painel passou a ser pintado no processador e só copiado. O pisca sumiu.

A 0.3.3 tinha um teste que alternava nove formas de mexer na placa e media a tela. Rodado no jogo, não deu para concluir: na etapa em que não fazíamos nada, 65% dos quadros já tinham um salto de brilho, por causa do movimento da cena.

| Etapa | Quadros com salto | Mudança média |
|---|---|---|
| Nada, só a medição | 65,4% | 2,71 |
| Bloco de estado devolvido | 89,1% | 8,08 |
| Placa desenha, bloco devolve | 66,5% | 4,82 |
| Placa desenha, devolve só o que mudou | 18,0% | 3,04 |

Os números combinam com a suspeita sobre o bloco de estado, mas não provam.

Na 0.4.0, os efeitos passaram a desenhar na placa a cada quadro, guardando e devolvendo só o que mudam. Jogando com eles ligados, nada piscou (confirmado em 17/12/2026). É mais um indício contra o bloco de estado.
**Lição:** um teste desses precisa de uma cena parada, e de conferir o próprio ruído antes de comparar.

## 4. O jogo continuava com a camada antiga (0.3.1 e 0.3.2)

**O que se via:** a versão nova foi compilada, mas nada mudou no jogo.
**Causa:** o launcher só copiava a camada para dentro do jogo quando a caixinha era ligada.
**Correção (0.3.3):** ele compara as duas ao abrir e antes de jogar, atualiza sozinho e mostra qual versão está no jogo.
**Lição:** o que pode ficar desatualizado em silêncio precisa mostrar a própria versão.

## 5. O painel e o menu custavam 1,5 ms por quadro no Vulkan (0.3.1 a 0.6.0)

**O que se via:** a primeira linha do tempo, gravada no Vulkan, mostrou "painel e menu" com 1,2 a 1,5 ms em todo quadro, mais uns 0,9 ms a cada repintura. A medição não pegava isso, porque durante ela o painel some.
**Causa:** cada imagem passava por uma folha criada, copiada e solta no mesmo quadro, duas vezes por quadro. No DirectX 9 isso é barato; no Vulkan (DXVK), criar a folha é caro.
**Correção (0.6.1):** a folha fica guardada e só é reescrita quando a imagem muda, umas 15 vezes por segundo. Some quando o painel ou o menu saem da tela.
**Lição:** medir com a mesma API que o jogador usa, e medir também o que a medição esconde.

## 6. O diagnóstico culpou a placa quando era o processador (0.8.0)

**O que se via:** o `linha_do_tempo.txt` dizia "limite na placa" e "o processador tem folga", com a thread que desenha ocupada em 21,3 dos 21,3 ms do quadro.
**Causa:** duas. O programa testava a placa primeiro e escrevia "tem folga" sem conferir. E o tempo da placa vai da primeira marca à última, então inclui o que ela espera por pedidos: nessa gravação ela aparecia com 20,5 ms, mas a soma das etapas sem espera dava uns 17.
**Correção (0.8.1):** com os dois lados cheios, a gravação inteira decide, pela espera no Present e pelo ritmo dos pedidos. Sem confirmação, o relatório diz que são os dois.
**Lição:** tempo entre duas marcas na placa não é tempo trabalhando. E um relatório não pode afirmar uma folga que não mediu.

## 7. O contador de FPS saía preto no quadro repetido (1.0.0)

**O que se via:** no primeiro quadro gravado no GTA IV, a cena repetida batia com a do jogo, menos o contador de FPS do FusionFix: laranja no jogo, preto na repetição. O log dizia "ajuste mudado por fora do device (bloco de estado) (3)".
**Causa:** o contador troca vários ajustes de uma vez com um bloco de estado. O `Apply` é chamado no bloco, e não no device, então não passava pela tabela da gravação.
**Correção (1.0.1):** antes de cada desenho, a gravação lê todos os ajustes e compara com um espelho do que já anotou. O que mudou por fora entra no arquivo.
**Lição:** vigiar as funções não basta quando existe outro caminho para o mesmo ajuste; é preciso conferir o resultado. O programa de teste agora usa blocos de estado, e falha com a camada antiga.

## 8. A camada pulava os desenhos da imagem errada (1.2.0 a 1.2.2)

**O que se via:** no começo do jogo, o log dizia "o mapa e o de 16x16, com 274 desenhos" e "pulando 125 desenhos por quadro". O mapa do reflexo tem 640x256.
**Causa:** a camada aceitava como mapa a primeira imagem com o formato certo e 50 desenhos num quadro. Achada uma, não trocava enquanto o jogo a usasse.
**Correção (1.2.3):** o mapa precisa ter pelo menos 128 pontos de lado e receber desenhos em 10 quadros seguidos.
**Lição:** quando se reconhece algo pelo jeito, sem saber o nome, dizer no log o que foi escolhido. Foi essa linha que mostrou o erro.

## 9. O motor próprio procurava cada função pelo nome (1.8.0)

**O que se via:** com o motor no jogo, a thread que desenha ficava em 97%. Aqui, o mesmo código gastava cinco vezes menos.
**Causa:** o lugar de cada função numa tabela era achado comparando textos. O g++ fazia essa conta ao compilar; o Visual Studio deixava para fazer com o jogo rodando, umas 50 mil vezes por quadro.
**Correção (1.8.1):** a conta é obrigada a acontecer na compilação. O CI do Windows confere que a lista de nomes não foi parar na DLL.
**Lição:** medir o programa que sai do compilador de quem joga, e não só o daqui.

## 10. Modelos deformados com dois pedaços do mesmo buffer abertos (1.8.0)

**O que se via:** no jogo, imagens que se distorciam. Não era este o defeito que o jogo mostrava: a distorção continuou na 1.8.1 (ver o 11).
**Causa:** o Direct3D 9 deixa abrir um segundo pedaço de um buffer sem fechar o primeiro. O motor guardava só o último, e mandava para a placa uma memória que o jogo ainda ia escrever.
**Correção (1.8.1):** cada pedaço aberto é guardado, e tudo só vai para a placa quando o último fecha.
**Lição:** os quadros gravados não mostram a ordem em que o jogo abre e fecha a memória. Por isso existe agora `testes/real/acaso.cpp`, que sorteia essa ordem e compara com o DXVK.

## 11. O jogo desenha com o buffer ainda aberto (1.8.0 e 1.8.1)

**O que se via:** no quadro gravado no jogo, um triângulo enorme e borrado no alto da tela. Os carros apareciam onde estavam no quadro anterior. O mesmo quadro, repetido fora do jogo, saía certo.
**Causa:** o GTA IV abre um buffer de vértices, escreve e desenha antes de fechar. A gravação lê esse buffer, e a leitura fazia o motor passar a guardar as mudanças numa cópia, que só ia para a placa no fechamento. Uma passagem de tela cheia era desenhada com vértices velhos: fora do triângulo ficava a imagem do quadro anterior. O motor não voltava atrás, então a distorção seguia depois da gravação.
**Correção (1.8.2):** esses buffers moram sempre na memória que a placa lê direto, como no DXVK. Se o jogo reescreve um que ainda está em uso, ele ganha outro pedaço, com o mesmo conteúdo. No jogo, a distorção sumiu.
**Lição:** quando a imagem ao vivo e a repetida diferem, comparar também com a do quadro anterior. Foi a posição dos carros que mostrou o que estava velho.
