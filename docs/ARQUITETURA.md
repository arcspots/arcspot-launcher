# Arquitetura

```
ArcspotLauncher.exe            GTAIV.exe
  Janela.cs                      |  pede o Direct3D
  Jogo.cs  --- copia --->   z_arcspot.asi (a camada) --- quadro.arcq ---> ArcspotRepetir.exe
                                 |  repassa
                             d3d9.dll do FusionFix
                                 |
                             Windows ou Vulkan
```

O launcher e a camada só se falam por arquivos na pasta `arcspot` do jogo. O launcher grava `rotulo.txt`, com os mods ligados. A camada grava as medições, que o launcher lê.

## A camada, de fora para dentro

| Arquivo | Responsabilidade |
|---|---|
| `entrada.cpp` | Entrar no jogo: achar o endereço do `Direct3DCreate9` e colocar o nosso no lugar |
| `capa.h/.cpp` | O objeto que o jogo usa no lugar do verdadeiro |
| `direct3d.h/.cpp` | As poucas funções do Direct3D que passam por nós |
| `quadro.h/.cpp` | O que fazer a cada quadro: teclas, efeitos, medição, painel e menu |
| `efeitos.h/.cpp`, `efeitos.hlsl` | Os efeitos, a ampliação da escala e o relógio da placa |
| `raio_x.h/.cpp` | Contar as chamadas do jogo e cronometrar as mais usadas |
| `escala.h/.cpp` | A escala: decidir se amplia, abrir a placa no tamanho do monitor e dar ao jogo uma tela de mentira |
| `linha_do_tempo.h/.cpp` | Gravar alguns segundos quadro a quadro, etapa por etapa, e escrever o arquivo do Perfetto |
| `diagnostico.h/.cpp` | Dizer, a partir desses quadros, quem segura o quadro e onde vai o tempo. Só conta: sem Direct3D |
| `reflexo.h/.cpp` | Pular o reflexo da água quando a placa diz que nenhuma água apareceu |
| `sombras.h/.cpp` | Pular os desenhos de sombra que caem inteiros fora do mapa |
| `captura.h/.cpp` | Gravar um quadro inteiro: cada pedido do jogo e tudo que ele usa |
| `gravacao.h` | O formato do `quadro.arcq`, usado também pelo repetidor |
| `funcoes_d3d9.h` | O nome de cada uma das 134 funções do device, na ordem da tabela |
| `placa.h/.cpp` | Copiar para a tela, e usar a placa devolvendo tudo como estava |
| `quadros.h` | A conta do FPS e do 1% low |
| `painel.h`, `menu.h`, `desenho.h` | O que aparece na tela, como retângulos |
| `ajustes.h`, `teclas.h` | O que o usuário escolhe, e como |
| `arquivos.h/.cpp` | Registro, configuração e gravação |
| `queda.h/.cpp` | Anotar em que DLL o jogo caiu |

`quadros.h`, `desenho.h`, `painel.h`, `menu.h` e `ajustes.h` não conhecem o Windows nem o Direct3D. São só conta, e por isso se testam sozinhos.

## O repetidor

`ArcspotRepetir.exe` abre o `quadro.arcq` e redesenha o quadro sem o jogo.

| Arquivo | Responsabilidade |
|---|---|
| `leitura.h/.cpp` | Ler e conferir o arquivo, marcar os pedidos repetidos à toa e resolver os buffers reescritos no meio do quadro. Sem Direct3D |
| `repetir.h/.cpp` | Criar os recursos, repetir os pedidos, medir e ler a imagem |
| `relatorio.h/.cpp` | Comparar as imagens e escrever o `quadro.txt`. Sem Direct3D |
| `principal.cpp` | A linha de comando e os arquivos PNG |

O formato, a prova de que a imagem é a mesma e os limites estão no [plano técnico](PLANO.md).

## O motor próprio

A pasta `motor` desenha o mesmo `quadro.arcq` direto no Vulkan. Roda dentro do `ArcspotRepetir.exe`, alternado com o Direct3D 9, e também sozinha no Linux (`testes/motor.cpp`).

| Arquivo | Responsabilidade |
|---|---|
| `spirv.h` | Escrever um módulo SPIR-V |
| `tradutor.h/.cpp` | Do código de shader do Direct3D 9 para SPIR-V. Sem Vulkan |
| `fixa.h/.cpp` | Transformar os desenhos sem shader em shaders comuns. Sem Vulkan |
| `formatos.h/.cpp` | Os nomes de um lado e do outro: formatos, misturas, comparações |
| `placa.h/.cpp` | Abrir o Vulkan do driver, guardar memória, criar buffers e imagens |
| `comum.h` | O que todos os núcleos usam: texturas, shaders, pipelines. Criar algo novo passa por uma tranca |
| `livro.h` | O livro de materiais: os pipelines já usados, num arquivo, para preparar antes |
| `ritmo.h` | Achar os quadros lentos e dizer o que o motor fez neles |
| `gravador.h` | O que é de um núcleo só: o estado do Direct3D 9, os comandos e a memória de envio |
| `equipe.h` | As threads que gravam as fatias |
| `motor.h/.cpp` | Carregar o quadro, repartir em fatias, mandar para a placa na ordem e medir |
| `vivo.h` | O motor com o jogo rodando: anotar os pedidos, repartir as fatias, reaproveitar memória e entregar em ordem |
| `tela.h` | A janela: as imagens que o Vulkan mostra e o vsync |
| `direct3d/` | A `arcspot_motor.dll`: o motor com as funções do Direct3D 9 por fora |

Dentro do jogo, quem abre a DLL é `camada/motor_proprio.cpp`, e só com `[motor] ligado=1` no `arcspot.ini`. A thread do jogo só anota. As fatias são gravadas por outras threads, e uma última manda para a placa na ordem e mostra o quadro. Dois quadros, no máximo, esperam na fila.

Antes, a camada abre por um instante um dispositivo escondido no Direct3D de sempre. O FusionFix deixa uma marca ao abrir e só a apaga quando o DXVK mostra quadros; sem isso, ele acharia que o jogo caiu e voltaria para o DirectX 9.

As funções do Vulkan são buscadas no driver em tempo de execução: compilar não pede o SDK, e um PC sem Vulkan recebe um aviso.

## O analisador

`arcspot-analisar.exe`, em Rust, abre o mesmo `quadro.arcq` sem desenhar nada. Mostra o que cada etapa pede e quem usa o resultado dela. É separado do `compilar.bat`: os detalhes estão no [README dele](../analisador/README.md).

## Um quadro

1. O jogo chama `Present` na capa.
2. Lemos as teclas.
3. Se os efeitos estão ligados, o quadro é copiado para uma textura nossa e redesenhado por cima com o shader.
4. O painel e o menu são copiados por último, para o efeito não mexer neles.
5. Chamamos o `Present` verdadeiro e medimos quanto ele demorou.

## Decisões

**Plugin, e não uma `d3d9.dll`.** Esse nome já é usado pelo FusionFix. Como plugin, nenhum arquivo é trocado e desinstalar é apagar um arquivo.

**Uma capa, e não a tabela de funções do Windows.** A tabela é a mesma para todos os devices do processo, e outros programas também se penduram nela. Mexer nela derrubava o jogo ([defeito 2](DEFEITOS.md)). A capa é um objeto de 8 bytes que só o jogo enxerga. Das 134 funções do device, cinco são nossas. As outras são pontes de 19 bytes, geradas ao abrir, que põem o objeto verdadeiro no lugar do nosso e seguem para ele.

**Mudar o mínimo na placa.** O painel é copiado com `UpdateSurface`, que não toca em nenhum ajuste. A folha de onde ele sai mora na memória comum, fica guardada entre quadros e só é reescrita quando a imagem muda ([defeito 5](DEFEITOS.md)). Os efeitos precisam desenhar, então guardam só o que vão mudar, mudam só o que está diferente e devolvem. Se a placa não deixar ler os ajustes, os efeitos não rodam.

**Os valores dos efeitos vão pelos vértices.** O normal seria usar as constantes do shader, mas é nelas que o jogo guarda neblina, céu e luzes. Assim não chegamos perto delas.

**Raio-x sem custo quando desligado.** A capa guarda duas tabelas: a de sempre e a do raio-x. Ligar é trocar o endereço da tabela na capa, de uma vez, sem parar o jogo. Na tabela do raio-x, cada ponte começa com um `lock inc` no contador da sua função, que funciona mesmo com várias threads do jogo chamando ao mesmo tempo. As 39 funções mais usadas passam por um relógio (`__rdtsc`), cujos ciclos viram milissegundos comparando com o relógio do Windows.

**Nenhum número de função escrito à mão.** As posições saem do nome (`posicao_de("Present")`), e a lista de nomes vem da ordem oficial da Microsoft. O relógio do raio-x pega os tipos dos argumentos do próprio `d3d9.h`, então não há como passar argumentos a mais ou a menos.

**A escala dá ao jogo uma tela de mentira.** O jogo pede 1600x900; a placa abre no tamanho e na frequência da área de trabalho, guardados quando o jogo abre o Direct3D. A tela que o jogo recebe (`GetBackBuffer`, inclusive pela swap chain) é uma textura 1600x900, já posta como alvo, e `GetPresentParameters` e `GetDisplayMode` respondem o tamanho que ele pediu. No `Present`, a passada dos efeitos lê essa textura e escreve na tela de verdade, ampliando. A profundidade do próprio Direct3D continua no tamanho do monitor: o Direct3D 9 aceita uma profundidade maior que o alvo.

**O diagnóstico decide quadro a quadro, e a gravação inteira desempata.** Um quadro é da placa se só ela ocupou 90% dele ou mais; do processador se só a thread que desenha trabalhou 90% ou mais; da tela se nenhum dos dois. Com os dois cheios, o quadro sozinho engana, porque o tempo da placa inclui o que ela espera por pedidos. Aí: se um décimo dos quadros espera mais de 1 ms no Present, é a placa; se não, e o tempo da placa segue o de uma placa de faz de conta que só espera pedidos (correlação de 0,7 ou mais), é o processador; se não confirma, são os dois. O veredito é o mais comum. Sem o tempo da placa, uma espera no Present não é chamada de placa nem de tela. A regra foi conferida com três gravações do GTA IV de verdade, guardadas em `testes/dados`. O 0,7 foi escolhido entre elas (0,95 com o processador segurando, 0,14 com a placa), então é um palpite razoável, não uma constante provada.

**Gravar um quadro também é só trocar de tabela.** A capa ganhou uma terceira tabela, a da gravação, que vale por um quadro. Fora dele, nenhuma função do jogo passa por código da gravação.

**A gravação começa no fim de um `Present` e acaba no começo do seguinte.** Assim ela pega exatamente o que o jogo pediu, sem o painel nem os efeitos. Com a escala ligada, guarda a tela em que o jogo desenha, e não a do monitor.

**O repetidor usa a mesma `d3d9.dll` do jogo.** Com o FusionFix em Vulkan, o quadro foi feito pelo DXVK dele; repetir por outro caminho mediria outra coisa.

**Escala só em tela cheia.** Em janela, o GTA IV pede um `Reset` no tamanho da área da janela. Aumentar a janela faria ele desenhar no tamanho do monitor de novo.

**Se a escala falhar, o jogo segue como pediu.** Se a placa não abre no tamanho do monitor, ou a tela de mentira não é criada, o `CreateDevice` ou o `Reset` é refeito com o que o jogo pediu, e a escala fica desligada até um device novo. Se a passada falhar num quadro, um `StretchRect` linear amplia: a tela nunca fica sem a imagem.

**Nada nosso na placa durante o `Reset`.** O Direct3D 9 recusa a troca de resolução se sobrar qualquer textura. `Efeitos::soltar()` roda antes, e tudo é recriado no quadro seguinte.

**Falhou, o jogo segue.** Sem memória para a capa, o jogo recebe o objeto verdadeiro. Se um efeito falha, a imagem fica como o jogo fez e o motivo vai para o `camada.log`, uma vez.

**A linha do tempo usa o raio-x.** As pontes com relógio já passam por cada chamada; com a linha gravando, a troca de alvo abre uma etapa e as chamadas de outras threads são anotadas com a hora. Fora da gravação, cada ponte só lê uma variável a mais.

**Uma etapa começa na troca de alvo, ou na primeira chamada do quadro.** Se a etapa do começo abrisse logo depois do `Present`, ela engoliria a lógica do jogo, e na placa mostraria como trabalho o tempo em que a placa só esperava. Por isso ela abre na primeira chamada com relógio. A troca de alvo entra na etapa que abre, e assim nenhuma etapa sai vazia.

**Na placa, o tempo é exato e a posição é aproximada.** Cada etapa ganha uma marca de tempo da placa. A diferença entre marcas é o que a etapa custou lá. Já o relógio da placa não é o do processador, então o quadro da placa é desenhado a partir do pedido da primeira etapa, ou do fim do quadro anterior na placa.

**O relógio nunca espera.** A placa responde quanto tempo gastou só alguns quadros depois. Há quatro medições em rodízio e, se nenhuma voltou, aquele quadro não é medido.

## Testes

`testes/testar.sh` compila os mesmos arquivos da camada, em 32 bits, com um Windows e uma placa de mentira (`testes/falso`).

- **`teste_logica.cpp`:** medição, painel, menu, teclas, o diagnóstico e a conta dos efeitos. A conta sai do próprio `efeitos.hlsl`, que é compilado como C++. O diagnóstico roda sobre `testes/dados`: 120 quadros de cada uma de três linhas do tempo gravadas no GTA IV (1940x1080, 1920x1080 e 1600x900, Vulkan, GTX 1050).
- **`teste_camada.cpp`:** a camada inteira dentro de um programa no formato real do Windows. Depois de cada quadro, compara todos os ajustes da placa com os de antes. Confere que cada função do raio-x chega na função certa. Roda de novo com o AddressSanitizer.
- **`glslangValidator`**, se estiver instalado: compila o `efeitos.hlsl` antes do Windows, para pegar erro de escrita no shader.
- **`conferir_linha_do_tempo.py`:** abre a linha do tempo que o teste gravou e confere o que o Perfetto exige: cada trecho inteiro dentro do de fora, em cada thread, e cada quadro da placa igual à soma das suas etapas. E confere que o diagnóstico ao lado conta os mesmos quadros, com a mesma mediana.
- **`teste_quadro.cpp`:** ler, conferir e contar um quadro gravado. O arquivo é cortado e estragado em cada um dos seus bytes, e o leitor não pode sair da memória dele.
- **`teste_vigia.cpp`:** outros programas pendurados no mesmo jogo.
- **`TesteLauncher.cs`:** os arquivos do jogo, em uma pasta de mentira. Compara a pasta inteira antes e depois.

`testes/testar_real.sh` é outro teste, com um Direct3D 9 de verdade. Um programa pequeno (`testes/real/jogo.cpp`) desenha sombras, dois alvos ao mesmo tempo, instâncias, buffers em fila e uma imagem que depende do quadro anterior. A camada grava um quadro dele, o repetidor redesenha, e a imagem tem que sair idêntica no Wine e no DXVK. Ele também confere que gravar não muda os quadros seguintes.

O que eles não cobrem: uma placa de vídeo de verdade e o próprio jogo. Isso se confere compilando e jogando.
