# Plano do Ocarina (rodar e depois jogar)

Decisão do usuário (2026-11-08): o Ocarina (`0400486024DEC000`), junto com o FE, é o jogo que ele quer jogar; meta mínima agora
é **rodar**. Regras de sempre: nada ligado pelo ID do jogo; cada item é contrato próprio, com teste; os forks são referência de
leitura (`ocarina-lichii-adaptation-study.md`: K1, K2, G1 a G3; `implementation-plan-audit.md` A1).

Como este doc está organizado: (1) quadro de itens; (2) o que se sabe hoje, por assunto técnico; (3) a evidência que continua em
uso (causa da metade preta, fio da queda do driver); (4) os itens de kernel e de áudio. Rodadas e rascunhos superados estão,
com os mesmos rótulos, em `history/ocarina-plan-record.md`. Vídeo (O0.12, O1e, O1g) está em `video-plan.md`. Estados:
`handoff-template.md` 2. O que falta rodar no Windows: `handoff-planner.md` 3.

**Desempenho do Ocarina:** a ordem do trabalho e onde o tempo vai hoje estão em `perf-ledger.md`, "Mapa de desempenho" (2026-11-12). Este doc fica com o estado do Ocarina fora do desempenho (boot, áudio, vídeo, queda do driver).

## Quadro de itens

| # | Item | Classe | Estado | Onde |
| --- | --- | --- | --- | --- |
| O1 | **K1: `WaitIfEqual64`** e faixa de endereço sem volta | contrato (kernel) | `aprovado`; falta `tests.exe "[k1-kernel]"`, que nunca rodou | O1.2 (desenho fechado), O1.3, O1.4, O1.5 a O1.7 |
| O1b | Serviço `auddmg:u` vazio | mecânica | `retirado`; substituído pelo O1c | registro, O0.2 |
| O1c | **Áudio do Switch 2: `auddmg:u` e `audsmx:u`** | contrato | `aprovado` | O1c, O1c.1 a O1c.3 |
| O1d | Congeladas por shader de compute rejeitado | localizada | `retirado`; as congeladas não vêm das rejeições | "Congeladas na abertura", abaixo |
| O1e | Threads do libgav1 no vídeo de abertura | localizada | `parado`; plano B do O1g | `video-plan.md` O1e |
| O1f | Metade de cima do vídeo preta | — | `encerrado`; causa no binding de 8 MiB, conserto no 7.9 | "Vídeo: metade de cima preta", abaixo |
| O1g | Vídeo AV1 pelo FFmpeg (dav1d ou hardware) | localizada | `aprovado`; falta o A/B | `video-plan.md` O1g |
| O1h | Pular programas nativos por hash (diagnóstico) | localizada | `retirado`; código removido | registro, O1h |
| O1i | **"Userspace PANIC" a cada partida: `prepo:u` comando 10500 sem implementação** | localizada (serviço) | `aberto` | O1i, abaixo |
| O2 | K2: macros acima da instrução 0x1000 | contrato (MME) | `aberto`; esperava o O0 confirmar a dependência | `ocarina-lichii-adaptation-study.md` |
| O3 | 7.5: contador de amostras atravessando submissões | contrato | `aprovado` | `gpu-contract-inventory.md` 7.5 |
| O4 | Renderização: task/mesh (G1), warp 32 (G2), clears/queries/publicação (G3) | contrato | `aberto`; depois de a cena 3D abrir | `native-shader-gaps.md` S10 a S12 |
| O5 | **Queda do driver ao criar um pipeline gráfico** | localizada, com desenho | `aprovado`; conserto no `dev` (`09ad43f`), parecer O0.19.4 sem [B]; rodada de 2026-11-10 (`90c3bae`): duas partidas passam da carga sem queda e a linha da aproximação aparece (O0.20); FE com total zero; faltam `tests.exe "[native-interpolation]"` e o total no Bananza e no Pokopia | "Cena 3D e queda do driver", abaixo; O0.14 a O0.18.4; desenho fechado O0.19.2, relato O0.19.3, parecer do diff O0.19.4, deixas fechadas em O0.19.5 (O5-D8 e O5-D9 entregues: `history/mechanical-lot-2026-11-10.md` M7.1) |
| O6 | **Cena 3D lavada, quase branca** | — | `aberto`; primeira leitura em O0.20: ~1 em 7 draws recusado, a maior família é nova (handle de textura de tabela escolhido por seleção, S13); o dump dos programas está em `docs/dumps/2026-11-10-ocarina-cena3d/`; falta ler a forma e desenhar | O0.20; `native-shader-gaps.md` S13 |
| O8 | **Carga de ~2 a 3 minutos em preto, 15 GB de memória e 0,3 FPS** com S13 e S13b | localizada, com desenho | `aprovado`: o conserto da causa (S13c, a tabela de 180 mil registros ligada inteira por draw) está aprovado; falta a rodada do Windows de S13c (`handoff-planner.md` 3). Desempenho do Ocarina hoje: `perf-ledger.md`, "Mapa de desempenho" | O0.22; `native-shader-gaps.md` S13.23 |
| O7 | **Cena 3D a ~7 FPS ao andar** | contrato (7.5) | `aprovado`: o conserto da causa (7.5-D2, segmentos de oclusão) está aprovado e saiu do topo do custo, falta a medida de custo pendente em `handoff-planner.md` 3; andando o jogo faz ~26 a 32 FPS e parado na saída da cabana 28,3 FPS (2026-11-12). A ordem do que falta está em `perf-ledger.md`, "Mapa de desempenho" | O0.21; `gpu-contract-inventory.md` 7.5.26 |

## Estado por assunto (consolidado em 2026-11-09)

Cada parágrafo junta o que as rodadas O0.x concluíram sobre um assunto. O rótulo entre parênteses é a seção da evidência; as que
não estão mais neste arquivo estão no registro.

### Boot (`encerrado`)

- Sem o K1 o jogo abortava aos 8,35 s com `0xF001` (`ResultInvalidEnumValue`), antes de desenhar (O0.1, verificado no log).
- Com o K1 o aborto sumiu e o boot seguiu até pedir `auddmg:u`, que não existia (O0.2, verificado). O K1 como causa do aborto
  é hipótese forte apoiada por essa rodada; a falta do tipo 3 de arbitragem é fato independente (O1.2, item 6).
- Com o O1c o jogo roda e o áudio toca (O0.3, verificado no log e pelo usuário).

### Congeladas na abertura (`aberto`, segue no vídeo)

- Com o jogo rodando a 55 a 60 FPS há congeladas a cada segundo: quadro máximo de 66 a 170 ms (O0.3, medido, uma rodada).
- **Retirado:** "vêm das rejeições de compute". Os atrasos começam antes da primeira rejeição e o p99 é igual com 26.624, 21.504
  ou 6.144 dispatches pulados; a frente espera o jogo 78 a 82% do tempo (O0.6, medido).
- A única medida que cresce junto é a decodificação AV1 do vídeo (15 a 29 ms por quadro em ciclos, contra 16,7 ms de orçamento):
  **hipótese** (O0.6). Segue em `video-plan.md` (V-h, O1g).

### Vídeo: metade de cima preta (`encerrado`; resíduo aberto)

- **Causa (verificado por cálculo em O0.13.9 e por experimento em O0.13.10, uma rodada):** o binding de storage por ponteiro
  nativo era recortado a 8 MiB; o programa `bd700` grava 15,8 MiB e o Vulkan descartava em silêncio o que passava do binding
  (546 de 1080 linhas gravadas). Conserto: `gpu-contract-inventory.md` 7.9.
- **Por que apareceu com o S5:** os três programas de vídeo (`bd700`, `c2f00`, `dda00`) eram recusados e o dispatch pulado; ao
  serem aceitos, passaram a gravar além do teto. O tradutor estava certo (O0.13.10).
- **Hipóteses retiradas no caminho** (registro): a rejeição do `IADD3` (S6) como causa (O0.8); a fronteira da reserva `17f8e3f`
  (O0.11); a tradução do `0x4a4` (O0.13.1); layout NV12 e gravação da CPU (O0.13.9: a entrada chega inteira). O S5 teve um erro
  real e separado, `0x4a4` baixado como `0x824` em vez de `0x424`, que dava o artefato roxo; corrigido em `26fa6b2` (O0.7).
- **O que achou a causa:** a lista de eventos do quadro no Nsight Frame Debugger ao vivo (O0.13.8, O0.13.9; `AGENTS.md` 8).
- **Não vale como evidência:** o "128/128" e a conferência de ponteiros do S7.1 (O0.13.11; a sonda `tools/native-s7-probe` só
  volta a ser usada depois de corrigida).
- **Resíduo aberto:** nas cenas escuras a faixa que era preta fica um pouco mais clara (O0.15.1, palpite em O0.15.3; `video-plan.md` V-c).

### Fim do vídeo de abertura (`aberto`, segue no vídeo)

- Sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` o jogo fica numa tela preta "viva" no fim do vídeo, devolvendo a mesma imagem do
  decodificador cerca de 2,9 milhões de vezes com a mesma fence; com a chave, prossegue (O0.9, verificado no log e pelo usuário).
  A chave é opt-in. Segue em `video-plan.md` (V-e, "Fim de stream e reinício").

### Cena 3D e queda do driver (O5; estado no quadro de itens)

1. A cena do jogo abria preta, só com a interface, porque o tradutor recusava programas gráficos (71 programas distintos em
   `f5cb965`; um terço dos draws caía sem pipeline; O0.13.3, O0.13.4, medido, uma rodada). Tratado em `native-shader-gaps.md`
   S9, S10 e S12.
2. Com as famílias aceitas, o processo passou a **cair dentro do driver da NVIDIA**: violação de acesso lendo `0x10` em
   `nvoglv64.dll`, sempre no mesmo deslocamento (verificado em dois dumps, O0.14.1 e O0.17.1; relatado na queda de O0.15.2).
3. **Retirado como causa desta queda:** o compute de 8,2 MB da expansão inline do HMMA (O0.15). O S11 o reduziu e a queda
   continuou (O0.17.1). Ele explicava, isso sim, os quadros de 2 a 17 s depois do save (O0.16).
4. **O que se sabe da queda (O0.17.1, verificado na pilha simbolizada):** acontece em `vk::Device::CreateGraphicsPipeline`,
   chamado por `GraphicsPipeline::MakePipeline`, por `PipelineCache::CreateGraphicsPipeline` e por `LoadDiskResources`, num
   worker da carga do cache de pipelines. Sem o cache em disco o jogo abre, carrega o save e cai minutos depois, compilando
   (O0.15.2).
5. **Suspeitos (hipóteses, O0.14.1):** a interpolação centroid da IPA (`6b10273`; nenhum dos 8 SPIR-V gravados em O0.15 a
   usava), o SGXT (`2984bc2`), os bindings maiores do 7.9 (`4eb1959`). Um SPIR-V aceito pelo `spirv-val` ainda pode derrubar
   um driver.
7. **Depois do conserto do O5 (O0.19.2 a O0.20):** a queda não se repetiu em duas partidas no `90c3bae`; a cena abre, lavada
   (item O6).
6. **Próximo passo (superado pelo conserto do O5):** identificar o pipeline pelo dump (`key.unique_hashes` no quadro de `PipelineCache::CreateGraphicsPipeline`)
   e obter o SPIR-V dos programas dele. Para separar, se precisar: uma partida sem o cache em disco; o braço pai antes do S11
   (`91e8ebc`). Atalho que dispensa o dump: o teste de O0.18 (centroid trocado por carga normal).

### Observações dos logs sem item (verificadas no log citado; nenhuma analisada)

| Observação | Rodada |
| --- | --- |
| `IGeneralService` (nifm) comando 101 sem handler; o jogo segue. Palpite: comando do Switch 2 ausente da tabela; registrar com nome (`nullptr`) para o log dizer qual é e ler nos forks o que devolve | O0.3, O0.6, O0.16 |
| Assert em `format_lookup_table.cpp` para formato 0 com componentes 2/2/2/2, 3 vezes. Palpite: TIC zerado ou ainda não escrito sendo amostrado, não formato novo; tratar como descritor inválido (textura nula, com contador) antes do lookup | O0.16 |
| `CreateComputePipeline: Failed to track indirect branch is not implemented` | O0.14 |
| `Native graphics draw failed; refusing submission completion`, 1024 vezes | O0.14 |
| 401 avisos `Storage buffer failed to track` na carga de shaders | O0.14, O0.17 |
| Recusas que sobraram: barreira com cancelamento (2), ISBERD de task/mesh (1) | O0.16; `handoff-planner.md` 6 |
| Tela preta intermitente na abertura, uma vez, sem causa | O0.4, O0.5 |
| `LoadDir` do usuário aponta para a instalação antiga (`eden-fefw\user\load`): conferir se é intencional | O0.2 |
| O filtro de log se escreve `Kernel.SVC:Trace`; `Kernel_SVC:Trace` é recusado | O0.2 |

## Evidência em uso: causa da metade preta (O0.13.9 a O0.13.11)

### O0.13.9 Lista de eventos do quadro #819 e a causa provável: teto de 8 MiB do ponteiro nativo (planejador, 2026-11-09)

Fonte: `events.csv` exportado do Nsight (295 eventos). Verificado na lista:
- **Entrada do vídeo inteira:** eventos 31 e 34 são `vkCmdCopyBufferToImage` do NV12 (luma 1920 × 1080 e croma 960 × 540, uma região
  cada, imagem toda). O serviço de vídeo entrega o quadro completo; E1 (layout NV12) e a gravação da CPU ficam sem evidência contra.
- **Cadeia de compute** (eventos 44–129): `60×270`, **`900`** (= 60 × 15 tiles: é o `bd700`, como no S7.1), `720`, `97`, `70`, `60`,
  `60`, `85`, `8100`, `720`, `5400`, `80×180` (2560 × 1440 em grupos 32 × 8, a escala para 1440p). Depois os draws 161 e 184; o 184
  amostra a imagem `…a06d0` (2560 × 1440, `B10G11R11_UFLOAT`). O render pass 25 limpa o framebuffer 2560 × 1440 (`…541d0`).

**Causa provável (cálculo, fecha com três números independentes):**
- O `bd700` grava por `STG` com passo de linha **`0x3c00` = 15.360 = 1920 × 8 B** (RGBA16F) e **`0x10E000` por linha de tiles** (= 72 × 0x3c00;
  medido pelo codador no IR, S7.1). O buffer de saída tem 1080 × 15.360 = **15,8 MiB**.
- O binding de ponteiro nativo é limitado a **8 MiB** (`storage_buffer_size.h:17`; `buffer_cache.h:2426-2432`). Gravações além do
  binding são descartadas pelo Vulkan sem erro. 8 MiB / 15.360 = **546 linhas** de 1080 = **50,6%** gravadas, 49,4% perdidas.
- A borda medida fica em ~51% (±1%) e **dentro** da linha 7 de tiles (504–576) que o S7.1 apontou: 546 cai nela. A metade perdida
  aparece em cima porque o vídeo é desenhado com o eixo vertical invertido (hipótese; a conta independe do lado).
- Com os três programas recusados (`85d624a`) nada gravava nesse buffer e a imagem ficava certa (por outro caminho do jogo, não
  investigado).
O estudo já tinha apontado o mesmo teto (`ocarina-lichii-adaptation-study.md` 3, Lichii `b7219542`, "alcance de pools").
Também é falha silenciosa (AGENTS 5.1): o recorte do binding não deixa linha nem contador.

**Experimento para confirmar (usuário, braço `Pai`, só local):** trocar `8 * 1024 * 1024` por `32 * 1024 * 1024` em
`storage_buffer_size.h:17`, compilar e abrir a tela de título. Faixa some: causa confirmada. Não vai ao `dev`: o conserto é
**contrato de cache** (dimensionar o binding nativo pela faixa mapeada e pelo limite do dispositivo, com custo de faixa marcada como
escrita, downloads e rastreio), desenho próprio a seguir, com linha de log quando o recorte acontecer.

### O0.13.10 Confirmado: o teto de 8 MiB é a causa da faixa (usuário, 2026-11-09)

Braço `Pai` local = `dev` com `storage_buffer_size.h:17` a 32 MiB: **a faixa preta sumiu** na tela de título (relato do usuário,
uma rodada; build local, fora do git). Causa da metade preta: o binding de ponteiro nativo recortado a 8 MiB descarta as gravações do
`bd700` além da linha 546 (O0.13.9). **S7 fechado quanto à causa**; o tradutor (S5, `0x4a4`) estava certo e só tornou o defeito
visível ao deixar os programas rodarem. **O1h sem destino** (a chave não é mais necessária; não implementar).

**Por que só apareceu depois do S5:** o teto existia antes; nenhum programa que rodava gravava mais de 8 MiB por ponteiro nesse
caminho, porque os três eram recusados e o dispatch pulado. Com eles pulados a imagem ficava inteira por um caminho do jogo que não
depende do buffer do `bd700` (**hipótese**: o jogo cai na exibição direta do quadro quando a cadeia não produz resultado; não
verificado). Defeito latente exposto por uma correção correta, como prevê AGENTS 8 (primeira divergência).

**Próximo:** desenho de contrato do binding de ponteiro nativo (planejador escreve o rascunho em `gpu-contract-inventory.md`):
tamanho pela faixa mapeada e contígua e pelo limite do dispositivo, custo de faixa marcada como escrita, linha de log/contador quando
houver recorte (hoje silencioso, AGENTS 5.1), testes e A/B (FE, Bananza, Ocarina).

### O0.13.11 Grau do S7.1 corrigido (planejador, 2026-11-09; parecer `7c008dc`, S7-B1)

O "128/128" do `c2f00` e a conferência de ponteiros de S7.1 **não valem como evidência**: o comparador da sonda
(`tools/native-s7-probe/s7_probe.cpp:258-285`) não confere destino nem cardinalidade (o revisor reproduziu permutação e store extra
passando). Retirado como prova de tradução correta. A causa da faixa (O0.13.10) tem evidência independente e não muda. A sonda só
volta a ser usada depois de corrigida (destino e valor por saída, cardinalidade, mutações de permutar/omitir/duplicar store).

### Parecer do delta S7-B1 de O0.13.11 (revisor, 2026-11-09; `8afad4f`)

**Aprovada a retirada da evidência, sem [B] novo nesse delta.** O texto invalida
explicitamente tanto 128/128 quanto a conferência de ponteiros; conserva a causa da
faixa somente pela evidência independente e impede reutilizar a sonda antes do reparo.
Isso resolve o grau do relato, não corrige nem aprova s7_probe.cpp: destino, cardinalidade
e sensibilidade continuam requisitos para voltar a usá-lo. Só leitura, sem repetir
sonda/dumps/testes. Nenhuma nova prova de tradução correta foi produzida.

## Evidência em uso: cena 3D e queda do driver (O0.14 a O0.17.1)

### O0.14 Rodada em `3151150`: fechamento ao carregar o save da floresta (usuário roda, planejador analisa; 2026-11-09)

Build `3151150` (S10.1 + 7.9.3 + C1/C2; **sem** o S10.2, que entrou depois em `6363d85`). Log `20261109-075805_Main_ocarina_3151150`.
- **Encerramento abrupto** em ~76 s, ao carregar o autosave da Kokiri Forest: o log para no meio da carga, sem `Critical` nem
  mensagem de saída, e sem CSV de quadros (verificado). É queda do processo (provável violação de acesso); o log não diz onde.
- Antes da queda, já registrado (verificado): `Native graphics draw failed; refusing submission completion` (1024 até 74,9 s),
  `CreateComputePipeline: Failed to track indirect branch is not implemented` (72,7 s), `Unmapped Device ReadBlock` em faixas de 17 e
  5 páginas (73,0 s; o mesmo aberto de `handoff-planner.md` 6, preexistente), 401 avisos `Storage buffer failed to track`, e um shader
  de compute ainda recusado por sombra `0x827` (resolvido no S10.2). Nenhum desses é causa demonstrada da queda.
- **7.9 em uso (medido, uma rodada):** recortes 0; na abertura com vídeo, ~4 mil bindings nativos/s, ~19 MiB cada, "escritos" ~14,5 GiB/s
  marcados; **downloads postos e copiados 0,00 MiB/s** (o filtro de `cpu_read_ranges` do caminho de Switch 2 segurou tudo). A tela de
  título rodou a 53–60 FPS. Custo da marcação ainda não isolado: o A/B do 7.9 continua pendente.
- **Próxima rodada:** no `6363d85` (S10.2), com captura de queda do Windows (minidump via WER `LocalDumps`) para ter a pilha.

### O0.14.1 Segunda queda, agora na abertura, com minidump (usuário, 2026-11-09; ainda `3151150`)

Log `20261109-080515_Main_ocarina_3151150` e `vibeden.exe.29748.dmp` (minidump, lido com o pacote Python `minidump`, sem símbolos).
- **Verificado no dump:** `EXCEPTION_ACCESS_VIOLATION` lendo o endereço `0x10` (ponteiro nulo + 0x10) **dentro do driver da NVIDIA**,
  `nvoglv64.dll+0x12d1b9`. Na pilha da thread que caiu há 34 endereços de retorno em `vibeden.exe` (RVAs `0xb2cdc6`, `0xcded9f`,
  `0xccf78c`, `0xceca05`, `0xc21420`, `0xc5e9e5`, `0x63d54e`... lista completa no rascunho do planejador); sem o PDB não se resolve.
- O log para em **4,65 s**, durante a compilação de shaders do começo (avisos `Storage buffer failed to track`), sem `Critical`.
- **Hipótese principal (não verificada):** o cache de pipelines em disco guardou, na rodada O0.14, os pipelines da floresta; na abertura
  ele os recompila e o driver cai no mesmo pipeline que derrubou a carga da floresta. Suspeito no código novo: a interpolação
  centroid da IPA (`emit_spirv_context_get_set.cpp:311-318`, `OpInterpolateAtCentroid` sobre um ponteiro de componente, inclusive
  `FragCoord.w`), que só existe desde `6b10273`; um SPIR-V aceito pelo `spirv-val` ainda pode derrubar um driver. Também possíveis:
  SGXT (`2984bc2`) ou bindings maiores do 7.9 (`4eb1959`).
- **Para decidir:** a pilha simbolizada (Visual Studio ou `cdb` com `symbols\Main`) diz se a chamada é `vkCreate*Pipelines`/compilação
  ou um comando gravado; e um braço sem o cache em disco mostra se a abertura volta a funcionar.

### O0.15 SPIR-V gravado antes da queda: um compute de 8 MB (planejador, 2026-11-09; `dump.zip` do usuário)

`dump.zip`: 8 `.spv` e 7 `.ash` do Ocarina (gravados com "Dump SPIR-V Shaders"). Lidos com um leitor de SPIR-V próprio (sem
SPIRV-Tools na sessão). Verificado:
- **Nenhum** usa `InterpolateAtCentroid`/`AtSample` (GLSL.std.450 76/77): a hipótese da IPA de O0.14.1 perde força para esta queda.
- Sete são fragment/vertex de 4–145 KB. Um é **compute de 8,2 MB**: `0f57db5ce8ad67a6`, **394 mil instruções numa função só**, 89
  blocos, 64 mil `ExtInst`, 66 mil operações de bits, 30 mil `Select`. É a cara da expansão inline do HMMA
  (`lower_to_maxwell.h:813`, sempre expandido aqui).
- O Eglantine `78743f3` documenta o mesmo problema (`lower_to_maxwell.h:1628-1661` de lá): a expansão "é correta mas grande"; uma
  rede de 372 HMMA leva **minutos** para o driver compilar; eles têm uma **forma compacta** (uma função compartilhada por programa,
  chamada em cada HMMA, mesmos produtos e arredondamentos) e só a ligam por jogo ou chave. Não portar o critério por jogo.
- **Hipótese principal (não verificada):** o compilador do driver NVIDIA cai (ponteiro nulo em `nvoglv64.dll`) ao compilar esse compute
  gigante; ele entra ao carregar a cena 3D (rede de escala do jogo) e, depois, na abertura, pelo cache de pipelines em disco. A queda
  em O0.14.1 foi "no meio da compilação" (relato do usuário). O que derrubaria: o arquivo não ser da rodada que caiu, ou a abertura
  continuar caindo sem o cache em disco e sem esse shader.
- **Conserto candidato:** S11 (`native-shader-gaps.md`), forma compacta do HMMA para todo programa, regra geral.

### O0.15.1 Brilho residual na faixa de cima (usuário, 2026-11-09)

Relato: na build com o 7.9 (a faixa preta resolvida), nas cenas bem escuras do começo do vídeo, a região que era preta fica **um pouco
mais clara** que a de baixo. Só registrado; hipóteses: (a) a parte acima de 8 MiB ainda passa por um caminho diferente em algum leitor
da cadeia (binding ou cópia); (b) diferença numérica da rede (arredondamento FP16 do HMMA, que o S7.1 não exercitou). Para separar:
captura Nsight numa cena escura e comparar os valores dos pixels das duas metades na saída do `bd700` e da rede. Prioridade depois da
queda.

### O0.15.3 Palpite para o brilho residual: um segundo teto de 8 MiB (planejador, 2026-11-09; leitura rápida, **hipótese**, nada rodado)

Complementa O0.15.1. A diferença fica exatamente onde o binding antigo cortava, então a causa depende do endereço; isso
enfraquece a hipótese (b) de O0.15.1 (arredondamento do HMMA), que afetaria a imagem inteira.

- **Palpite principal:** o 7.9 só vale para ponteiro nativo. Em `StorageBufferSize` (`buffer_cache/storage_buffer_size.h`), o
  ramo que não é ponteiro nativo continua em `min(mapeado, 8 MiB)` quando a palavra seguinte não parece um tamanho, sem log nem
  contador. Se um passe posterior da cadeia ligar o mesmo buffer de 15,8 MiB por esse ramo, ele lê zero acima de 8 MiB; um termo
  zerado numa etapa que subtrai ou mistura daria a metade levemente mais clara. É a forma concreta da hipótese (a) de O0.15.1.
- **Palpite secundário:** dado velho acima de 8 MiB. O 7.9 marca ~19 MiB como escritos pela GPU e os downloads ficam em zero
  (O0.14); um passe temporal que leia o próprio resultado anterior pela memória do jogo veria conteúdo atrasado nessa parte.
  Menos provável: tenderia a aparecer também em movimento.
- **Derruba o principal:** a diferença continuar com o teto do ramo não nativo em 32 MiB.
- **Teste rápido (braço local, não vai ao `dev`):** trocar o `8 * 1024 * 1024` do ramo não nativo por 32 MiB e abrir uma cena
  escura do vídeo. Com o Nsight: comparar um pixel de cada metade na saída de cada passe de compute; o primeiro passe em que
  divergem é o culpado, e um binding de storage de `0x800000` nele confirma.
- **Conserto rápido:** o recorte do ramo não nativo passa a contar e logar, como o nativo (`AGENTS.md` 5.1).
- **Conserto elegante (classe contrato, cache):** descobrir por que esse passe não é classificado como ponteiro nativo (estágio
  gráfico sem `native_turing`, ou descritor NVN com tamanho ilegível) e corrigir a classificação, em vez de subir o teto.

### O0.15.2 Confirmação parcial (usuário, 2026-11-09)

Sem o cache de pipelines em disco: a abertura demorou mas **abriu**; o save carregou e, **minutos depois** (compilando), caiu com a
mesma falha (`nvoglv64.dll`, leitura de `0x10`; mesmo deslocamento baixo `…d1b9`). Coerente com O0.15: a queda vem de um shader da cena
do jogo compilado depois do save, não do cache. S11 liberado.

### O0.16 Rodada em `b7453ec` (S10.2 completo; usuário, 2026-11-09; `20261109-082455_Main_ocarina_b7453ec`)

Verificado: 58 FPS até o save; depois quadros de **2 a 17 s** (0,2 FPS) e 21 `Native compute pipeline unavailable`, coerente com a compilação
do compute gigante (O0.15). Recusas restantes: barreira com cancelamento (2), amostragem bindless 2D (1, vai ao S12), ISBERD de task/mesh (1).
Também: `format_lookup_table.cpp:279` assert para formato 0 com componentes 2/2/2/2 (3 vezes) e `IGeneralService` comando 101 sem
implementação (porta `IGeneralService`, cmd_buf `…0x49434653`). Não analisados ainda.

### O0.17 Rodada em `fc6d5b8` (lote completo; usuário, 2026-11-09; `20261109-170923_Main_base_fc6d5b8`)

Verificado nos dois logs (`20261109-170923` e `20261109-171301`, ambos `fc6d5b8`, Release, NVIDIA 610.88): o jogo lê o cache de
pipelines em disco (905 entradas) e emite **exatamente 401** avisos `Storage buffer failed to track` no primeiro segundo da carga; depois
o log fica em silêncio até o usuário fechar (sem `[Policy]`, sem CSV). **Não é queda: é travamento na carga de shaders** (relato do
usuário: na primeira vez a barra parou em 904/905; na segunda, no meio). A carga é paralela (7 workers, `vk_pipeline_cache.cpp:388`),
então a barra para onde os outros terminam e um pipeline não termina.

**Hipóteses (não verificadas):** (a) compilação muito lenta no driver de um programa pesado; com o S11 o HMMA vira uma função chamada
372 vezes, mas `DontInline` é só dica (`hmma-design.md` 3) e o driver pode inlinar de volta, dando os minutos de antes; (b) laço infinito ou
espera eterna no nosso tradutor ou numa espera nova do lote; (c) o compute gigante ainda é gerado inline por algum caminho.
**Para separar:** uso de CPU no Gerenciador de Tarefas enquanto trava (um núcleo cheio = compilando; perto de zero = espera ou
deadlock); esperar 10 minutos; uma partida sem o cache em disco; se precisar, o braço pai antes do S11 (`91e8ebc`, já previsto no A/B do S11).

### O0.17.1 Pilha da queda: é um pipeline gráfico (usuário, 2026-11-09; `vibeden.exe.4928.dmp`, `fc6d5b8`, com PDB)

**Verificado (pilha simbolizada no Visual Studio):** `EXCEPTION_ACCESS_VIOLATION` lendo `0x10` em `nvoglv64.dll+…d1b9` (o mesmo
deslocamento de O0.14.1 e O0.15.2: é a mesma falha), chamada por `vk::Device::CreateGraphicsPipeline` (`vulkan_wrapper` linha 782) ←
`GraphicsPipeline::MakePipeline` (linha 1605) ← construtor de `GraphicsPipeline` ← `PipelineCache::CreateGraphicsPipeline` (linha 1017)
← `LoadDiskResources` (linha 751), num worker da carga. O "travamento" de O0.17 era o processo parado gravando o dump.

**Consequência:** a queda é na criação de um **pipeline gráfico**, não no compute do HMMA. A hipótese principal de O0.15 (o driver cai
compilando o compute de 8 MB) **fica retirada como causa desta queda**: o S11 reduziu esse compute, mas não era o que derrubava. As
hipóteses de O0.14.1 voltam a valer (SPIR-V gráfico aceito pelo `spirv-val` que derruba o driver: IPA centroid `6b10273`, SGXT,
bindings do 7.9). **Próximo:** identificar o pipeline (`key.unique_hashes` no quadro `PipelineCache::CreateGraphicsPipeline` do dump) e
obter o SPIR-V desses programas.

### O0.18 Palpite para a queda do driver: centroid sobre componente (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **Palpite:** em `EmitGetAttribute` (`emit_spirv_context_get_set.cpp`, lambda `load`), o `OpInterpolateAtCentroid` recebe o
  ponteiro de **um componente** do atributo (o `AccessChain` de `AttrPointer` até o escalar). O `spirv-val` aceita; o GLSL não
  permite `interpolateAt*` sobre componente nem sobre builtin (O0.14.1 diz que o caminho alcança `FragCoord.w`). Um compilador
  de driver que assume as regras do GLSL pode cair em ponteiro nulo assim. Os 8 SPIR-V sem centroid de O0.15 eram uma amostra
  e não descartam isto.
- **Derruba:** a queda continuar com o centroid trocado por carga normal; ou o pipeline do dump não ter programa com centroid.
- **Teste rápido (braço local, não vai ao `dev`):** na lambda `load`, devolver sempre `OpLoad`; abrir o jogo com o cache de
  pipelines em disco apagado. Uma rodada isola a causa sem depender do dump.
- **Conserto elegante (se confirmar; classe localizada com desenho, muda a geração de código):** não usar a função. Quando
  todas as leituras de um atributo são centroid, decorar a variável de entrada com `Centroid`; com leitura mista, interpolar o
  vetor inteiro e extrair o componente; para builtin, recusar com motivo. Teste: o caso de `native-interpolation-harness`
  passa a conferir que não há `InterpolateAtCentroid` com ponteiro de componente.

### O0.18.1 Conferência e pedido do experimento (planejador, 2026-11-09)

**Conferido (verificado por leitura):** `emit_spirv_context_get_set.cpp:311-317` (lambda `load`) e `:347-355`: com `AttributeSample::Centroid`
num fragment shader, a leitura de `PositionX..W` passa ao `OpInterpolateAtCentroid` um ponteiro de componente de `input_position`, que no
fragment é o builtin `FragCoord`. Ajuste ao raciocínio de O0.18 (hipótese, de memória da especificação): o GLSL aceita seleção de
componente em `interpolateAt*` desde a 4.40, mas não aceita builtin como `gl_FragCoord`; o caminho mais estranho para um compilador de
driver é o **builtin**, não o componente.

**Pedido ao codador (experimento, fora do `dev`; classe: diagnóstico descartável, sem revisão, não é entrega):** no branch `tempo`, criado a
partir do `dev` atual, dois commits em sequência:
1. **Braço P:** só no caso `PositionX..W` de `EmitGetAttribute`, carga normal (`OpLoad`) mesmo com centroid; os genéricos ficam como estão.
   Uma linha de log `Warning`, limitada a uma vez por processo, dizendo que o experimento está ativo (para o log da rodada provar o braço).
2. **Braço G**, sobre o P: a lambda `load` devolve sempre `OpLoad` (nenhum `OpInterpolateAtCentroid`), com a mesma linha de log.
Cada commit compila (`msvc-check` sobre o diff) e diz no relato o hash. Sem teste novo (é um braço de rodada); não mexer em mais nada.
Relato curto aqui em O0.18.2 (no `dev`, só o doc): hashes do `tempo`, e o roteiro da rodada abaixo.

**Rodada do usuário:** `vibeden.ps1 pai -Commit <hash do braço P>`; apagar o cache de shaders do Ocarina (`user\shader\0400486024DEC000`,
guardando uma cópia); `run -Profile base -Tree Pai` até a cena 3D e o save. Se não cair: a causa é o builtin (o conserto vai com desenho
curto: posição centroid sem `InterpolateAt*`, genéricos com a decoração `Centroid` ou o vetor inteiro). Se cair: repetir com o braço G;
se G não cair, é o centroid nos genéricos; se G também cair, O0.18 fica retirado e o caminho volta ao dump (`key.unique_hashes`).

### O0.18.2 Relato do experimento (codador, 2026-11-09; branch `tempo` sobre `5762f71`; **não é entrega**, não vai ao `dev`)

**Publicado no branch `tempo-o018`** (autorizado pelo usuário para este experimento; o `origin/tempo`, com o braço A/B `ccbfeed`, não foi tocado): `aa6cfdb` (P) e `a61beda` (G) estão no remoto. Na rodada, `-Commit <hash>` aponta para esses hashes.

- **Braço P: `aa6cfdb`.** Só o caso `PositionX..W` de `EmitGetAttribute` usa `OpLoad` mesmo com centroid; os genéricos seguem com `OpInterpolateAtCentroid`.
- **Braço G: `a61beda`** (sobre P). A lambda `load` devolve sempre `OpLoad`: nenhum `OpInterpolateAtCentroid` sai.
- Os dois emitem, uma vez por processo, `O0.18.1 experiment ACTIVE (arm P|G): ...` em `Warning` (`Shader_SPIRV`): a linha do log da rodada prova o braço. Mexe em
  `emit_spirv_context_get_set.cpp` e em mais nada; sem teste novo. `msvc-check` sobre cada diff: `1 file(s): 1 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s)`.
  Nada foi compilado nem executado além disso (sem build do emulador, sem jogo).
- **Roteiro da rodada:** o de O0.18.1 acima (`vibeden.ps1 pai -Commit aa6cfdb`, apagar `user\shader\0400486024DEC000` guardando cópia, `run -Profile base -Tree Pai` até a cena 3D e o save;
  se cair, repetir com `a61beda`).

### O0.18.3 Rodada do braço P (usuário, 2026-11-09; `20261109-184610_Pai_base_aa6cfdb`, zip `vibeden-logs-20261109-185452`)

- **Medido (duas partidas no braço P, uma rodada cada):** o log confirma o braço (`O0.18.1 experiment ACTIVE (arm P)`, 13,37 s). Com o
  cache de shaders apagado, a abertura compilou tudo sem a queda do driver; na segunda partida, com o cache feito, a abertura foi normal
  (relato do usuário). A queda de O5 não se repetiu em duas partidas que antes caíam sempre na carga: **evidência forte, não prova**, de
  que a causa é o `OpInterpolateAtCentroid` sobre o builtin `FragCoord`. O braço G não foi preciso.
- **Novo: travamento total depois do save (verificado no log).** Até 127,4 s o jogo roda a 58-59 FPS (FrameStats #21). Aos 128,9-129,7 s:
  quatro `Native compute pipeline unavailable`, uma recusa por barreira com cancelamento e o ISBERD; o último log útil é de 129,76 s.
  Depois disso **nada** até o usuário fechar aos 208 s: nem o relatório de 4 s da thread de trás, nem FrameStats, nem SVC da CPU. Toda a
  emulação parou; o pânico de 208 s é efeito do fechamento forçado (`SetTerminateResult` no `ForceStop`). Em O0.16, antes do lote, o
  jogo seguia depois do save com quadros de 2 a 17 s. **Hipótese:** uma espera que nunca volta, introduzida pelo lote; a candidata é a
  espera forçada que agora espera de verdade (`3599d2e`, 7.5.18: alcance global) diante de trabalho recusado. **Para decidir:** um dump
  do processo travado (Gerenciador de Tarefas, "Criar arquivo de despejo") mostra onde cada thread está parada.
- O braço `a99d42c` (pai do lote 7.5, sem o braço P) caiu na carga dos shaders, como esperado: não serve para isolar o 7.5 no Ocarina.

### O0.18.4 A queda do Ocarina no `tempo-revert-79` é o O5, não efeito da reversão (planejador, 2026-11-10; sobre `8af284e`)

Pergunta do usuário: a reversão do 7.9 (`tempo-revert-79`, `45dca14`) tirou alguma correção de que o Ocarina dependia?
**Não (verificado no git e no código):**

- `git diff origin/dev origin/tempo-revert-79 -- src/shader_recompiler` é vazio: a reversão só toca o cache de buffers, os
  contadores de `back_thread_stats`, os runtimes de buffer do Vulkan e do OpenGL, testes e o `tools/storage-cache-harness`. A queda
  de O5 é em `vk::Device::CreateGraphicsPipeline` durante `LoadDiskResources` (O0.17.1), caminho que não passa por nada disso.
- O conserto do centroid nunca esteve no `dev`: `git diff 5762f71 origin/dev -- src/shader_recompiler` é vazio e
  `EmitGetAttribute` no `dev` ainda emite `OpInterpolateAtCentroid` sobre o `FragCoord`. O braço P só existe em `tempo-o018`
  (`aa6cfdb`).
- Todas as quedas registradas foram **com** o 7.9 presente (`3151150`, `b7453ec`, `fc6d5b8`, `a99d42c` contêm `4eb1959`;
  `git merge-base --is-ancestor`), e a única partida sem queda foi o braço P, também com o 7.9. Com e sem o 7.9 o resultado segue
  o centroid, não o binding.
- **Não explicado (hipótese):** 457 avisos `Storage buffer failed to track` no log de `45dca14` contra 401 em `fc6d5b8`. O aviso
  sai do `GlobalMemoryToStorageBufferPass` por acesso não rastreado, na tradução; a contagem depende de quantos programas o cache
  em disco tem, e o cache cresceu desde O0.17. Não foi contado por programa.

**O que derrubaria:** o `dev` com o conserto de O0.19 cair na carga com a mesma pilha; ou o `tempo-revert-79` com o braço P
aplicado continuar caindo.

### O0.19 Rascunho do conserto do O5: leitura centroid de builtin sem `InterpolateAt*` (planejador, 2026-11-10; sobre `8af284e`; classe localizada com desenho; espera revisão)

Desenho curto antes do codador (`AGENTS.md` 2): muda o SPIR-V gerado para todo programa nativo de fragmento com varying
centroid, em qualquer jogo.

- **Problema (verificado em `emit_spirv_context_get_set.cpp`, `EmitGetAttribute`, lambda `load`):** com
  `IR::AttributeSample::Centroid` o backend SPIR-V emite `OpInterpolateAtCentroid` sobre um ponteiro de componente. Para
  `PositionX..W` esse ponteiro é uma cadeia de acesso em `ctx.input_position`, que no estágio de fragmento é a variável do
  builtin `FragCoord` (`spirv_emit_context.cpp`, `DefineInputs`); para `PointSpriteS/T`, em `ctx.point_coord` (builtin
  `PointCoord`). Toda leitura centroid de um varying com perspectiva lê também `PositionW` com a mesma amostragem
  (`load_store_attribute.cpp`, `IPA`, "Cancelling perspective"), então quase todo programa com varying centroid chega aqui.
- **Por que é defeito nosso e não só do driver (verificado na fonte da especificação do Vulkan, `Vulkan-Docs`
  `chapters/interfaces.adoc`, `FragCoord`):** "The Centroid interpolation decoration is ignored, but allowed, on FragCoord"; o
  `FragCoord` só existe no centro do fragmento, ou na amostra com sample shading. Não há `FragCoord` centroid no Vulkan, e o
  `spirv-val` não recusa a forma (confere só ponteiro, classe `Input` e tipo: `SPIRV-Tools`, `validate_extensions.cpp`,
  `GLSLstd450InterpolateAtCentroid`). O backend GLSL já recusa os dois builtins (`emit_glsl_context_get_set.cpp`).
- **Evidência de que é a causa da queda (medido, O0.18.3):** com a leitura de posição trocada por `OpLoad` (braço P,
  `aa6cfdb`) a queda do driver na carga não se repetiu em duas partidas que antes caíam sempre. Forte, não prova.
- **Mecanismo:**
  1. Em `EmitGetAttribute`, `OpInterpolateAtCentroid` só se aplica a entrada **genérica** (varying do usuário). Leitura
     centroid de entrada builtin (`PositionX..W` no fragmento, `PointSpriteS/T`) emite `OpLoad`, como a leitura `Default`.
     A capacidade `InterpolationFunction` só entra quando alguma função de interpolação é de fato emitida.
  2. **Aproximação declarada, não silenciosa (`AGENTS.md` 5.1):** o valor lido é o do centro do fragmento, não o do
     centroid. Só difere com rasterização multisample, em fragmento parcialmente coberto. `EmitContext` ganha um contador
     das leituras centroid de builtin baixadas para `OpLoad`; `EmitSPIRV` (`emit_spirv.cpp`), depois de montar o módulo,
     soma num total do processo os módulos com contador não zero e emite `LOG_WARNING(Shader_SPIRV, ...)` nos 8 primeiros
     e depois um a cada 256, com o total e o estágio. O log fica em `EmitSPIRV` e não em `EmitGetAttribute` porque o
     `native-interpolation-harness` compila `emit_spirv_context_get_set.cpp` sem o logger.
  3. Nada muda no IR, no frontend, no lowering nem nos backends GLSL e GLASM (continuam recusando).
- **Dono, thread e lifetime:** o contador do `EmitContext` vive com o contexto (uma tradução); o total do processo é um
  `std::atomic<u64>` de leitura só para o log, incrementado pelas threads que traduzem (os workers da carga e a de
  compilação). Nenhum outro estado.
- **Não muda:** leitura centroid de genérico (ponteiro de componente com `OpInterpolateAtCentroid`: rodou no braço P sem
  queda); leituras `Default`; a recusa de `RescalingPass` para posição centroid por shuffle (S10-B1); a interface entre
  estágios; a chave e a versão do cache de pipelines (o SPIR-V é regerado a cada carga a partir do programa do jogo).
- **Testes (`tools/native-interpolation-harness`, caso "Native centroid SPIRV preserves generic and reciprocal W locations
  and flat inputs" de `native_interpolation.cpp`, ampliado, sem caso novo):**
  - centroid e não flat: exatamente um `InterpolateAtCentroid`, sobre o genérico; centroid e flat: nenhum, e a capacidade
    `InterpolationFunction` ausente;
  - em nenhuma combinação o interpolante de um `InterpolateAt*` chega, pelas cadeias de acesso, a uma variável decorada
    `BuiltIn` (conferido pelas decorações do módulo, não pelo id do contexto);
  - a leitura de `PositionW` existe como `OpLoad` de uma cadeia em `input_position` nas quatro combinações;
  - o contador do contexto vale 1 com centroid e 0 sem;
  - `PointSpriteS` centroid, se o contexto do harness definir `point_coord` sem alcançar código não ligado; senão a
    lacuna vai no relato.
  - **Mutações (cada uma derruba o caso por asserção; controle 0):** devolver a função de interpolação para a posição;
    não incrementar o contador; declarar a capacidade sempre que a flag for centroid.
  - Os quatro módulos continuam passando no `spirv-val --target-env vulkan1.0` quando `SPIRV_VAL` estiver definido.
- **Medidas e validação:** harness acima e `msvc-check`. Windows: `tests.exe "[native-interpolation]"`; Ocarina com o cache
  de pipelines em disco passa da carga em duas partidas seguidas (a segunda com o cache feito), chega ao título e à cena
  3D, e o log traz a linha da aproximação com o total; FE, Bananza e Pokopia abrindo (o tradutor é comum). Sem A/B: sai uma
  instrução de shaders de fragmento, fora do caminho quente da CPU; entra na próxima medição que já for acontecer.
- **Riscos declarados:** (a) valor de posição no centro em vez do centroid sob MSAA (hipótese de efeito: nenhum visível;
  o que derrubaria: borda de geometria diferente só em alvo multisample); (b) `OpInterpolateAtCentroid` sobre componente
  de genérico segue como está, aceito pelo `spirv-val` e pelo driver 610.88 da NVIDIA no braço P; outros drivers não foram
  testados; (c) o travamento depois do save (O0.18.3) é outro defeito e continua (candidato: 7.5-B2).
- **Pare se:** o conserto pedir mudança na interface entre estágios, no IR ou em outro arquivo de produção além de
  `emit_spirv_context_get_set.cpp`, `spirv_emit_context.h` e `emit_spirv.cpp`.

### O0.19.1 Parecer do desenho sobre `97d644a` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: O5-B1. O mecanismo está certo e cabe na arquitetura (regra geral no emissor, três
arquivos, nada por jogo, aproximação contada); o que bloqueia é uma metade do conserto sem teste obrigatório.

- **Conferido, sem achado (verificado por leitura, salvo onde diz medido):**
  - O0.18.4: os dois `git diff` de `src/shader_recompiler` são vazios e `4eb1959` é ancestral de `3151150`, `b7453ec`,
    `fc6d5b8`, `a99d42c`, `aa6cfdb` e `45dca14`.
  - Defeito: no `dev` o módulo `centroid-smooth` do harness traz `InterpolateAtCentroid` sobre uma cadeia de acesso de
    `gl_FragCoord` (medido, desmontagem). A frase do `FragCoord` confere (`interfaces.adoc`); com uma amostra a posição de
    interpolação é o centro (`shaders.adoc`), então só difere com multisample; o `spirv-val` só confere capacidade, tipo,
    ponteiro e classe `Input` (`validate_extensions.cpp`).
  - Testes (medido na sonda): o caso com as quatro asserções do rascunho falha no `dev` e passa com a correção; as três
    mutações do rascunho caem por asserção; trocar também o genérico por `OpLoad` (braço G) cai.
  - Outros caminhos: a lambda `load` de `EmitGetAttribute` é o único ponto do backend SPIR-V que emite `InterpolateAt*`;
    `indexed_load_func` (`spirv_emit_context.cpp`, `DefineAttributeMemAccess`) só usa `OpLoad` e o frontend recusa IPA
    indexada centroid; não há `InterpolateAtSample` nem `InterpolateAtOffset`; nenhum shader de host usa centroid.
  - `RescalingPass`: `PatchFragCoord` preserva a flag, e a leitura reescrita passa a ser contada. A recusa de `VisitMark`
    tem de ficar: o marcador `0xDEADBEEF` substitui a flag, e a leitura sairia no centro **sem contar**. `FoldFPMul32`: com
    o conserto os dois W são o mesmo valor no SPIR-V, então o fold coincide com o que seria emitido; S10-D1 segue aberto
    para outro produtor.
  - Cache: `PipelineCache::CreateGraphicsPipeline` chama `EmitSPIRV` em toda criação, inclusive as de `LoadDiskResources`;
    `vulkan.bin` guarda a chave e o programa do jogo, não SPIR-V; `NATIVE_TRANSLATOR_SALT` versiona o lowering, que não
    muda. `vulkan_pipelines.bin` é do driver e chaveado pelo conteúdo: os módulos mudados erram uma vez e são recompilados.
    Não precisa subir `CACHE_VERSION`.
- **[B] O5-B1:** o plano de testes deixa sem teste obrigatório a metade `PointCoord` do conserto. O mecanismo põe
  `PointSpriteS/T` na regra, mas o caso é condicional ("se o contexto do harness definir `point_coord`...; senão a lacuna
  vai no relato"), e nenhum outro caso proposto lê `PointCoord`. Evidência (medido na sonda, uma rodada): com a correção
  aplicada só à posição, como fez o braço P (`aa6cfdb`), e `PointSpriteS/T` ainda em `OpInterpolateAtCentroid`, as quatro
  asserções obrigatórias do rascunho passam (1 caso / 530 asserções): é teste que passa com e sem essa metade (`AGENTS.md`
  5.3). A condição do rascunho não se aplica: o contexto do harness define `point_coord` sem alcançar código não ligado
  (caso de sonda com `loads` de `PointSpriteS/T`, 1 caso / 248 asserções, módulos aceitos pelo `spirv-val`). Entrar na
  regra está certo, não é excesso de escopo (O5-D6). Fecha quando: o fechamento torna obrigatório o caso `PointSpriteS/T`
  centroid (nenhum `InterpolateAt*`, capacidade ausente, duas cargas de variável `BuiltIn PointCoord`, contador 2 com
  centroid e 0 sem), acrescenta a mutação "devolver a função de interpolação ao `PointCoord`" derrubando-o por asserção e
  tira a cláusula "senão a lacuna vai no relato"; ou tira o `PointCoord` do escopo dizendo o que a leitura centroid dele
  passa a fazer (recusa explícita, com teste), porque deixá-lo em `InterpolateAt*` mantém a mesma classe de defeito.
- **[D] O5-D1 (a concessão é aceitável e mais estreita do que o rascunho diz):** no cancelamento de perspectiva o erro
  some. O programa nativo recebe `a × W` (`TranslatorVisitor::IPA`, "Cancelling perspective") e multiplica pelo recíproco
  do **seu** `PositionW`; com o conserto os dois W são o mesmo `OpLoad` de `FragCoord.w`, e o resultado é o varying no
  centroid, exato a menos de arredondamento (a álgebra é verificada por leitura; que os programas do Ocarina seguem o
  padrão `(a × W) × rcp(W)`, o mesmo que `FoldFPMul32` reconhece, é hipótese: não li os programas nem executei em GPU).
  Aproximado fica só o uso direto de posição ou `PointCoord` centroid pelo programa, e o programa que mistura
  localizações. Nenhuma regra de `AGENTS.md` 1 e 4 é violada (conferidas uma a uma; `FragCoord` não é comando). O
  princípio mais próximo é `architecture-plan.md` 2.1, itens 4 e 9, e a alternativa que ele pede (recusar) derruba os
  draws de quase todo programa com varying centroid. Forma exata existe, barata não: (i) varying extra com a posição de
  clip, interpolado no centroid (muda a interface entre estágios); (ii) baricêntricas centroid de
  `VK_KHR_fragment_shader_barycentric` mais as derivadas de tela de `FragCoord.zw` (hipótese, não testada; depende de
  extensão). Alternativa: o fechamento registra a decisão (5.8) com esse alcance, o motivo de não recusar e as duas
  formas como saída se a borda sob MSAA aparecer.
- **[D] O5-D2 (contador e linha de log):** (1) o projeto já tem o limitador "os 32 primeiros, depois um a cada 1024, com
  o total" (`shader_cache.cpp`, `NoteRejectionEvent` e `rejected_native_shaders`; `vk_rasterizer.cpp`;
  `kepler_compute.cpp`); "8 e 256" seria mais uma variante. (2) "O estágio" é sempre fragmento; informa mais o contador
  separado em leituras de `PositionW` (quase sempre o cancelamento, exato por O5-D1) e as demais (X, Y, Z, `PointCoord`:
  concessão de fato). (3) O contador no `EmitContext` é coerente com o backend (`uses_nonuniform_*`, lidos por
  `SetupCapabilities`) e o harness o observa (medido: campo público lido pela sonda). A metade do `EmitSPIRV` (soma,
  limitador, linha) não tem teste na nuvem: o harness de interpolação não liga `emit_spirv.cpp`, e o
  `native-hmma-harness`, que o compila e executa (`measure.cpp` chama `EmitSPIRV`), liga sem o logger e falta em
  "Medidas". Alternativa: usar o limitador existente, dividir o contador, rodar o `native-hmma-harness` e dizer na
  entrega que só o log do Windows confirma a linha.
- **[D] O5-D3 (recusa fora do fragmento sem guarda):** o rascunho diz "no fragmento", mas não põe em "Não muda" a recusa
  "Centroid interpolation outside a floating-point fragment input" nem a testa. Com o ramo de builtin antes dessa
  checagem (a ordem do braço P, `aa6cfdb`), a leitura centroid de posição em vértice, geometria ou tessellation, e a de
  `TessCoord`, vira carga contada, e todos os casos propostos passam (medido na sonda). Alternativa: checagem de estágio
  antes do ramo de builtin, dita em "Não muda", com `REQUIRE_THROWS` e a mutação da ordem; o contexto do harness monta
  `VertexB`, `Geometry` e `TessellationEval` (medido: 1 caso / 10 asserções).
- **[D] O5-D4 (rodada no Windows e dispensa do A/B):** (1) a primeira partida do Ocarina deve manter o `vulkan.bin` que
  o usuário já tem, sem apagar: é a reprodução direta de O0.17 (queda em `LoadDiskResources`); "a segunda com o cache
  feito" sugere apagar antes. (2) "Chega à cena 3D" depende do travamento depois do save (O0.18.3), que é outro defeito:
  o critério do O5 é a carga completa nas duas partidas, sem violação de acesso em `nvoglv64.dll`, e a linha no log.
  (3) Anotar o total da linha por jogo: 0 no FE, no Bananza e no Pokopia quer dizer SPIR-V igual ao de antes (medido:
  `center-smooth` e `center-flat` idênticos byte a byte com e sem a correção local) e é o que sustenta dispensar o A/B
  (`AGENTS.md` 4); total maior que 0 põe o jogo na próxima medição. (4) 5.10: no caminho comum fica um desvio por leitura
  de atributo emitida e uma comparação por módulo, só na tradução. Alternativa: escrever os quatro pontos no fechamento.
- **[D] O5-D5 (o que o conserto desatualiza):** `tools/native-interpolation-harness/mutants.py` (o padrão de
  `ipa-backend-centroid-load-dropped` precisa continuar casando uma vez; as mutações novas entram ali, não à mão); o nome
  do caso, "preserves generic and reciprocal W locations", passa a dizer o contrário do que ele afirma (medido: o caso
  atual exige o defeito e falha com a correção em `sampled.size()`, 1 contra 2); `native-shader-gaps.md` S10.1 ("Vulkan
  emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w") vira conclusão retirada (5.4); os caminhos afetados
  incluem o OpenGL com SPIR-V (`gl_shader_cache.cpp` chama `EmitSPIRV`), e GLSL e GLASM seguem recusando o que o SPIR-V
  passa a aproximar. Alternativa: listar no fechamento e no prompt.
- **[D] O5-D6 (graus):** a inclusão do `PointCoord` não tem grau: a frase citada da especificação é só do `FragCoord`, e
  o braço P o deixou na função, então não há rodada a favor nem contra. A justificativa de classe é verificada na fonte
  do glslang: ele recusa `interpolateAt*` sobre o que não for entrada do usuário (`ParseHelper.cpp`, "first argument must
  be an interpolant"; `gl_FragCoord` e `gl_PointCoord` têm classe própria, `EvqFragCoord` e `EvqPointCoord`, em
  `BaseTypes.h`), então nenhum compilador de referência emite essa forma para nenhum dos dois. O risco
  (b) é menor do que o rascunho diz: para `interpolateAtCentroid(v.x)` o glslang emite exatamente o ponteiro de
  componente (um componente é `EOpIndexDirect`; só `EOpVectorSwizzle` é invertido, `GlslangToSpv.cpp`). O0.18.4 omite da
  lista da reversão `policy_registry.h` (dois nomes observados) e a chamada de contador nos rasterizadores; a conclusão
  não muda. Alternativa: pôr esses graus no fechamento.
- **Fora do diff:** (1) [D] `clip_distance_written` é `static` em `spirv_emit_context.h`, uma cópia por unidade de
  tradução: `EmitSetAttribute` marca a sua, e o prólogo (`emit_spirv_special.cpp`) lê outra, sempre vazia; a cópia
  marcada é escrita sem sincronização pelas threads que traduzem (corrida de dados, 5.2). O resultado não muda (os zeros
  do prólogo vêm antes dos stores do programa). Preexistente (`1098cea`) e independente; achado ao ler o cabeçalho onde
  entra o contador novo. (2) [D] O frontend Ampere direto (`ops_attr.cpp`, `Visitor::IPA`; só com `EDEN_NATIVE_FRONTEND`)
  lê centroid como centro para todo atributo, genéricos inclusive, sem contador nem log; achado por busca de "centroid".
  Os dois ficam como pedido ao planejador.

**Rodou:** `native-interpolation-harness/run.sh` em `97d644a` sem mudança, como base da sonda: 2 casos / 539 asserções e
quatro módulos no `spirv-val --target-env vulkan1.0` (confere com S10.1). Sonda nova, motivada pela cláusula condicional
do `PointCoord` e pela ordem do braço P: correção mínima aplicada no ambiente (2 arquivos, não commitada) e 3 casos
(asserções do rascunho; `PointCoord`; estágio) contra 10 variantes do emissor. Com a correção: 3 casos / 788 asserções,
seis módulos aceitos pelo `spirv-val`. Sem o ramo novo (igual ao `dev`): caem os dois primeiros casos. Mutações do
rascunho: 3 de 3 derrubadas por asserção. `PointCoord` deixado na função: só cai o caso do `PointCoord`. Checagem de
estágio depois do ramo: só cai o caso de estágio. Genérico em `OpLoad` (duas formas) e contador contando `Default`:
caem. O `native_interpolation.cpp` atual contra a correção: 1 asserção falha (sem ela, 2 casos / 535). `cmp` dos módulos
com e sem a correção. Leitura de `Vulkan-Docs`, `SPIRV-Tools` e glslang por `raw.githubusercontent.com`.
**Não rodou:** `mutants.py` do harness e os casos de IR do `ir_suite.sh` (código de S10 sem mudança, relatados em S10.1
e S10.5); sanitizers (a sonda confere a forma do módulo, sem suspeita de memória); `msvc-check` (nenhum código
commitado); `native-hmma-harness` (a correção local não tocou `emit_spirv.cpp`); driver, jogo e `tests.exe` (Windows).
O Sirit v1.0.5 veio arquivo a arquivo pela tag (o proxy recusa o arquivo compactado), sem conferir o hash do
`cpmfile.json`; `spirv-val` 2025.1 do `apt`.

### O0.19.2 Desenho fechado do O5 (planejador, 2026-11-10; sobre `375d1a8`)

Substitui o rascunho O0.19 e responde ao parecer O0.19.1. **O codador lê só esta seção.** O5-B1 aceito como o parecer pede;
o fechamento não traz mecanismo que o revisor não tenha visto, então segue ao codador sem delta (`AGENTS.md` 2).

- **Problema (verificado em `emit_spirv_context_get_set.cpp`, `EmitGetAttribute`, lambda `load`; medido pelo revisor na
  desmontagem do módulo `centroid-smooth`):** uma leitura `IR::AttributeSample::Centroid` de `PositionX..W` ou de
  `PointSpriteS/T` emite `OpInterpolateAtCentroid` sobre uma cadeia de acesso da variável do builtin `FragCoord` ou
  `PointCoord`. O Vulkan não tem `FragCoord` centroid (`Vulkan-Docs`, `interfaces.adoc`), o glslang recusa a forma para os
  dois builtins (`ParseHelper.cpp`, "first argument must be an interpolant"), o `spirv-val` a aceita, e o driver da NVIDIA
  cai ao criar o pipeline (O0.17.1; braço P de O0.18.3, medido, duas partidas).
- **Mecanismo, em `EmitGetAttribute`, nesta ordem:**
  1. leitura não centroid, ou genérico flat: `OpLoad`, como hoje;
  2. centroid fora do estágio de fragmento, ou de tipo que não é F32: a recusa de hoje ("Centroid interpolation outside a
     floating-point fragment input"), **antes** de qualquer ramo de builtin;
  3. centroid de entrada builtin (`PositionX..W`, `PointSpriteS/T`): `OpLoad`, contado no contexto;
  4. centroid de genérico: `OpInterpolateAtCentroid` sobre o ponteiro de componente, como hoje. A capacidade
     `InterpolationFunction` só é declarada aqui.
- **Contagem e log (nada silencioso):** `EmitContext` (`spirv_emit_context.h`) ganha dois contadores públicos por módulo:
  leituras centroid de `PositionW` baixadas para carga, e as demais (`PositionX/Y/Z`, `PointSpriteS/T`). `EmitSPIRV`
  (`emit_spirv.cpp`), depois de montar o módulo, soma os dois em totais do processo (`std::atomic<u64>`) e, se o módulo
  tiver algum, emite `LOG_WARNING(Shader_SPIRV, ...)` com os dois totais nos 32 primeiros módulos e depois em um a cada
  1024: o limitador que `NoteRejectionEvent` (`shader_cache.cpp`) já usa. O log fica em `EmitSPIRV` porque o harness de
  interpolação compila o emissor sem o logger.
- **Decisão registrada (`AGENTS.md` 5.8):** a posição lida no centro do fragmento no lugar do centroid é concessão
  declarada. Alcance (verificado por leitura, O5-D1): no cancelamento de perspectiva (`TranslatorVisitor::IPA`) o programa
  multiplica `a × W` pelo recíproco do seu próprio `PositionW`; com as duas leituras virando o mesmo `OpLoad` o varying
  sai no centroid, exato a menos de arredondamento. Aproximado fica o uso direto de posição ou de `PointCoord` centroid e
  o programa que mistura localizações, e só com rasterização multisample. Recusar derrubaria os draws de quase todo
  programa com varying centroid. **O que a derrubaria:** borda de geometria errada em alvo multisample. Saídas exatas, se
  aparecer: varying extra com a posição de clip (muda a interface entre estágios) ou baricêntricas centroid por extensão
  (hipótese, não testada). Que os programas do Ocarina sigam o padrão `(a × W) × rcp(W)` é hipótese.
- **Dono, thread e lifetime:** os contadores do contexto vivem com a tradução; os totais do processo são atômicos, só
  somados e lidos para o log, pelas threads que traduzem. Nenhum outro estado.
- **Não muda:** IR, frontend e lowering; a recusa centroid fora do fragmento; a recusa de `RescalingPass` (`VisitMark`)
  para posição centroid por shuffle, que tem de ficar (sem ela a leitura marcada sairia no centro sem contar); a leitura
  centroid de genérico (o glslang emite a mesma forma para `interpolateAtCentroid(v.x)`); os backends GLSL e GLASM, que
  continuam recusando; `CACHE_VERSION` (o SPIR-V é regerado em toda criação de pipeline, inclusive na carga do disco).
- **Caminhos afetados:** todo programa nativo de fragmento com leitura centroid de posição ou de `PointCoord`, no Vulkan e
  no OpenGL com SPIR-V (`gl_shader_cache.cpp` chama `EmitSPIRV`). Módulo sem essas leituras sai igual byte a byte (medido
  pelo revisor nos módulos `center-*`).
- **Testes (`tools/native-interpolation-harness`; `native_interpolation.cpp`; mutações no `mutants.py` do harness, não à mão):**
  - o caso SPIR-V existente muda de nome (hoje afirma o defeito) e passa a conferir, nas quatro combinações: centroid e
    não flat, exatamente um `InterpolateAtCentroid`, sobre o genérico; centroid e flat, nenhum, e capacidade ausente;
    nenhum interpolante chega, pelas cadeias de acesso, a variável decorada `BuiltIn` (pelas decorações do módulo); a
    leitura de `PositionW` é `OpLoad` de cadeia em `input_position`; contador de `PositionW` 1 com centroid e 0 sem;
  - **caso obrigatório de `PointSpriteS/T` centroid** (fecha O5-B1): nenhum `InterpolateAt*`, capacidade ausente, duas
    cargas de variável `BuiltIn PointCoord`, contador das demais leituras 2 com centroid e 0 sem;
  - caso de estágio: leitura centroid de posição em `VertexB`, `Geometry` e `TessellationEval` lança a recusa;
  - **mutações, cada uma derrubando por asserção, controle 0:** função de interpolação de volta à posição; de volta ao
    `PointCoord`; contador sem incremento; capacidade declarada sempre que a flag for centroid; checagem de estágio depois
    do ramo de builtin; e a existente `ipa-backend-centroid-load-dropped`, cujo padrão tem de continuar casando uma vez;
  - módulos gravados passam no `spirv-val --target-env vulkan1.0` quando `SPIRV_VAL` estiver definido.
- **Medidas e validação:** o harness acima; `tools/native-hmma-harness` (executa `EmitSPIRV` sem o logger: confere que
  módulo com contadores zero não alcança a linha); `msvc-check`. A linha de log só o Windows confirma. **Windows:**
  `tests.exe "[native-interpolation]"`; Ocarina, primeira partida **mantendo o `vulkan.bin` atual** (reprodução direta de
  O0.17), segunda com o cache refeito: a carga completa nas duas, sem violação de acesso em `nvoglv64.dll`, e a linha da
  aproximação com os totais. O travamento depois do save (O0.18.3) é outro defeito e não entra neste critério. FE, Bananza
  e Pokopia abrindo, anotando o total da linha em cada um: zero quer dizer SPIR-V igual ao de antes e dispensa o A/B;
  maior que zero põe o jogo na próxima medição. Custo com tudo igual (5.10): um desvio por leitura de atributo emitida e
  uma comparação por módulo, só na tradução.
- **Deixas do revisor:** O5-D1 incorporada (decisão e alcance acima; verificado por leitura). O5-D2 incorporada
  (limitador existente, contador dividido, `native-hmma-harness`; verificado em `shader_cache.cpp`). O5-D3 incorporada
  (ordem do mecanismo, "Não muda", caso e mutação). O5-D4 incorporada (roteiro do Windows). O5-D5 incorporada
  (`mutants.py`, nome do caso, caminhos afetados; a frase de S10.1 fica marcada como retirada em `native-shader-gaps.md`
  pelo planejador). O5-D6 incorporada (graus do `PointCoord` e do genérico por componente). Fora do diff:
  `clip_distance_written` e o centroid do frontend Ampere direto viram itens abertos em `handoff-planner.md` 6.
- **Pare se:** o conserto pedir mudança no IR, na interface entre estágios ou em arquivo de produção além de
  `emit_spirv_context_get_set.cpp`, `spirv_emit_context.h` e `emit_spirv.cpp`.

### O0.19.3 Relato: leitura centroid de builtin vira carga contada (planejador no papel de codador, 2026-11-10; `a5980c2..09ad43f`)

Implementado pelo planejador por autorização do usuário (2026-11-10, sessão noturna: o codador em segundo plano foi derrubado
pelo limite de uso da conta com o conserto pela metade). **A revisão do diff continua devida** antes do `main`.

- **Feito, como em O0.19.2:** `EmitGetAttribute` (`emit_spirv_context_get_set.cpp`) mantém a ordem carga comum, recusa de
  estágio, ramo de builtin (carga contada), função de interpolação só no genérico; `EmitContext` ganhou
  `centroid_position_w_loads` e `centroid_builtin_loads`; `EmitSPIRV` (`emit_spirv.cpp`, `NoteCentroidBuiltinLoads`) soma os
  totais do processo e emite a linha `Centroid reads of fragment builtins taken at the fragment center` nos 32 primeiros
  módulos e depois em um a cada 1024.
- **Testes (`native_interpolation.cpp`):** o caso SPIR-V que afirmava o defeito foi reescrito e renomeado; entraram o caso
  obrigatório do `PointCoord` (O5-B1) e o de estágio (`VertexB`, `Geometry`, `TessellationEval`). A conferência "nenhum
  interpolante chega a variável `BuiltIn`" usa as decorações do módulo.
- **Rodou (nuvem, GCC):** `native-interpolation-harness/run.sh`: 4 casos / 811 asserções; seis módulos aceitos pelo
  `spirv-val --target-env vulkan1.0` (os quatro de antes mais `center-pointcoord` e `centroid-pointcoord`).
  `mutants.py` do harness, as seis mutações do emissor: 6 de 6 derrubadas por asserção, controle 0 de 4, controles do
  executor 10 de 10 (`ipa-backend-centroid-load-dropped` 1, `ipa-position-interpolated-again` 1,
  `ipa-pointcoord-interpolated-again` 1, `ipa-builtin-load-uncounted` 2, `ipa-capability-on-any-centroid` 2,
  `ipa-stage-check-after-builtin` 1). `native-hmma-harness/run.sh` (compila e executa `EmitSPIRV` sem o logger): 4 casos,
  3 passam e 1 é pulado por falta do dump bruto, como previsto no README; 448.942 asserções.
  `msvc-check a5980c2`: `4 file(s): 4 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s)`.
- **Não rodou:** os grupos de frontend e de IR do `mutants.py` e o `ir_suite.sh` (nenhum arquivo deles mudou); sanitizers
  (o caso confere a forma do módulo); `tests.exe`, driver e jogo (Windows).
- **Não compilou na nuvem:** nenhum dos três arquivos de produção ficou sem compilar (GCC nos dois harnesses).
- **Só o Windows confirma:** a linha de log; o Ocarina passando da carga com o `vulkan.bin` atual e com o cache refeito;
  o total da linha em FE, Bananza e Pokopia (zero dispensa o A/B). Roteiro em O0.19.2.
- **Lacunas locais decididas:** nomes dos contadores e de `NoteCentroidBuiltinLoads`; a mensagem do `run.sh` passou a
  contar os módulos em vez de dizer "four".

### O0.19.4 Parecer do diff sobre `09ad43f` (revisor, 2026-11-10)

**Veredito:** aprovado. [B] abertos: nenhum. O diff (`a5980c2..09ad43f`, seis arquivos, três de produção) cumpre o fechamento
O0.19.2 e fecha O5-B1; os quatro pontos do pedido estão abaixo, cada um com arquivo e símbolo. Lido em `98411b5`, que contém
`c2dde0a`; os arquivos da faixa não mudam entre os dois (`git diff c2dde0a HEAD` não os toca).

- **Pergunta 1, ordem em `EmitGetAttribute` (`emit_spirv_context_get_set.cpp`, lambda `load`): confere (verificado por leitura).**
  (1) `Flags<AttributeSample>() != Centroid || flat` devolve `OpLoad`; (2) `ctx.stage != Stage::Fragment || type != F32[1]`
  lança `NotImplementedException`, **antes** de qualquer ramo de builtin; (3) `if (builtin)` incrementa
  `centroid_position_w_loads` (quando `attr == PositionW`) ou `centroid_builtin_loads` e devolve `OpLoad`; (4) só depois
  `AddCapability(InterpolationFunction)` e `OpInterpolateAtCentroid`, alcançado apenas pelo genérico. Os quatro chamadores com
  `builtin = true` são `PositionX..W` e `PointSpriteS/T`; `TessellationEvaluationPoint*` fica sem a marca e continua
  recusando fora do fragmento. Os dois arquivos de produção além do emissor são `spirv_emit_context.h` (dois `u32`) e
  `emit_spirv.cpp`; o "Pare se" não disparou e IR, frontend, lowering, GLSL e GLASM não aparecem na faixa.
- **Pergunta 2, `PointSpriteS/T` (fecha O5-B1): sim.** O caso "Native centroid SPIRV loads PointCoord without an interpolation
  function" (`native_interpolation.cpp`) é incondicional (nenhuma cláusula "senão a lacuna vai no relato"; o relato diz que
  entrou) e afirma, com e sem centroid: capacidade ausente, `interpolants` vazio, `LoadsOfBuiltin(PointCoord) == 2` pelas
  decorações do módulo, `centroid_builtin_loads == 2` com centroid e 0 sem, `centroid_position_w_loads == 0`. A mutação
  própria é `ipa-pointcoord-interpolated-again` (`tools/native-interpolation-harness/mutants.py`, grupo de
  `emit_spirv_context_get_set.cpp`), que devolve a função de interpolação a `PointSpriteS`; pela leitura, ela deixa
  `interpolants.size() == 1`, uma carga a menos e contador 1, e o relato a conta derrubada por asserção (1; evidência
  recebida, `validation-log.md`). Fecha a condição que o O0.19.1 pôs ao O5-B1 (caso obrigatório, mutação própria, cláusula
  condicional removida).
- **Pergunta 3, deixas O5-D1 a O5-D6 que o fechamento diz "incorporada":**
  - **D1:** decisão e alcance estão no fechamento (O0.19.2) e o cabeçalho explica o motivo da separação do W
    (`spirv_emit_context.h`, comentário dos contadores). No diff, o efeito é o desenho: o W vira `OpLoad` e os dois W do
    cancelamento de perspectiva são o mesmo valor. Está no diff (como código) e no doc (como decisão).
  - **D2:** contador dividido em `centroid_position_w_loads` e `centroid_builtin_loads` (`EmitContext`); soma e linha em
    `NoteCentroidBuiltinLoads` (`emit_spirv.cpp`) com o ritmo "32 primeiros, depois um a cada 1024", o mesmo de
    `NoteRejectionEvent` (`shader_cache.cpp`); `native-hmma-harness` rodado (relato). Está no diff. Ver [D] O5-D7 sobre o
    limitador ser uma cópia.
  - **D3:** ordem do mecanismo, caso de estágio (`VertexB`, `Geometry`, `TessellationEval`, `REQUIRE_THROWS_AS`) e a mutação
    `ipa-stage-check-after-builtin`. Está no diff.
  - **D4:** roteiro do Windows (vulkan.bin atual na primeira partida, critério sem o travamento pós-save, total da linha por
    jogo): é do fechamento, não do diff; chegou a `handoff-planner.md` 3 (linha do O5). Conferido lá.
  - **D5:** `mutants.py` ampliado com as cinco mutações novas e a existente intacta; o caso antigo foi reescrito e renomeado
    ("interpolates only the generic and loads the fragment position"); `run.sh` passou a contar os módulos em vez de dizer
    "four"; a frase de S10.1 está marcada **Retirado** em `native-shader-gaps.md` e na tabela de retiradas de
    `handoff-planner.md`; os caminhos afetados (OpenGL com SPIR-V) estão no fechamento. Está no diff e nos docs.
  - **D6:** os graus estão no fechamento (spec só para `FragCoord`; glslang para os dois; `PointCoord` como hipótese de
    alcance). Está no doc; o código repete a frase mais forte (ver [D] O5-D8).
  - **Fora do diff** (`clip_distance_written` e o centroid do frontend Ampere direto): estão em `handoff-planner.md` 6, como
    o fechamento diz.
- **Pergunta 4, `NoteCentroidBuiltinLoads` (`emit_spirv.cpp`): só alcança o log com contador diferente de zero (verificado por
  leitura).** A primeira instrução é `if (ctx.centroid_position_w_loads == 0 && ctx.centroid_builtin_loads == 0) return;`,
  antes dos `static std::atomic` serem tocados e antes do `LOG_WARNING`. O único chamador é `EmitSPIRV`, depois de
  `RewriteOpcodes`. Sem leitura centroid de builtin o custo é uma comparação por módulo, como o fechamento declara. O
  `native-hmma-harness` liga com `-Wl,--unresolved-symbols=ignore-all`, então um módulo que chegasse à linha chamaria símbolo
  nulo (SIGSEGV); 4 casos sem crash dizem que os módulos dele não chegam (os casos dele não leem centroid, então isso prova o
  ramo de contadores zero e só ele). A linha em si, o ritmo e `Shader_SPIRV` só o Windows confirma. Aritmética conferida:
  `position_w += x` e `++modules` devolvem o valor novo; o log mostra totais coerentes com o módulo que o emitiu, e a corrida
  entre `count` e os totais é só de leitura para o log.
- **[D] O5-D7 (limitador copiado):** o limitador é a quarta cópia do padrão "32, depois 1024" (`NoteRejectionEvent`,
  `vk_rasterizer.cpp`, `kepler_compute.cpp`, agora `NoteCentroidBuiltinLoads`). O fechamento diz "o limitador que
  `NoteRejectionEvent` já usa" (o padrão, não a função, que é local a `shader_cache.cpp`). Aceito: não há helper
  compartilhado e criá-lo tocaria outros arquivos. Alternativa, no dia em que o padrão custar uma quinta cópia: um helper
  `common/` de "log limitado".
- **[D] O5-D8 (comentário mais forte que o grau):** o comentário em `EmitGetAttribute` e o do cabeçalho dizem que o Vulkan
  não tem posição centroid para `FragCoord` **e** `PointCoord`. A frase da especificação é só do `FragCoord`; para o
  `PointCoord` o grau é o do glslang (recusa a forma, `ParseHelper.cpp`) mais a hipótese de classe (O0.19.1 O5-D6; não li a
  fonte de novo). Alternativa: "FragCoord has no centroid location and glslang refuses interpolateAt* on either builtin".
- **[D] O5-D9 (lacunas finas de teste):** (1) a mutação do `PointCoord` altera só `PointSpriteS`; a de `PointSpriteT` é
  coberta pelas mesmas asserções (a contagem de `interpolants` e de cargas), pela leitura, mas não tem mutação própria.
  (2) Nenhum caso lê `PositionX/Y/Z` com centroid: a classificação "PositionW vs demais" só é exercida para W e para
  `PointCoord`. Uma troca `attr == PositionW` por `attr == PositionW || attr == PositionX` passaria. Efeito: só a linha de
  log (observabilidade); o SPIR-V não muda. Alternativa: uma leitura de `PositionX` no caso de posição, contador "outras" 1, e
  a mutação correspondente. Nenhum dos dois volta ao revisor.
- **Fora do diff:** nada novo. Os dois achados do O0.19.1 seguem em `handoff-planner.md` 6.

**Rodou:** só leitura do diff, dos três arquivos de produção, do caso, do `mutants.py`, do `run.sh`, e conferência cruzada
de fechamento, relato, quadro, `validation-log.md`, `handoff-planner.md` e `native-shader-gaps.md`. Contagens recebidas, não
repetidas (relato e linha de `a5980c2..09ad43f` do `validation-log.md` batem entre si: 4 casos / 811 asserções, seis mutações
do emissor, controle 0 de 4, `native-hmma-harness` 4 casos, `msvc-check` 4 verificados e 0 achados).
**Não rodou:** harness, `mutants.py`, sanitizers e `msvc-check` (já rodados e relatados com contagem conferível, sem sinal de
que o relato diverge do diff; o diff lido não mudou depois do relato, que cita `09ad43f`); driver, Ocarina e os outros jogos
(Windows). O que o aprovado não cobre: que a queda do driver some (rodada do Windows, `handoff-planner.md` 3) e que a
aproximação seja inócua nos programas reais (hipótese do cancelamento de perspectiva, O0.19.2).

### O0.19.5 Fechamento das deixas do parecer O0.19.4 (planejador, 2026-11-10; sobre `0d4d056`)

Nenhuma volta ao revisor (`AGENTS.md` 2: só [B] volta). O que pede código está em
`history/mechanical-lot-2026-11-10.md`, M7.

| Deixa | Decisão | Motivo e grau |
| --- | --- | --- |
| O5-D7 (limitador copiado) | descartada por ora | o parecer aceita a quarta cópia; um helper tocaria três arquivos fora do item. A quinta não nasce como cópia: o próximo uso (`gpu-contract-inventory.md` 7.9.23, item 5) pede o limitador como função pura. Migrar as quatro cópias vira pedido mecânico quando esse helper existir |
| O5-D8 (comentário mais forte que o grau) | incorporada | os comentários de `EmitGetAttribute` e de `spirv_emit_context.h` passam a dizer o que tem fonte: a especificação só fala do `FragCoord`; para o `PointCoord` é o glslang que recusa a forma. Mecânica, M7. Grau: o do parecer e de O0.19.1 O5-D6; não reli as fontes |
| O5-D9 (lacunas finas de teste) | incorporada | leitura centroid de `PositionX` no caso de posição (contador das demais leituras 1) com a mutação que troca a classificação, e mutação própria para `PointSpriteT`. Localizada (ferramenta de evidência), M7. Efeito do que falta hoje: só a linha de log; o SPIR-V não muda (verificado pelo revisor por leitura) |

### O0.20 Cena 3D lavada: primeira leitura dos logs (planejador, 2026-11-10; build `90c3bae`; zip `vibeden-logs-20261110-084225`)

O Ocarina passou da carga e do save nas duas partidas do dia (`20261110-084023`, janelas em `0`; `20261110-084219`, sem
chave) e ficou ~20 a 40 s na cena 3D a 28–30 FPS. **A queda do driver (O5) não se repetiu** e a linha `Centroid reads of
fragment builtins` aparece (15 módulos, total `PositionW` 51, demais 0). A imagem do usuário mostra a cena quase branca,
com os objetos como silhuetas bege; interface certa.

- **Reprodução (`AGENTS.md` 8, passo 1):** build `90c3bae`, `Release`, Vulkan, `gpu_accuracy=Low`, NVIDIA; cena logo depois
  de carregar o save; a cena sai igual nos dois braços (usuário, 2026-11-10). Logs em `docs/logs/2026-11-10-janelas-90c3bae/`.
- **O que os logs mostram na entrada da cena (verificado, igual nos dois braços):**

  | Sinal | `base` | `win0` | Onde nasce |
  | --- | --- | --- | --- |
  | pipelines gráficos que não se criam: `Unresolved buffer-backed texture expression` (`SelectU32` 128, `Phi` 8, `CompositeExtractU32x2` 1) | 137 | 135 | `texture_pass.cpp`, `MakeInst`: o handle de textura vem de uma tabela em buffer e a raiz da expressão é uma seleção, que `BufferTexture::Tracker::FindForUse` não resolve |
  | draws recusados (`Native graphics draw failed`), total do contador | 63.488 em ~20 s | 155.648 em ~45 s | `vk_rasterizer.cpp`; ~3 mil por segundo contra ~18 mil desenhados |
  | dispatches de compute pulados | 36 | 42 | barreira com cancelamento `0x942` (3 programas) e `Native compute pipeline unavailable` |
  | programas gráficos recusados no tradutor | `swizzled add` 3, ISBERD de geometria 1 | iguais | `native-shader-gaps.md` S12 (ISBERD e barreira já abertos) |

- **Localização (passo 2), hipótese:** "desenhado errado" por falta de passes, não por precisão. Cerca de um em cada sete
  draws da cena é recusado, e a família nova (handle de textura de tabela escolhido por `SelectU32`/`Phi`) responde pela
  quase totalidade dos pipelines que falham. **Não está demonstrado que ela é a primeira divergência:** um compute pulado
  (exposição, lista de luzes) também daria uma cena estourada. Os logs não separam as duas.
- **Não é:** o 7.9 nem as janelas (mesmos sinais e contagens com as janelas em `0`; zero `native storage range clipped`);
  o O5 (nenhuma queda).
- **Próximo passo, em ordem de custo:**
  1. **família nova, S13 em `native-shader-gaps.md`:** dump dos programas (`dump_guest_shaders`, cache de shaders do jogo
     fora do lugar) da entrada da cena, para ler a forma da seleção antes de qualquer desenho. É a única das famílias sem
     item e a de maior contagem;
  2. se a imagem continuar lavada com a S13 aceita: captura ao vivo no Nsight (`AGENTS.md` 8) do quadro, olhando o passe
     que escreve a cor final e os dispatches pulados antes dele;
  3. barreira `0x942` e ISBERD seguem como estão em S12.
- **O que derrubaria a hipótese:** a S13 aceita, zero draws recusados por ela, e a cena igual.

### O0.21 FPS da cena 3D: cai para ~7 ao andar (planejador, 2026-11-10; build `8dc7044`; partida `20261110-092024`)

Relato do usuário: os ~30 FPS da cena parada "eram enganosos"; andando pelo cenário o jogo fica em ~7 FPS. Medido na
partida citada: a thread de trás satura em ~19 mil draws/s (96% ocupada) e os draws por quadro sobem de ~650 para ~2.800.
A análise está em `gpu-contract-inventory.md` 7.5.26: até 44% do tempo dela vai para `query prepare`, um pacote de
segmentos de oclusão por draw. É custo do 7.5 (item 7.5-D2, agora de prioridade alta), não do binding nativo. Na mesma
partida, 27% dos draws são recusados por falta de pipeline (O0.20), o que também muda quando a S13 entrar: mais draws
desenhados sobre uma thread que já está no limite.

### O0.22 Primeira partida com o S13 e o S13b: a cena aparece; três sintomas novos (planejador, 2026-11-10; relato e imagens do usuário, build `23ae305`, sem log ainda)

Relato do usuário, uma partida, sem o zip de logs. O build `23ae305` tem o S13, o S13b, o passo 1 de 7.5-D2 e o passo 2
**ainda com 7.5-B7 a B10 abertos** (`gpu-contract-inventory.md` 7.5.42).

- **A cena 3D aparece com cor, textura, sombra e luz** (imagem do usuário: Link dentro da casa, sem o branco de O0.20).
  É a primeira evidência, não medida, de que as recusas de S13 e S13b eram a causa da cena lavada (O6).
- **Sintomas novos, nenhum analisado:**
  1. depois de carregar o save, ~3 minutos de tela preta a 0 FPS antes de a cena e a música aparecerem;
  2. o processo com **14,1 GB** de memória no gerenciador de tarefas;
  3. **1 FPS** na cena, pelo contador da janela.
- **Hipóteses, para o log separar (nenhuma verificada):** (a) os ~150 programas que passaram a ser aceitos compilam
  pela primeira vez nessa partida, sem cache de pipelines em disco, e cada um leva tabelas grandes de descritores; isso
  explicaria os 3 minutos e sumiria na segunda partida; (b) o custo por draw do S13b (um descritor e uma decodificação de
  tabela por par de tipo e profundidade, S13b-D1) ou do passo 2 ainda sem correção; (c) a memória pode vir dos arrays de
  descritores, dos pipelines ou de algo anterior: **não há medida de memória de antes** (pendência antiga de
  `handoff-planner.md` 3), então "vazamento" ainda não se afirma.
- **Comparação de memória (usuário, 2026-11-10, gerenciador de tarefas, uma leitura cada):** o Fritchii v5.7 na mesma
  sala do Ocarina usa **4,9 GB** (e 65,8% de CPU); o nosso `23ae305` usava **14,1 GB** (e 22,9% de CPU). O usuário diz que
  4,9 GB é o que o nosso FE usava na véspera. Logo os ~9 GB a mais são **do nosso caminho no Ocarina**, não um piso do
  jogo nem do emulador: deixa de ser "sem referência" e vira defeito a localizar (se cresce sem parar ou se estabiliza
  ainda não se sabe). A CPU baixa do nosso lado, a 1 FPS, é coerente com uma thread só no limite.
- **Segunda leitura (usuário, 2026-11-10, build `fe5aea3`, com as correções do passo 2; sem log):** o tempo em preto
  "não mudou muito", ~2 minutos, numa abertura que não era a primeira; a barra não mostra shader em construção; o
  processo em **14,6 GB**, 26% de CPU e 4,5% de GPU; contador em 0 FPS no instante da imagem. **A hipótese (a), compilação
  da primeira partida, perde força:** a espera se repete com o cache já gravado e a GPU está ociosa. As correções do
  passo 2 não mudaram nem a espera nem a memória, o que afasta também o passo 2 como causa dos dois. Sobra o que entrou
  com o S13 e o S13b (tabelas de descritores e decodificação por par) ou algo anterior no caminho do Ocarina; só o log diz.
- **Analisado em `native-shader-gaps.md` S13.23 (log de `fe5aea3` e perfil de CPU):** os três sintomas têm a mesma causa. A
  tabela de texturas em buffer do Ocarina tem 180 mil registros e o S13b a liga inteira a cada draw: 7 ms por draw,
  0,3 FPS, e 15 GB de cópias por pipeline (estabiliza: não é vazamento). O que segue abaixo ficou respondido.
- **O que falta para analisar:** o zip de `logs -Pack` dessa partida; uma segunda partida igual, para ver se os 3
  minutos se repetem com o cache de pipelines já em disco; o FPS depois de um minuto na cena; a memória do processo ao
  longo da partida (sobe sem parar, ou estabiliza).

## Item O1: K1, arbitragem de 64 bits (O1.2 a O1.7; rascunho O1 e revisão O1.1 no registro)

### O1.2 Desenho fechado do K1 (planejador, 2026-11-08, árvore `22f653a`)

Substitui O1 com as deixas de O1.1. Classe contrato. Sem [B] na revisão; não volta ao revisor antes de codar, salvo o
gatilho do passo 0.

0. **Primeiro passo, antes do código: confirmar o ABI numa fonte verificável** (definições de SVC do Atmosphère,
   `svc_definitions.hpp`/`svc_types`, ou libnx `svc.h`), com link e trecho no relato: número e valor do tipo 3, largura
   e sinal do argumento `value` em `WaitForAddress` nos ABIs de 64 e de 32 bits, e como o 32 bits passa um valor de
   64 bits (se passar). Se a fonte disser que o ABI de 32 bits também aceita o tipo 3 com valor de 64 bits, ele entra
   no mesmo item (não é delta: só muda qual wrapper amplia). Se contradisser outra coisa do O1 (por exemplo, o tipo 3
   ter outro número ou outra semântica), parar e reportar.
1. **Fonte geradora e gerado juntos, sem regenerar tudo:** o gerador está fora de sincronia com o versionado (conferido
   pelo planejador em 2026-11-08: rodar `tools/svc_generator.py` produz ~2.500 linhas de diferença nos dois arquivos,
   inclusive listas Python impressas cruas no `svc.h`). Por isso: mudar a definição em `tools/svc_generator.py` (`:63`,
   hoje `s32`) **e** editar à mão só os trechos correspondentes de `svc.cpp`/`svc.h`, com o mesmo texto que o gerador
   produziria para essas linhas; não rodar o gerador sobre a árvore. A dessincronia fica registrada como item aberto. Os wrappers
   `WaitForAddress64`/`WaitForAddress64From32` convergem em `svc_address_arbiter.cpp:89-101`; a ampliação segue o ABI
   confirmado no passo 0.
2. **Valor `s64` na cadeia** (`WaitForAddress`, `KProcess::WaitAddressArbiter`, `KAddressArbiter::WaitForAddress`).
   **Tipos 0, 1 e 2 usam os 32 bits baixos interpretados como `s32`, exatamente como hoje** (inclusive a comparação
   com sinal do `WaitIfLessThan` com valores negativos); só o tipo 3 usa os 64 bits.
3. **`WaitIfEqual64`:** alinhamento de 8 bytes (`ResultInvalidAddress`); leitura de 64 bits **com validação real**
   (`ResultInvalidCurrentMemory` se a faixa de 8 bytes não for válida), num helper novo; o `ReadFromUser` de 32 bits
   (`k_address_arbiter.cpp:29-32`, que sempre devolve true) não muda nesta entrega. Comparação de 64 bits e
   enfileiramento sob a mesma trava do scheduler do `WaitIfEqual`; timeout, término e sinal iguais ao tipo 2.
   `SignalToAddress` não muda.
4. **`IsValidVirtualAddressRange`** (`core/memory.cpp:919-929`): recusa `base + size` com volta, preservando o
   comportamento atual da faixa vazia (`size == 0`).
5. **Testes:** os de O1, com estas separações: a leitura de 8 bytes alinhada a 8 nunca cruza página (não fabricar esse
   caso); os casos multipágina e de volta ficam no teste do helper de faixa. Pelo menos um teste alcança o **wrapper
   efetivo** (para a mutação de truncamento de X2 derrubar), além dos testes de árbitro. O que só roda no `tests.exe`
   é declarado. Mutações: comparar 32 bits no tipo 3; alinhamento de 4 no tipo 3; truncar no wrapper; tipos 0–2
   passando a comparar 64 bits; faixa com volta aceita.
6. **Grau da evidência (O1.1):** K1 continua hipótese forte da causa do boot; a falta do tipo 3 é fato independente.
   Se o boot avançar, apoia a hipótese; se o mesmo `0xF001` persistir, identificar a SVC com `Kernel_SVC:Trace`, sem
   concluir que a comparação de 64 bits falhou.

**Validação no Windows:** build, `tests.exe`, Ocarina até onde chegar (log com estatística), uma abertura do FE e do
Bananza (sem A/B: não é caminho quente).

### O1.3 Entrega K1 (codador, 2026-11-08; base `0e1980b`)

Produção `a140e7d`; testes/harness `029ca23`. Implementação disponível para o build do usuário,
com os gates Windows abaixo ainda **não executados**. K1 continua hipótese forte do bloqueio do Ocarina;
não se declarou boot corrigido nem validação do scheduler com o harness puro.

**Passo 0, antes de editar código: ABI confirmado por fonte externa acessível.** Atmosphère, revisão
[`6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138`](https://github.com/Atmosphere-NX/Atmosphere/tree/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138):
- [`svc_types_common.hpp:276`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/svc_types_common.hpp#L276):
  `ArbitrationType_WaitIfEqual64 = 3`.
- [`svc_definition_macro.hpp:70`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/svc_definition_macro.hpp#L70):
  `HANDLER(0x34, Result, WaitForAddress, ... INPUT(int64_t, value), INPUT(int64_t, timeout_ns))`.
- [`kern_svc_address_arbiter.cpp:95-106`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libmesosphere/source/svc/kern_svc_address_arbiter.cpp#L95):
  **ambos** `WaitForAddress64` e `WaitForAddress64From32` recebem `int64_t value` e encaminham
  `WaitForAddress(address, arb_type, value, timeout_ns)` sem recusa do tipo 3 no segundo.
- [`svc_codegen_impl_layout.hpp`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/codegen/impl/svc_codegen_impl_layout.hpp):
  `ProcedureLayout::ProcessArgument` alinha o inteiro de 8 bytes ao par, e `SvcInvocationLayout` conserva
  os argumentos em registradores e aloca os da pilha nos primeiros registradores livres. Para esta assinatura:
  lp64 X0 endereço, W1 tipo, X2 valor, X3 timeout; ilp32 R0 endereço, R1 tipo, R2/R3 valor baixo/alto,
  R4/R5 timeout baixo/alto. Ambos são inteiros com sinal de 64 bits. Isso ativa a ampliação dos dois wrappers
  já autorizada em O1.2 passo 0, sem contradizer o fechamento.
- Corroboração independente: [libnx `svc.h`](https://github.com/switchbrew/libnx/blob/master/nx/include/switch/kernel/svc.h),
  consultado nesta sessão: `ArbitrationType_WaitIfEqual64 = 3` com comentário
  `Wait if the 64-bit value is equal to argument`, e
  `Result svcWaitForAddress(void *address, u32 arb_type, s64 value, s64 timeout);`.

**Mudança e escolhas locais.** Enum/validador/cadeia SVC/processo/árbitro ampliados. Helpers puros em
`address_arbiter_contract.h` são usados pela produção para alinhamento, comparação e leitura validada;
0/1/2 continuam usando o low word interpretado como s32, inclusive no decremento. Tipo 3 lê 8 bytes
validados sob a trava e conserva o mesmo protocolo de espera do tipo 2. SignalToAddress não mudou.
`virtual_address_range.h` é o laço usado por Memory, recusa volta antes de consultar páginas e evita
incremento com volta na última página. Preserva inclusive o comportamento antigo de tamanho zero:
base alinhada não consulta página; base desalinhada consulta a página da base. Não se fabricou leitura
alinhada de 8 bytes cruzando página; o caso multipágina pertence ao helper de faixa.

Não se executou o gerador sobre a árvore. Só definição e wrappers/protótipos correspondentes foram editados.
Conferência por importação isolada da definição (sem chamar main): linhas pretendidas dos dois wrappers
coincidem com as versionadas. O bug existente de `emit_lines` stringificar uma lista impediu uma comparação
literal inicial; a conferência comparou os elementos dessa lista, sem alterar o gerador fora da assinatura.
A dessincronia geral permanece aberta.

**Ambiente.** `dev` atualizado em `0e1980b`; clone não raso. Apt recusado por falta de permissão, sem
escalada: dependências oficiais em `/tmp/vibeden-deps` conforme lote 3: Catch2 3.7.1 amalgamado,
Boost 1.83 (inclui unordered_flat_map), fmt 10.1.1 dos .deb Debian extraídos; Python 3 existente.
Biblioteca Catch2 compilada O2, sem instrumentação; helpers e testes instrumentados nos builds sanitizer.
Todos os scripts Python invocados com `python3 -I`; executor comum inalterado.

**Executado na nuvem, saída 0, contagens lidas.**
- `sh tools/address-arbiter-harness/run.sh`: O2 e ASan+UBSan, sementes 1/11/12 por build.
  Cada rodada: **5 casos / 44 asserções** dos helpers + **2 casos / 20 asserções** dos wrappers.
  A extração dos wrappers compila exatamente GetArg/SetArg/Convert e os dois corpos reais, com interceptação
  apenas da chamada SVC seguinte; não compila svc.cpp inteiro nem testa scheduler/leitura real do kernel.
- `python3 -I tools/address-arbiter-harness/mutants.py`, `range`, `wrappers`:
  controles comuns **10/10** em cada comando, protocolo Catch2 fixed42; baseline **0/5**, **0/5**, **0/2**.
  **8/8 mutações compiladas e derrubadas por CHECK/REQUIRE**, uma combinação por mutante:

| Mutação | Caso que derrubou |
| --- | --- |
| Comparar low32 no tipo 3 | K1 equality includes both halves and the sign bit |
| Alinhar tipo 3 a 4 | K1 alignment is eight bytes only for type three |
| Legado igualdade em 64 | K1 legacy types compare signed low words |
| Legado menor-que em 64 | K1 legacy types compare signed low words |
| Ler faixa inválida | K1 invalid user range never reads memory |
| Aceitar faixa com volta | K1 virtual range checks every page and rejects wrap |
| Truncar X2 no corpo real | K1 real lp64 wrapper preserves X2 and timeout |
| Apagar metade R3 no corpo real | K1 real ilp32 wrapper gathers value r2 r3 and timeout r4 r5 |

Mutações em cópias/extratos; fonte restaurada por construção, não se reutilizou binário de compilação falha.
Uma tentativa inicial de ligar Catch2 duplicou main (0 casos); corrigido o empacotamento em /tmp e repetida
inteiramente a rodada. O primeiro build dos mutantes de wrapper recusou warnings preexistentes de parâmetros
não usados em result.h; o runner usa a mesma supressão da suíte para esse teste e a rodada completa passou.
ASan com `ASAN_OPTIONS=detect_leaks=0`; **vazamento não validado**. TSan não executado: os testes Linux deste
item são puros e não exercitam o scheduler.

**Só Windows, sem alegar execução.** `tests.exe "[k1],[k1-wrapper],[k1-kernel]"`: os dois casos de wrapper
compilam o corpo real de svc.cpp e interceptam só o destino SVC; o caso opt-in de kernel inicializa System,
usa os host processes/threads existentes e uma página de teste, e verifica high bits diferentes, timeout zero,
positivo, infinito/sinal, término, alinhamento, faixa inválida e regressão do tipo 2. Esse caso ainda não foi
compilado/executado nem teve sua sensibilidade a mutantes confirmada no Windows; não conta na cobertura medida.
As contagens 5+2 acima não incluem esse caso. Repetir os mutantes no alvo reconstruído confirma a integração
além do extrato. Nenhuma nova propriedade de dono/thread foi introduzida na produção.

Não se compilou na nuvem: `core/memory.cpp`, `core/hle/kernel/svc.cpp`,
`svc/svc_address_arbiter.cpp`, `k_address_arbiter.cpp`, nem os consumidores do `k_process.h` e o teste de kernel.
Também não se compilou o resto do emulador listado no AGENTS 6. Primeira compilação completa é MSVC.
Após build/testes: Ocarina com log/estatística, uma abertura de FE e Bananza; sem A/B por não ser caminho quente.
Se persistir 0xF001, identificar a SVC com Kernel_SVC:Trace. Nenhum jogo rodou na nuvem.

**Ajuste do fixture antes do build:** `e99ae16` mantém uma referência explícita ao KThread
antes de publicar seu ponteiro ao observador e só a solta após join. Sem isso, o callback poderia terminar,
a referência de RunOnHostCoreThread cair e o observador consultar um ponteiro já liberado. Escolha local de
lifetime do teste, sem mudar contrato de produção. O caso continua não compilado/executado na nuvem por AGENTS 6.

### O1.4 Revisão do diff K1 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: diff aprovado por leitura, sem [B]; validação Windows pendente.** Recorte: `a140e7d`,
`029ca23`, `e99ae16` contra O1.2, com o relato O1.3. Não é confirmação da causa nem do avanço do boot.
**Todos os bloqueantes desta parte: nenhum.** Referências abaixo relativas à raiz; verificado significa leitura.

- **[D] Fidelidade e ABI conferidos no código local.** Enum/validador aceitam 3; gerador e três declarações SVC
  usam s64. Os corpos reais preservam X2/X3 e reúnem R2/R3 e R4/R5, respectivamente
  (`src/core/hle/kernel/svc.cpp:504-517,1643-1649`; `tools/svc_generator.py:63`). Isso é coerente com os trechos e
  a fonte fixa do Atmosphère registrados em O1.3; não reconsultei a fonte externa nesta revisão. A ampliação do
  ABI de 32 bits estava expressamente autorizada em O1.2 passo 0. `Low32` preserva os bits baixos como s32;
  igualdade e menor-que antigos, inclusive o teste anterior ao decremento, usam esse helper. SignalToAddress não
  mudou (`address_arbiter_contract.h:10-25`; `k_address_arbiter.cpp:60,290,338`). A dessincronia geral do gerador
  continua aberta; não é justificativa para regenerar o resto neste item.
- **[D] Espera e memória fiéis ao fechamento; integração ainda não medida.** O tipo 3 valida oito bytes antes de
  Read64 e mantém leitura/comparação/inserção/BeginWait sob KScopedSchedulerLockAndSleep, com a mesma fila,
  cancelamento e timer do tipo 2 (`k_address_arbiter.cpp:35-41,363-409`). O helper de faixa usado por Memory
  recusa a soma circular antes de consultar páginas, preserva a faixa vazia e não incrementa além da última
  página (`src/core/virtual_address_range.h:12-27`; `src/core/memory.cpp:920-922`). Não muda o helper antigo de
  leitura de 32 bits nem adiciona política por jogo.
- **[D] Cobertura e limites do fixture.** Os cinco casos puros usam os helpers de produção; os dois casos de
  transporte incluem os corpos reais, não um decoder refeito. Extração e oito padrões de mutação conferidos
  por leitura; 5/44 + 2/20 e oito kills são resultados do codador, não execuções desta revisão. `e99ae16` abre a
  referência antes de publicar o KThread e a fecha após join, coerente com o Close do wrapper host
  (`src/tests/core/address_arbiter_kernel.cpp:56-88`; `src/core/hle/kernel/kernel.cpp:1046-1074`). O teste positivo
  só observa a saída da fila depois de retornar; sozinho não prova que chegou a enfileirar antes de vencer o
  prazo, apesar do comentário em `:49`. Os casos infinitos observam o enfileiramento para sinal/término. O caso
  inteiro de kernel segue não compilado/não executado: não contar sua existência como validação do scheduler
  nem suas mutações como feitas. Confirmar os gates de O1.3 no Windows, inclusive o caso opt-in explícito.

**Verificação:** somente leitura do diff, relato, auditoria A1/critérios, estudo K1, arquitetura 2.2/2.3 e
cadeia adjacente SVC/processo/árbitro/memória/host threads. Sem suspeita que justificasse teste profundo;
nenhum build, harness, sonda, mutação, sanitizer, consulta externa, MSVC, jogo ou A/B executado. Diff check
documental limpo. Mantidos build/tests.exe, Ocarina com log/estatística e boot de FE/Bananza; se persistir
0xF001, identificar a SVC conforme O1.2. Aceite estático separado desses gates.

### O1.5 Pedido: o teste de integração do K1 não compila (planejador, 2026-11-09; classe localizada)

**Problema (verificado por leitura, achado pelo `tools/msvc-check`):** `src/tests/core/address_arbiter_kernel.cpp:38` e `:92`
chamam `table.entries[1].Store(...)`. O `Store` é não const (`src/common/page_table.h:99`) e o `SparseLargeVector` só expõe
`operator[]` const (`src/common/sparse_large_vector.h:155`). É erro em qualquer compilador, não só no MSVC: o arquivo (`029ca23`,
`e99ae16`) nunca foi compilado; a aprovação de O1.4 foi por leitura. O `tests.exe` do próximo lote Windows quebra aqui.

**O que fazer:** escrever as entradas da tabela pela mesma via que a produção usa (`CommitRegion` e acesso mutável, como em
`src/core/memory.cpp:110` e `:256`), sem mudar `sparse_large_vector.h` nem `page_table.h`. A forma é decisão local do codador,
registrada na entrega. Se só der para corrigir mudando a interface do `SparseLargeVector`, pare e reporte: aí é outra classe.

**Verificar:** compilar o arquivo e rodar os casos dele na nuvem se der (dizer quantos e se algum depende do que a nuvem não liga);
se não der, dizer o que impede. Mutação: um caso de O1.3 que deveria cair com a produção do K1 desfeita (`a140e7d`) ou com uma
mutação equivalente cai de fato depois da correção. `sh tools/msvc-check/run.sh <commit do prompt>` com 0 achados. Procurar o
mesmo padrão (`entries[...]` seguido de escrita) nos outros testes e listar, sem corrigir o que estiver fora deste arquivo.

**Não fazer:** mexer na produção do K1 nem nos outros testes. **Parar** na entrega, com relato O1.6 neste arquivo e a linha no
`validation-log.md`.

### O1.6 Relato: o teste de integração do K1 compila (codador, 2026-11-09; `b30b187`, base `a536b23`)

- **Mudança** (`address_arbiter_kernel.cpp:38` e `:92`, só teste): `table.entries.CommitRegion(1, 2)` e depois
  `table.entries.GetUnchecked(1).Store(...)`, a via mutável que a produção usa (`memory.cpp:110`, `:256`). `sparse_large_vector.h`,
  `page_table.h` e a produção do K1 intocados; a interface do `SparseLargeVector` não precisou mudar.
- **msvc-check** (`sh tools/msvc-check/run.sh a536b23`): `1 file(s): 1 checked, 0 partial, 0 not checked; 0 finding(s)`. Controle: com o
  arquivo antigo, `--all-lines` dá 2 achados (`:38` e `:92`, "'this' argument ... has type 'const ...PageEntryData'").
- **Sonda da via de escrita** (verificado, nuvem, fora do repositório): `PageTable::Resize(32, 12)`, `CommitRegion(1, 2)`,
  `GetUnchecked(1).Store(false, Memory, 0, ptr - 0x1000)`, leitura por `entries[1].PointerTypeBlock()` devolve `Memory` e o ponteiro certo
  (com `logging.h` e alocação de páginas substituídos por stubs; `page_table.cpp` real).
- **Mutação do K1: não feita, não é possível na nuvem.** O caso é `[.]` (opt-in) e precisa de `Core::System`, kernel e timers
  reais, que não compilam aqui; ele nunca rodou. Por leitura (hipótese, não execução): sem o tipo 3 aceito pelo validador da produção
  (`a140e7d`), a primeira chamada com `WaitIfEqual64` e valor igual (`results[1]`) não devolveria `ResultTimedOut`, e
  `REQUIRE(results[1] == ResultTimedOut)` falharia. A mutação executada fica para o `tests.exe` do Windows
  (`tests.exe "[k1-kernel]"`, caso opt-in explícito).
- **Mesmo padrão em outros testes:** busca por `entries[...]` seguido de `Store`/`MarkRasterizerCached`/`MarkDebug` e por usos de
  `PageTable`/`SparseLargeVector` em `src/tests`: nenhum outro. (`entries[0].…` em `policy.cpp` e `staging_invalidate.cpp` são
  outros tipos.) Nada mais corrigido.
- **Não rodou:** o caso `[k1-kernel]` (nuvem), MSVC/`tests.exe`, Ocarina.

### O1.7 Parecer do diff O1.5 sobre `8afad4f` (revisor, 2026-11-09)

**b30b187 aprovado por leitura, sem [B].** CommitRegion recebe intervalo [1,2),
comprometendo a página do índice 1 antes do GetUnchecked mutável. O Store e o unmap
final usam a mesma entrada, backing e lifetime do teste anterior; não muda K1 nem
SparseLargeVector. Conferidos a implementação do intervalo e os usos na produção.
A calibração e a sonda de O1.6 são relatos, não execução própria. **[D]** [k1-kernel]
nunca rodou: o aceite é do conserto da compilação, não de integração/timer/espera.
Windows opt-in e mutação K1 continuam pendentes. Sem testes/build redundantes.

## Item O1c: áudio do Switch 2

### O1c. Pedido: áudio do Switch 2 (`auddmg:u`, `audsmx:u`) (planejador, 2026-11-08)

**Achado nas fontes de referência (lido, não executado):** Eglantine `78743f3` e Fritchii `f66ea63` têm
`src/core/hle/service/audio/nx2_audio_device_manager.h` (639 linhas, quase iguais nos dois) e registram em
`audio.cpp` três serviços do Switch 2: `aud:u` (o Vibeden tem o seu, `INativeAudioManager`), `auddmg:u` e `audsmx:u`
(estes dois faltam aqui). Pelos comentários de lá:
- `auddmg:u` comando 0 devolve um gerenciador de dispositivos virtuais de saída (comandos 0, 100, 300, 401, 500, 700,
  800: listar dispositivos, padrão, formato suportado, bloco de propriedades de 0x228 bytes com canais, evento de
  estado, `AttachStream`/`DetachStream`). Com propriedades zeradas, outro jogo viu 0 canais e falhou (2153-1604).
- `audsmx:u` (sysmix) cria streams cujo buffer é um anel na memória do jogo (índice de leitura do sistema em
  buffer+0x44, de escrita do jogo em buffer+0x1004, em quadros módulo `frames + 1`); um timer drena o anel na taxa do
  stream para o sink de saída normal. Streams são criados no `audsmx:u` e iniciados/parados pelo `auddmg:u`, com lista
  compartilhada.

**Prazo e exceção (usuário, 2026-11-08):** uma ou duas passadas, não horas. Se a adaptação própria não sair nesse prazo,
**portar a implementação de referência integralmente** (Eglantine `78743f3`, `nx2_audio_device_manager.h` e o registro
em `audio.cpp`), ajustando só o necessário para compilar e encaixar no `aud:u` local, com a origem citada no commit e
no cabeçalho do arquivo. Cabe na exceção de porte em bloco do AGENTS 4 (serviço que não existe aqui, independente, sem tocar contrato existente); o que o
port trouxer de suposição fica marcado no relato. A seção O1c.1 abaixo vira notas curtas no relato, não um desenho
prévio.

**Pedido (codador; classe contrato: serviço visível ao jogo com eventos, timer e memória do jogo):**
1. Ler a implementação de referência e o `aud:u` local (`INativeAudioManager`). No relato (O1c.1), notas curtas:
   comandos implementados, o que é suposição da referência, e os pontos de contrato (thread do timer, travas,
   lifetime de streams e eventos no encerramento, faixa da memória do jogo validada).
2. Implementar como mudança nossa (não copiar o arquivo inteiro), substituindo o serviço vazio de `dca637e`. Comando
   não entendido fica sem handler e cai em `ReportUnimplementedFunction` (registrado com o número), nunca resposta
   inventada; suposições da referência ficam comentadas como tal.
3. Testes do que for puro (aritmética do anel, bloco de propriedades); o resto declarado para o Windows.
4. Parar e reportar só se o encaixe exigir mudar o `aud:u` local, o kernel ou o áudio do FE/Bananza; dúvida de
   semântica de comando segue a referência, marcada como suposição.

**Validação no Windows:** Ocarina até onde chegar (os comandos chamados aparecem no log), com áudio se tocar; FE e
Bananza abrindo (o `aud:u` deles não pode mudar).

### O1c.1 Notas da entrega (codador, 2026-11-08; base `8ea9f61`)

**Forma:** **adaptação própria, uma passada; o port integral do Eglantine não foi preciso.** Referência: Eglantine
`78743f3`, `nx2_audio_device_manager.h` (lido, nenhuma linha colada em bloco). Os fatos de protocolo (ids de comando,
layouts, offsets do anel, bloco de propriedades, números de tipo de amostra) vêm de lá e estão citados no cabeçalho dos
dois arquivos; o resto é nosso. Hashes: `3798531` (parte pura, teste, harness), `d4798f2` (serviços, `audio.cpp`, CMake).
O `aud:u` local, o kernel e o `INativeAudioManager` **não foram tocados**; o serviço vazio de `dca637e`
(`IAudioDmgManager`) foi removido.

**Arquivos:** `nx2_sysmix_ring.h` (puro: anel, checagens, conversão PCM, bloco de propriedades; sem tipos do core),
`nx2_audio_services.h` (objetos IPC, eventos, timer, sink), `audio.cpp` (cria a lista de streams e registra
`auddmg:u` e `audsmx:u` depois do `aud:u`).

**Comandos implementados (todos os da referência; o resto fica sem handler e cai em `ReportUnimplementedFunction`):**
- `auddmg:u`: 0 (devolve o gerenciador). Gerenciador: 0, 100, 300, 401, 500, 700, 800.
- `audsmx:u`: 0 (sessão de usuário). Sessão: 1 `CreateStream`, 2 `EngageStreams`, 3 `DisengageStreams`.
  Stream: 0 a 12 (open, close, estado, ganho lido/definido, eventos de estado e de dados, clock, prime, purge, rename).

**Suposições da referência, mantidas e marcadas como tal no código:** nomes de comando `OpenVirtualDeviceManager`,
`OpenUserSession` e o do 500; o formato em 300 não é inspecionado (sempre "suportado"); tipo de amostra 2 = PCM16 e
5 = float32, outros tipos drenam em silêncio; flag de abertura bit 0 move os dados em 0x80; rampa do comando 4, `ClockStream`
(9) e `RenameStream` (12) aceitos e ignorados; prime/purge (10, 11) devolvem o pedido; campos 0x100 = 3 e 0x104 = 2 do
bloco de propriedades; um único dispositivo virtual estéreo a 48 kHz (o Vibeden só tem uma saída).

**Pontos de contrato e o que mudou em relação à referência:**
- **Lista de streams:** pertence ao `LoopProcess` e é passada aos dois serviços; a referência usava um `static` de
  processo (uma segunda emulação no mesmo processo herdaria streams e eventos mortos).
- **Travas:** todo acesso a stream, evento e stream do sink é sob `list.mutex`; o timer pega a mesma trava. O destrutor
  da sessão de stream tira o stream da lista e fecha os eventos sob a trava, então o timer nunca vê evento fechado.
- **Timer:** um evento em loop de 5 ms no core timing, por sessão do `audsmx:u`; o destrutor da sessão usa
  `UnscheduleEvent` (espera por padrão) antes de a lambda perder `&system`.
- **Memória do jogo:** `CreateStream` agora recusa (`ResultInvalidArgument`, log de erro) buffer com volta de endereço,
  sem espaço para os dois índices (0x1008), com endereço não alinhado a 4 ou fora de faixa mapeada; `OpenStream` exige o
  anel inteiro (`frames + 1` posições) dentro do buffer. A referência confiava no jogo. O alinhamento de 4 KiB que a
  referência documenta **não** é imposto (recusar uma chamada real do jogo pararia o boot e nada depende dele).
- **Nada em silêncio:** engage/attach/detach de id desconhecido, lista de dispositivos com buffer pequeno, índices do anel
  fora da faixa (uma vez por stream) e formato sem saída de som viram linha de log.
- **Id de stream:** nunca 0 (volta do contador).
- **Fica como na referência:** o timer só aposenta quadros devidos quando o anel está vazio (underrun toca silêncio); com
  o sink com 8 buffers na fila a drenagem pula o tick; remapeamento ou desmapeamento da memória depois do `CreateStream`
  não é revalidado a cada tick (a leitura inválida da `Memory` loga e devolve zero).

**Verificado na nuvem:** `sh tools/nx2-audio-harness/run.sh`: `-O2` e ASan+UBSan, ordem declarada e aleatória
(sementes 11 e 12), **13 casos / 56 asserções por rodada, 6 rodadas, saída 0**. `sh tools/nx2-audio-harness/mutants.sh`:
**20 mutações de `nx2_sysmix_ring.h`, todas derrubam pelo menos um caso** (cada caso é rodado sozinho; a coluna lista o
caso), controle sem mutação 0 casos. Vazamento não medido.
**Sintaxe do `nx2_audio_services.h`:** `g++ -fsyntax-only` com o `fmt` 9 da nuvem só acusa o `LOG_*` (`logging.h:92`, exige
`fmt` >= 10), 63 erros todos dessa linha; nenhum outro erro no header. `audio.cpp` não passa nem na sintaxe (falta `opus.h`).

**Não compila/roda na nuvem (para o Windows):** `nx2_audio_services.h` e `audio.cpp` (ffmpeg/opus/Vulkan/MSVC), o novo
`src/tests/core/nx2_sysmix_ring.cpp` dentro do `tests.exe` (está no `src/tests/CMakeLists.txt`; na nuvem só pelo harness).

**Validação no Windows:** build; `tests.exe "[nx2-audio]"`; Ocarina até onde chegar, com `Service_Audio` no log
(`stream N ... open`, `attach stream`, `output active`, `ListVirtualOutputDevices`) e os comandos desconhecidos, que
aparecem como `Unknown / unimplemented ... port='auddmg:u'` ou `'audsmx:u'`; com áudio se tocar; FE e Bananza
abrindo (o `aud:u` deles não muda). Se o jogo parar no `auddmg:u` de novo, o log diz o comando.

### O1c.2 Delta do B1: pai IPC fechado, filhos vivos (codador, 2026-11-08)

Base `337eca9`, correção/testes `120cd5f`; revisar só B1 da seção 1 da fila e este delta de lifetime.
**Escolha:** conservar o dreno enquanto os filhos são utilizáveis. Cada `INx2SysmixStreamSession` retém um
`shared_ptr<SessionRequestHandler>` da sessão de usuário, obtido pelo `shared_from_this()` já disponível na base
(`hle_ipc.h`, `SessionRequestHandler`). Fechar o handle pai não destrói a sessão/timer; abrir ou anexar o filho depois
continua progredindo. A lista retém só `Nx2SysmixStream`, nunca o objeto IPC filho: não se forma ciclo. No último
filho, o corpo do destrutor retira da lista e fecha output/eventos sob o mutex; depois de liberar essa trava, a
retenção do pai é solta. O pai usa o `UnscheduleEvent` existente com espera. Não há novo timer/thread, mudança de
intervalo ou de `aud:u`, kernel ou FE/Bananza. Se o pai continua aberto, destruir o último filho não encerra o timer.

**Teste versionado:** `tools/nx2-audio-harness/lifecycle.cpp` inclui **o header completo de produção**, sem extração
ou cópia de seus métodos. Os colaboradores em `fakes/` substituem IPC, timing, memória, eventos e sink; a construção,
CreateStream, OpenStream, Attach/Detach, Drain e os destrutores são reais. Cobertos filhos abertos e ainda criados ao
fechar o pai, abrir/attach posterior pelo outro serviço, estado, evento de estado, evento de dados continuando a
sinalizar, read index avançando de 0 para 4, output alimentado, último de dois filhos, liberação de eventos/output/
timer/lista e teardown seguido de segunda emulação vazia. O caso de shutdown reproduz a ordem de teardown de serviços
antes da limpeza de timing/AudioCore, sem executar `ShutdownMainProcess` real. O fake não modela concorrência de timer,
handles do kernel, IPC do servidor ou sink host: não é validação dessas integrações.

**Nuvem:** `ASAN_OPTIONS=detect_leaks=0 sh tools/nx2-audio-harness/run.sh`: ring **13 casos/56 asserções** por rodada,
6 rodadas (`-O2`, ASan+UBSan, declarada/seeds 11/12); lifecycle **2/106** por rodada, 6 rodadas (`-O2`, ASan+UBSan,
seeds 1/11/12). A primeira tentativa detectou no fake uma leitura vazia via memcpy com destino nulo; ajustado para
no-op, como `Memory::WalkBlock`, e repetidas as rodadas finais. `lifecycle_mutants.py`: **3/3** por CHECK/REQUIRE,
controle **0/2**, executor **10/10**. Cada um derrubado pelos dois casos: `child-does-not-retain-parent`,
`timer-not-unscheduled`, `child-not-unlisted`. A versão sem retenção também falhou antes da correção, por asserção
`owner.expired()` depois de fechar o pai. Sem falha de ferramenta contada como kill; vazamento não medido.

**Windows pendente:** `nx2_audio_services.h` com tipos reais e `audio.cpp`/MSVC (nuvem compilou o header com fakes,
não o emulador), `tests.exe "[nx2-audio]"`, Ocarina com Service_Audio, FE/Bananza abrindo. Repetir fechar pai/filhos e
encerrar emulação com IPC/timer/sink reais; não alegada segurança de teardown concorrente pela simulação. Sem jogo/A-B
na nuvem; gates anteriores mantidos. B2 do runner tratado separadamente abaixo.

### O1c.3 Delta do B2: executor das 20 mutações (codador, 2026-11-08)

Base `0f074c7`, código/testes `6f6c25b`; revisar só B2 da seção 1 da fila e este delta. `mutants.sh` agora delega
para `mutants.py` → `tools/common/header_mutants.py` → `tools/common/catch2_executor.py`: XML, calibração do protocolo,
CHECK/REQUIRE como único kill, recusa de crash/exceção/seleção vazia/build falho/resultado desconhecido e controle
sem mutação obrigatório. Nenhuma implementação alternativa de classificação; executor comum intacto.

**Nuvem final:** **20/20** mutações compiladas e derrubadas por asserção, **21** combinações, controle **0/13**,
executor **10/10** (42/42); compilador falho e mutação desconhecida retornam 2 sem conclusão, enumeração vazia/falha
recusadas. Os 20 substitutos originais foram rodados; para a evidência final, um mutante de não finitos foi tornado
definido (0.5 em vez de converter NaN), o teste mono ganhou sample sentinela e o bloco de nome longo é pré-preenchido.
Os 20 foram então reexecutados. Casos exatos que derrubaram cada um, ajustes e controles em
`history/coder-o1c-b2-mutants.md`. Harness final: ring **13/56 ×6** e lifecycle **2/106 ×6**, O2/ASan+UBSan,
`detect_leaks=0`, saída 0. Sem mutante com sanitizer, vazamento, MSVC, jogo ou A/B: ferramenta/teste; gates do O1c.2
mantidos. Os 20 kills antigos de O1c.1 não são usados como evidência de classificação; esta rodada os substitui.

## Item O1i: o "Userspace PANIC" de toda partida (planejador, 2026-11-13; lido no log `075604`, `docs/logs/2026-11-13-noite-e05e3f1`)

**O que o log mostra (verificado, em todas as partidas recentes do Ocarina, entre 46 s e 192 s):** o jogo chama o comando
**10500** do serviço `prepo:u` (relatório de uso), que não existe aqui. O `use_auto_stub` responde sem o objeto que o jogo
espera; a chamada seguinte usa um id de objeto lixo (`object_id 1229145683 is too big`, sessão inválida), o jogo grava
`SetTerminateResult 2010-0212` e quebra a execução (`svc Break`, o "Userspace PANIC"). O emulador ignora a quebra e o jogo
segue; o efeito visível é desconhecido (provavelmente só a thread do relatório morre).

**Referência:** o `prepo.cpp` do Fritchii `4f5c531` é igual ao nosso (sem 10500): a referência tem o mesmo PANIC (hipótese:
não conferido num log dela).

**O que falta para o porte:** a assinatura do 10500 (comando novo de firmware do Switch 2; o buffer mostra PID e um handle
copiado, e a resposta parece trazer uma interface). Procurar nos outros forks (`zortos293/lichii`, Eglantine) antes de
desenhar. Prioridade baixa enquanto não houver efeito visível: entra quando a imagem estiver resolvida, ou antes se algo do
jogo parar de funcionar depois de ~46 s.

