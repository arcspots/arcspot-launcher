# Manual do ARCSPOT Launcher

[English overview](../README.md)

Launcher e camada gráfica próprios para o **GTA IV** (Complete Edition, versão da Steam). A camada fica entre o jogo e o DirectX. Ela aplica efeitos na imagem, mostra um painel de desempenho, grava medições, tira um raio-x de como o jogo usa o DirectX, grava uma linha do tempo de cada quadro e guarda um quadro inteiro para redesenhar fora do jogo.

Não contém nenhum arquivo do jogo e não troca nenhum: entra como um plugin carregado pelo [FusionFix](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix). Use só na cópia de um jogador. O launcher recusa a pasta que tiver o `GTRFClient.asi`, para não mexer no multiplayer.

## Compilar

Dê dois cliques em `compilar.bat`. Precisa do Visual Studio com "Desenvolvimento para desktop com C++". O resultado sai na pasta `pronto`.

## Usar

Precisa do FusionFix instalado no jogo.

1. O `compilar.bat` abre o launcher no fim. Depois, use `pronto\ArcspotLauncher.exe`. Se ele não achar o jogo, clique em **Trocar pasta**.
2. Ligue **Painel de FPS e efeitos**.
3. Clique em **JOGAR**.

| No jogo | |
|---|---|
| **F7** | Abre e fecha o menu (efeitos, raio-x, linha do tempo, gravar quadro, pular reflexo e pular sombras) |
| **F6** | No menu: desce uma linha |
| **F4** e **F5** | No menu: menos e mais. Segurar vai mais rápido |
| **F8** | Mostra e esconde o painel |
| **F9** | Começa a medir; aperte de novo para terminar e salvar |

As teclas mudam em `arcspot\arcspot.ini`, dentro da pasta do jogo.

## Efeitos

Vêm desligados. Mexer em qualquer um deles liga todos, e a primeira linha do menu desliga. O que você escolher fica salvo para a próxima vez.

| Efeito | De | Até | O que faz |
|---|---|---|---|
| Nitidez | 0 | 100 | Realça os detalhes, menos onde já há muito contraste |
| Brilho | -100 | 100 | Clareia ou escurece o meio, sem estourar o branco nem lavar o preto |
| Contraste | -100 | 100 | Separa mais ou menos o claro do escuro |
| Saturação | -100 | 100 | Cor mais ou menos forte; em -100 fica preto e branco |

Com tudo em zero, a imagem é exatamente a do jogo.

| Sem efeitos | Com efeitos (70, 40, 10 e 5) |
|---|---|
| ![Uma rua do GTA IV sem os efeitos](imagens/sem-efeitos.jpg) | ![A mesma rua com os efeitos, mais clara e nítida](imagens/com-efeitos.jpg) |

As fotos são de partidas diferentes, com outro trânsito e outras opções ligadas. Servem para comparar a imagem, não o FPS.

## Escala de resolução

O jogo desenha numa resolução menor, e a camada amplia a imagem para o tamanho do monitor. A placa de vídeo trabalha menos nas etapas de tela cheia, que são as mais pesadas dela no GTA IV.

1. No launcher, ligue **Ampliar resolução menor para a tela**.
2. No jogo, deixe em **tela cheia**: desligue o modo janela e o modo sem bordas do FusionFix.
3. Escolha uma resolução menor nas opções do jogo, como 1600x900 ou 1280x720.

O monitor fica na resolução dele. O painel mostra **ESCALA 1600X900 > 1920X1080** e quanto a ampliação custa na placa. A ampliação usa a curva de Catmull-Rom, mais nítida que a ampliação comum. Com os efeitos ligados, a mesma passada aplica os dois; a nitidez ajuda a imagem ampliada.

Só funciona em tela cheia. Em janela, o GTA IV tira o tamanho do quadro do tamanho da janela, e aumentar a janela faria ele voltar a desenhar na resolução do monitor. Nesse caso o `camada.log` diz `escala: nao amplia` e o motivo.

Escolha uma resolução com o mesmo formato do monitor (16:9 num monitor 16:9). Outro formato sai esticado.

As medições feitas assim saem com "+ Escala" e com a resolução em que o jogo desenhou.

## Raio-x

No menu: F7, F6 até **RAIO-X** e F5. Com ele ligado, o painel ganha duas linhas:

- **Chamadas e desenhos:** quantas vezes por quadro o jogo chamou o DirectX, e quantas dessas foram pedidos de desenho.
- **Dentro do DirectX:** quanto tempo do quadro o processador passou dentro do DirectX, e quanto isso é do quadro.

Ao desligar, ou ao terminar uma medição com ele ligado, a camada grava `arcspot\raio_x.txt`: cada função que o jogo usou, quantas vezes por quadro e quanto tempo cada uma levou. É o mapa do que um motor próprio teria que traduzir. O arquivo também traz a espera no `Present` e quantas chamadas vieram de outras threads do jogo (as que carregam a cidade enquanto você anda).

Desligado, não custa nada. Ligado, pesa um pouco no processador, então compare medições com raio-x só com outras que também tiveram. Elas saem marcadas com "+ Raio-X".

O tempo "dentro do DirectX" soma só as 39 funções com relógio: desenhos, ajustes da placa, constantes dos shaders, criação de texturas, buffers e shaders, e parecidas. As outras são só contadas. Travar e escrever em texturas e buffers não entra, porque essas chamadas vão para outros objetos e não para o device.

## Linha do tempo

Mostra para onde vai cada milissegundo de um quadro: o que é lógica do jogo, cada etapa de desenho, a nossa camada, a espera no `Present`, a placa de vídeo e as outras threads do jogo.

1. No jogo: F7, F6 até **LINHA DO TEMPO** e F5.
2. Ande ou dirija normalmente. A camada grava 300 quadros ou 5 segundos, o que vier primeiro, e avisa quando salvar.
3. Abra [ui.perfetto.dev](https://ui.perfetto.dev) no navegador, clique em **Open trace file** e escolha `arcspot\linha_do_tempo.json`. O arquivo é lido no seu computador e não é enviado.

No Perfetto, W e S aproximam e afastam, A e D andam para os lados. Clicar num trecho mostra os números dele embaixo.

| Linha | O que aparece |
|---|---|
| **thread que desenha** | Cada quadro, e dentro dele: **jogo**, com as etapas; **camada ARCSPOT**, com teclas, efeitos e painel; e **Present (espera)** |
| **placa de video** | Quanto cada etapa levou na placa. O tempo é exato; a posição na linha é aproximada, porque o relógio da placa não é o do processador |
| **outra thread do jogo** | Chamadas ao DirectX feitas fora da thread que desenha, com a hora e a duração |

Uma etapa é o trecho entre duas trocas do alvo de desenho. O nome diz o tamanho e o formato do alvo: um 1024x1024 R32F, por exemplo, costuma ser sombra. O espaço dentro de **jogo** antes da primeira etapa é a lógica do jogo, antes de ele pedir qualquer coisa ao DirectX.

Para gravar, a linha do tempo liga o raio-x sozinha e desliga no fim. Trocar a resolução no meio cancela a gravação.

### O diagnóstico

Junto com a linha do tempo, a camada grava `arcspot\linha_do_tempo.txt`, que dá para abrir no Bloco de Notas, e mostra o veredito no aviso do painel:

| Aviso | Quer dizer | O que ajuda |
|---|---|---|
| **LIMITE NA PLACA** | A placa de vídeo ocupa quase o quadro inteiro | Menos resolução (a escala), menos efeitos de tela |
| **LIMITE NO PROCESSADOR** | A thread que desenha trabalha quase o quadro inteiro | Menos desenhos (distância de visão, sombras), o Vulkan |
| **LIMITE NOS DOIS** | Os dois parecem cheios, e a gravação não separa um do outro | Gravar de novo com menos resolução: se o FPS subir, era a placa |
| **LIMITE NA TELA** | Ninguém está cheio: o quadro espera o vsync ou um limitador | Dá para subir a qualidade ou a resolução |
| **ESPERA NO PRESENT** | Sem o tempo da placa, não dá para separar placa e tela | |

O arquivo traz também os tempos do quadro (medianas), os engasgos e onde cada um foi parar, e uma tabela com o que cada alvo de desenho custa no processador e na placa.

## Gravar um quadro e repetir fora do jogo

Guarda um quadro inteiro do GTA IV e redesenha ele sem o jogo. Serve para medir uma mudança sempre com a mesma cena, o que dentro do jogo não dá para fazer.

1. No jogo, pare num lugar pesado. F7, F6 até **GRAVAR QUADRO** e F5.
2. O jogo para por alguns segundos e depois avisa **QUADRO SALVO**.
3. Feche o jogo, para os dois não dividirem a placa.
4. No launcher, clique em **Repetir quadro**.

O resultado sai na pasta `arcspot`:

- **`quadro.txt`:** se a imagem saiu igual à do jogo, quanto tempo o quadro leva no processador e na placa, e quantos pedidos não mudam nada.
- **`quadro_jogo.png` e `quadro_repetido.png`:** a imagem do jogo e a redesenhada.
- **`quadro_diferenca.png`:** preta onde as duas são iguais.
- **`quadro_motor.png`:** o mesmo quadro desenhado pelo motor próprio, direto no Vulkan. A parte **O motor proprio** do `quadro.txt` compara a imagem e o tempo dele com os do Direct3D 9.

| Imagem | Quer dizer |
|---|---|
| **IDENTICA** | Todos os pontos são iguais |
| **IGUAL (so arredondamento)** ou **QUASE IGUAL** | Diferenças pequenas demais para ver |
| **DIFERENTE** | Algo não foi gravado ou repetido direito. O `quadro.txt` diz o que se sabe; as medidas não valem |

A partir da 1.1.0, o `quadro.txt` traz a tabela **Quanto pesam as etapas em imagens pequenas**. Ela diz quanto tempo o quadro economiza sem os desenhos de cada mapa de sombra e do reflexo, e quantos pontos da imagem mudam. Número negativo é tempo ganho.

### Ver o que há dentro do quadro

Clique em **Analisar quadro**. Em poucos segundos abre uma página com os desenhos e triângulos de cada etapa, o que ela lê e quem usa o resultado. O jogo pode estar aberto. Se houver uma linha do tempo gravada na mesma pasta, a página mostra também os tempos dela, mas eles são de outro momento do jogo.

A página fica em `quadro_analise.html`, na pasta `arcspot`.

### Sobre os tempos

Os tempos do `quadro.txt` não viram FPS: falta neles a lógica do jogo e o tempo que ele gasta escrevendo nos buffers.

**Não publique o `quadro.arcq`.** Ele leva texturas e shaders do jogo dentro, e pode passar de 100 MB.

## Pular o reflexo da água

O GTA IV desenha a cidade outra vez, num mapa pequeno, só para refletir na água. Ele faz isso mesmo quando a água está escondida atrás dos prédios. Num quadro gravado na rua eram 1.161 de 6.706 desenhos, sem nenhum efeito na imagem.

Para ligar: F7, F6 até **PULAR REFLEXO** e F5. A escolha fica guardada. O menu mostra o que está acontecendo:

| No menu | O que é |
|---|---|
| DESLIGADO | O jogo desenha tudo, como sempre |
| PROCURANDO | A camada ainda não achou o mapa do reflexo |
| DESENHANDO | Há água na tela, ou houve há menos de meio segundo |
| PULANDO 980 | Nenhuma água na tela, e o reflexo não está sendo desenhado. O número é de desenhos pulados por quadro |

Quando a água volta a aparecer, o reflexo dela volta alguns quadros depois, que é o tempo de a placa responder.

### Quanto ele ajuda

Com a opção ligada e o menu mostrando PULANDO, aperte **F9**, fique parado uns 30 segundos e aperte **F9** de novo. Durante a medição a camada alterna 45 quadros sem o reflexo e 45 com ele, e compara cada bloco com o vizinho. No fim aparece um destes avisos, e os números vão para o `camada.log`:

| Aviso | O que é |
|---|---|
| SEM REFLEXO 19.8 MS, COM 21.6 | O tempo de um quadro de cada jeito; pelo menos 8 em cada 10 comparações deram o mesmo lado |
| MESMO FPS, MAS 1.5 MS DE FOLGA | O FPS não mudou, em geral porque o vsync segura, mas o processador terminou antes. Num lugar mais pesado, ou sem o vsync, essa folga pode virar FPS |
| REFLEXO: SEM DIFERENCA CLARA | A diferença, se existe, é menor que a variação do jogo |
| MECA UNS 30 S SEM AGUA NA TELA | Faltaram blocos para comparar |

O FPS dessa medição mistura os dois jeitos. No `medicoes.csv` ela sai com "+ Reflexo alternado".

Um quadro gravado com **GRAVAR QUADRO** sai sempre inteiro, com o reflexo.

## Pular as sombras que não aparecem

O GTA IV manda para os mapas de sombra muitos objetos que caem fora deles e não pintam nenhum ponto. Num quadro gravado na rua, eram mais de 1.000 dos 3.103 desenhos de sombra. A camada faz uma caixa em volta de cada objeto e pula o desenho quando a caixa inteira cai fora do mapa, ou quando ela é tão pequena que não chega a pintar um ponto.

Para ligar: F7, F6 até **PULAR SOMBRAS** e F5. A escolha fica guardada. O menu mostra **PROCURANDO** até a primeira sombra e depois **PULANDO** com o número de desenhos pulados por quadro. Ao chegar num lugar novo, o número sobe aos poucos, enquanto a camada conhece os objetos.

No teste feito no jogo, a 33 FPS e com o processador no limite, pular uns 1.600 desenhos não mudou o FPS: a conta que decide o que pular custa quase o que economiza.

A imagem não deveria mudar. Se alguma sombra sumir ou piscar, desligue e conte onde foi.

Para medir, ligue a opção, aperte **F9**, fique parado uns 30 segundos e aperte **F9** de novo. Os avisos são como os do reflexo: **PULANDO 19.8 MS, SEM PULAR 20.6**, **MESMO FPS, MAS 0.8 MS DE FOLGA** ou **SOMBRAS: SEM DIFERENCA CLARA**. Com o PULAR REFLEXO também ligado, a medição compara só as sombras. No `medicoes.csv` ela sai com "+ Sombras alternadas".

## Motor próprio (experimental)

A partir da 1.8.0, o launcher tem a opção **Motor próprio (experimental)**. Com ela, quem desenha o jogo é o motor deste projeto, direto no Vulkan, no lugar do DXVK. Vem desligada. Ela já rodou no GTA IV com a 1.8.0 e a 1.8.1, mas com imagens distorcidas. A 1.8.2 resolveu isso, e sobraram travadinhas. A 1.8.3 prepara antes os materiais que o jogo já usou: **a primeira sessão ainda aprende, e a diferença aparece da segunda em diante**.

1. Feche o jogo, marque a opção no launcher e clique em **JOGAR**.
2. Vá até um lugar movimentado, fique sem mexer a câmera e grave uma medição com o **F9**.
3. Feche o jogo, desmarque a opção e repita no mesmo lugar.

Mande `camada.log`, `motor.log`, `medicoes.csv` e `processador.txt`, que ficam na pasta `arcspot`. Se algo aparecer errado na tela, um print ajuda.

- **Voltar ao normal:** desmarque a opção. Se o launcher não abrir, apague `arcspot_motor.dll` da pasta `arcspot`.
- **Se o motor não abrir,** o jogo segue pelo caminho de sempre, e o `motor.log` diz o motivo.
- **Se o jogo fechar cedo,** antes de 600 quadros, a opção se desliga sozinha na próxima vez.
- **O que ainda falta:** antisserrilhado (MSAA). E um material que nunca apareceu em nenhuma sessão ainda pode dar uma travadinha.

## Ler o painel

- **FPS (número grande):** quadros por segundo no último segundo, para reagir rápido.
- **Os outros números e o gráfico:** os últimos 5 segundos.
- **1% low:** 99% dos quadros foram pelo menos rápidos assim. É o número que mostra os engasgos.
- **Quadro:** tempo total de um quadro. Para 60 FPS precisa ficar em 16,7 ms.
- **Espera:** quanto do quadro o jogo passou parado na entrega da imagem. Espera alta aponta para placa de vídeo no limite ou vsync; espera baixa com FPS baixo aponta para o processador.
- **Camada ARCSPOT:** quanto a nossa camada gasta do processador.
- **Efeitos na placa:** quanto os efeitos gastam da placa de vídeo, medido pela própria placa. Com a escala, vira **Ampliar na placa** (ou **Ampliar+efeitos**).

Durante a medição o painel some e fica só um quadradinho vermelho, para não pesar no resultado. Medição feita com os efeitos sai com "+ Efeitos" na tabela, ou "+ Efeitos em parte" se eles foram ligados ou desligados no meio.

No fim, o `processador.txt` diz quem usou o processador enquanto você media:

- **Ocupado:** quanto de todos os núcleos estava em uso, e quanto disso era o jogo.
- **A thread que desenha:** perto de 100%, ela não parou, e o que segura o FPS é o trabalho dela, num núcleo só. Bem abaixo disso, ela passou o resto esperando: a placa de vídeo, outra thread do jogo ou um núcleo livre.
- **Outros programas:** os seis que mais usaram o processador, pelo nome. Se for mandar o arquivo para alguém, veja antes se quer mostrar essa lista.

Para comparar duas situações, meça as duas no mesmo lugar, com o personagem parado e sem alt+tab entre elas. O FPS do GTA IV muda muito de um lugar para outro.

## Ligar e desligar mods

O launcher lista o que está na pasta `update` do FusionFix. Desligar não apaga nada: move para `update_desligados`, e religar devolve. Só funciona com o jogo fechado.

Antes de ligar ou desligar o pacote de carros, tire os carros salvos das vagas da garagem. O próprio pacote avisa que eles podem travar o jogo.

## Arquivos gravados em `arcspot\`, na pasta do jogo

| Arquivo | O que é |
|---|---|
| `arcspot.ini` | As teclas e os efeitos |
| `medicoes.csv` | Uma linha por medição, com mods, API, resolução e quanto a camada e os efeitos custaram |
| `quadros_*.csv` | O tempo de cada quadro de uma medição, o custo da camada e dos efeitos, e o raio-x |
| `processador.txt` | Quem usou o processador na última medição |
| `raio_x.txt` | O último raio-x: cada função do DirectX que o jogo usou |
| `linha_do_tempo.json` | A última linha do tempo, para abrir no Perfetto |
| `linha_do_tempo.txt` | O diagnóstico dela: quem segura o quadro e onde vai o tempo |
| `quadro.arcq` | O último quadro gravado. Tem conteúdo do jogo: não publique |
| `quadro.txt`, `quadro_*.png` | O resultado de repetir esse quadro |
| `quadro_analise.html` | O que o quadro tem dentro, pelo **Analisar quadro** |
| `camada.log` | O que aconteceu na última vez que o jogo abriu |
| `motor.log` | O que o motor próprio disse na última vez que ele abriu, com os quadros lentos |
| `motor_materiais.bin` | Os materiais que o motor prepara antes. Tem shaders do jogo: não publique. Pode ser apagado, e ele recomeça |

## Se algo der errado

**O jogo não abre:** desligue a camada no launcher, ou apague `plugins\z_arcspot.asi` da pasta do jogo. Isso desfaz tudo. O `arcspot\camada.log` diz até onde ela chegou. Uma linha `QUEDA` mostra em que DLL o erro aconteceu; se o jogo continuou depois dela, foi um erro que ele mesmo tratou.

**A imagem ficou estranha:** aperte F7 e desligue os efeitos na primeira linha.

**Com a escala, algo saiu errado:** desligue a escala no launcher, ou volte o jogo para a resolução do monitor. O `camada.log` mostra cada passo dela, com a palavra `escala`.

**Não apague a `d3d9.dll` da pasta do jogo.** Ela é do FusionFix.

## Por dentro

- [Arquitetura](ARQUITETURA.md): as partes do projeto e por que são assim.
- [Plano técnico](PLANO.md): o quadro gravado e o caminho até o motor próprio.
- [Defeitos](DEFEITOS.md): os que já apareceram, a causa e a lição de cada um.
- [Mudanças](../MUDANCAS.md): o que entrou em cada versão.

Os testes rodam sem o jogo e sem placa de vídeo, no Linux ou no WSL: `testes/testar.sh`. O `testes/testar_real.sh` usa também o Wine.

## Próximas etapas

Estão no [plano técnico](PLANO.md).
