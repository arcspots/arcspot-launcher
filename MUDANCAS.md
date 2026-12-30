# Mudanças

## 1.8.3

- **Imagens distorcidas do motor próprio: resolvidas no jogo com a 1.8.2.** Sobraram travadinhas, e esta versão ataca a causa mais provável delas.
- **O motor lembra dos materiais.** Antes, cada combinação nova de shaders era preparada na hora, com o desenho esperando. Agora elas ficam anotadas em `arcspot\motor_materiais.bin`, e na próxima vez que o jogo abre são preparadas durante o carregamento. A primeira sessão ainda aprende. Um arquivo cortado, estragado ou de outra placa de vídeo é ignorado e recomeça.
- Materiais diferentes são preparados ao mesmo tempo, em vez de um por vez.
- O `motor.log` anota cada quadro bem mais lento que os vizinhos e o que o motor fez neles, para saber se a travada foi do motor ou não.
- Medido aqui, com um quadro gravado e a placa simulada: de 145 materiais preparados na hora para nenhum, com a mesma imagem. Falta ver no jogo quanto isso tira das travadas.

## 1.8.2

- **Corrigida a causa das imagens distorcidas do motor próprio**, vista num quadro gravado no jogo com a 1.8.1: o GTA IV desenha com um buffer que ainda está escrevendo. Depois de uma gravação de quadro, o motor só mandava esse buffer para a placa quando o jogo o fechava, e o desenho saía com vértices velhos. Falta confirmar no jogo.
- Gravar um quadro não deixa mais cópias dos modelos na memória do jogo.
- O teste do jogo sorteado agora também desenha com o buffer aberto.
- Medido no GTA IV com a 1.8.1 e o motor próprio: 47,6 FPS, 1% low de 41,4, com a thread que desenha em 49% do tempo. Não há medição sem o motor no mesmo lugar, então isso ainda não diz o ganho.

## 1.8.1

- **O motor próprio rodou dentro do GTA IV pela primeira vez, com a 1.8.0**, do começo ao fim da sessão, mas com imagens distorcidas e a 32,8 FPS, com o processador no limite. Esta versão corrige o que foi achado a partir daí. As correções ainda não foram testadas no jogo.
- Corrigido um defeito que deforma modelos: quando o jogo abria dois pedaços do mesmo buffer ao mesmo tempo, o motor mandava um deles para a placa antes de o jogo terminar de escrever. É a causa mais provável das distorções, ainda sem confirmação. O `motor.log` agora anota se o jogo faz isso.
- Corrigida a lentidão do motor compilado no Visual Studio: a cada pedido do jogo ele procurava o nome da função numa lista. No quadro pesado, aqui, a versão do Visual Studio gastava 9,6 ms na thread que desenha, e a mesma conta sem a busca gasta 1,9.
- O motor entende a instrução que sai de uma repetição pelo meio, usada pelo antisserrilhado SMAA do FusionFix.
- Quadros gravados com o motor ligado saíam com texturas pretas, e a repetição ficava preta. Corrigido. Os que já foram gravados assim continuam pretos.
- Teste novo: um jogo que sorteia milhares de pedidos por quadro e precisa sair igual ao DXVK.

## 1.8.0

- **O motor próprio pode entrar no jogo.** A nova `arcspot_motor.dll` faz o papel do Direct3D 9 e desenha direto no Vulkan, sem o DXVK. A opção **Motor próprio (experimental)** fica no launcher e vem desligada. Ainda não foi testada dentro do GTA IV.
- O caminho de sempre fica de reserva. Se o motor não abrir, o jogo segue pelo DXVK. Se ele parar no meio, um aviso explica, o jogo fecha e a opção se desliga. Se o jogo fechar antes de 600 quadros com o motor, a próxima vez já abre do jeito de sempre.
- O motivo de qualquer falha, e o que o motor ainda não sabe fazer, ficam em `arcspot\motor.log`.
- Medido na GTX 1050 com a 1.7.0, numa rua com 10.353 desenhos: 18,8 ms pelo motor com quatro núcleos e 21,5 pelo Direct3D 9 com o DXVK. É a primeira vez que o motor sai na frente. É um quadro repetido fora do jogo, então não vira FPS direto.

## 1.7.0

- O motor próprio reparte o quadro entre vários núcleos: uma thread anda pelos pedidos e anota o estado, e as outras gravam os comandos em fatias de uns 600 desenhos. Nos seis quadros gravados, a imagem sai igual à de um núcleo só. Quadros com menos de 1.800 desenhos continuam num núcleo, porque repartir custaria mais do que rende.
- O **Repetir quadro** mede os três caminhos alternados: Direct3D 9, motor com um núcleo e motor com vários. O ganho na GTX 1050 ainda não foi medido.
- Medido na GTX 1050 com a 1.6.1, numa rua de dia com 7.745 desenhos: 19,0 ms pelo motor e 17,9 pelo Direct3D 9.

## 1.6.1

- O motor próprio agora desenha igual ao DXVK: nos cinco quadros gravados, na mesma placa simulada, nenhum ponto difere mais que 4 em 255. Antes, tudo saía 1/128 de ponto fora do lugar. O erro se somava a cada passagem de tela cheia e aparecia nas bordas.
- O motor trabalha menos por desenho: manda só os números que cada shader lê (de 19,9 para 5,2 MB no quadro pesado) e só pede ao driver o que mudou. O ganho na GTX 1050 ainda não foi medido.
- A repetição pelo Direct3D 9 fecha cada quadro. Sem isso, o DXVK guardava a memória dos comandos de cada repetição, e nos quadros pesados ela podia parar no meio.
- O `quadro.txt` diz a versão que repetiu, a data, se parou antes do fim e quanto do processador é a conta do motor.

## 1.6.0

- Começo do motor próprio (3.0): o **Repetir quadro** agora também desenha o quadro gravado direto no Vulkan, sem Direct3D no caminho. O `quadro.txt` ganha a parte **O motor proprio**, com a imagem comparada e o tempo dos dois caminhos, medidos alternados. A imagem dele fica em `quadro_motor.png`.
- Precisa de uma placa com Vulkan 1.3 e driver atualizado. Sem isso, o resto do **Repetir quadro** funciona igual, e o `quadro.txt` diz o motivo.
- Ainda é só fora do jogo: dentro dele nada muda.
- README reorganizado, com o estado de cada parte e o caminho até o Vulkan próprio.

## 1.5.0

- O F9 também diz quem usou o processador durante a medição: quanto o jogo e os outros programas ocuparam, quanto a thread que desenha trabalhou e quais outras threads do jogo pesam. O resumo vai para o `camada.log`, e a lista inteira para o `processador.txt`.
- Medido no jogo, a 33 FPS e com a placa de vídeo folgada: o **PULAR SOMBRAS** não muda o FPS. Ele continua no menu, desligado de fábrica.

## 1.4.0

- Botão **Analisar quadro** no launcher. Ele abre uma página com o que o quadro gravado tem dentro: quantos desenhos e triângulos vão para cada imagem, o que cada etapa lê e quem usa o resultado dela. Quem faz a conta é o analisador em Rust, da pasta `analisador`, que agora vem pronto no zip.

## 1.3.1

- **PULAR SOMBRAS** também pula os objetos que caem dentro do mapa mas são pequenos demais para pintar um ponto dele. A imagem continua a mesma.

## 1.3.0

- **PULAR SOMBRAS**, no fim do menu do jogo. Muitos objetos são desenhados nos mapas de sombra sem pintar nenhum ponto, porque caem inteiros para fora deles. A camada descobre isso antes de desenhar, com uma caixa em volta de cada malha, e pula esses desenhos. Vem desligado.
- O F9 compara com e sem ele, como já fazia com o reflexo. Com os dois ligados, compara só as sombras.

## 1.2.3

- Corrigido: no começo do jogo, o **PULAR REFLEXO** podia escolher uma imagem de 16x16 no lugar do mapa do reflexo, pular os desenhos dela e não procurar mais. Agora o mapa precisa ter pelo menos 128 pontos de lado e ser desenhado em 10 quadros seguidos.
- O menu mostra quantos desenhos estão sendo pulados.

## 1.2.2

- A comparação do reflexo com o F9 também desconta a espera no `Present`. Com o vsync segurando em 60 FPS, os dois jeitos dão o mesmo tempo de quadro, e a diferença só aparece aí.

## 1.2.1

- Com o **PULAR REFLEXO** ligado, o F9 alterna sozinho blocos de quadros com e sem o reflexo, e diz no fim se pular ajuda e quanto. Duas medições separadas variam mais que essa diferença.

## 1.2.0

- **PULAR REFLEXO**, a primeira parte da 2.0, no fim do menu do jogo. Quando nenhuma água aparece na tela, a camada pula os desenhos do reflexo dela. Quando a água aparece, tudo volta a ser desenhado. Vem desligado.
- As medições feitas com ele saem marcadas com "+ Sem reflexo".

## 1.1.0

- **Repetir quadro** mede também quanto pesam as etapas com muitos desenhos em imagens pequenas, como as sombras e o reflexo: o tempo do quadro sem elas e quanto a imagem muda. É a medida que decide a 2.0.

## 1.0.2

- O quadro gravado fica bem menor: as texturas comprimidas vão para o arquivo como estão na placa, e não mais abertas. Na rua, um quadro da 1.0.1 passava de 900 MB. Antes de confiar nesse caminho, a gravação prova ele com uma textura própria; se a placa não deixar, volta ao jeito antigo e avisa.

## 1.0.1

- O quadro gravado leva também os ajustes que mudam por blocos de estado. No primeiro quadro gravado no GTA IV, o contador de FPS do FusionFix saía preto em vez de laranja.

## 1.0.0

- Gravar quadro (última linha do menu): a camada guarda um quadro inteiro do jogo em `quadro.arcq`: cada pedido ao Direct3D, na ordem, com as texturas, os vértices, os shaders e o que já estava na placa. O jogo para por alguns segundos, só nesse quadro.
- `ArcspotRepetir.exe`: um programa novo que redesenha esse quadro fora do jogo, compara a imagem ponto a ponto com a original e mede o processador e a placa, muitas vezes seguidas. O botão **Repetir quadro** do launcher abre ele.
- O relatório conta os pedidos que não mudam nada e mede o quadro também sem eles.
- Um teste novo roda a gravação e a repetição com um Direct3D 9 de verdade, no Wine e no DXVK.
- O plano das próximas versões está em `docs/PLANO.md`.

## 0.8.1

- O diagnóstico acerta quando a placa e o processador parecem cheios ao mesmo tempo. Antes ele escolhia a placa e ainda dizia que o processador tinha folga.
- O tempo da placa inclui o que ela espera por pedidos do processador. O diagnóstico agora estima quanto ela precisaria sem essa espera e diz quem segura o quadro. Quando não dá para separar, diz que são os dois.
- Os testes usam também a gravação do GTA IV em que o erro apareceu.

## 0.8.0

- Diagnóstico automático: ao salvar a linha do tempo, a camada grava `linha_do_tempo.txt` dizendo quem segura o quadro (a placa, o processador ou a tela), os engasgos e onde vai o tempo por alvo de desenho. O veredito aparece no aviso.
- Os avisos do painel ficam também no `camada.log`.
- Os testes do diagnóstico usam duas linhas do tempo gravadas no GTA IV de verdade (`testes/dados`).

## 0.7.0

- Escala de resolução: com o jogo em tela cheia numa resolução menor, a camada amplia a imagem para o monitor. Liga no launcher.
- A ampliação usa a curva de Catmull-Rom, na mesma passada dos efeitos. Se ela falhar, a placa amplia sozinha.
- O painel mostra a escala e quanto ela custa na placa. As medições saem com "+ Escala" e com a resolução em que o jogo desenhou.
- Os testes conferem se os shaders compilam, quando o glslang está instalado.

## 0.6.1

- O painel e o menu ficaram bem mais leves no Vulkan: custavam uns 1,5 ms por quadro, porque a camada criava uma folha nova a cada quadro. Agora a folha fica guardada e só é reescrita quando a imagem muda.

## 0.6.0

- Linha do tempo (última linha do menu): grava uns 5 segundos de jogo em `linha_do_tempo.json`, para abrir no Perfetto. Mostra cada quadro etapa por etapa, no processador e na placa, a camada, a espera no `Present` e as outras threads do jogo.
- O raio-x mostra a espera no `Present` e quantas chamadas vieram de outras threads.
- O raio-x cronometra também a criação de texturas, buffers e shaders: 39 funções com relógio.

## 0.5.0

- Raio-x (última linha do menu): quantas chamadas e desenhos o jogo faz por quadro, e quanto tempo o processador passa dentro do DirectX.
- O raio-x grava `raio_x.txt` com cada função que o jogo usou, e entra nas medições.
- Desligado, não custa nada.

## 0.4.1

- O FPS grande do painel olha só o último segundo, e não some numa travada de 5 segundos atrás.
- Cada medição grava quanto a camada gastou do processador e os efeitos da placa, também quadro a quadro.
- Medição em que os efeitos foram ligados ou desligados no meio sai como "+ Efeitos em parte".
- O `medicoes.csv` antigo ganha as colunas novas sem perder nenhuma linha.

## 0.4.0

- Efeitos próprios: nitidez, brilho, contraste e saturação. Vêm desligados.
- Menu dentro do jogo (F7), que salva o que você escolher.
- O painel mostra quanto os efeitos gastam da placa de vídeo.
- Medições feitas com os efeitos saem marcadas.
- O painel agora é sempre copiado, inclusive com a tela em 10 bits por cor.
- Saiu o teste do pisca, que usava a F7.
- Projeto separado em partes, com testes e documentação.

## 0.3.3

- O launcher atualiza sozinho a camada que está dentro do jogo, e mostra a versão.

## 0.3.1 e 0.3.2

- O painel passou a ser copiado para a tela. A neblina e o céu pararam de piscar.
- Teste para achar a causa do pisca.

## 0.3

- A camada usa um objeto próprio. O jogo parou de fechar no primeiro quadro.

## 0.2

- A camada virou um plugin do FusionFix.
- Registro do que acontece e de quedas.

## 0.1

- Launcher, painel de FPS, medições e mods ligados e desligados pela janela.
