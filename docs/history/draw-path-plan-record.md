# Registro de `draw-path-plan.md`

Seções movidas de `docs/draw-path-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/draw-path-plan.md -->

## 2. O que existe e o que falta (`speed-round.md` V10.2; relato de leitura, cinco pontos conferidos no código)

- Quase todo trecho tem memo (bancos de view, tabelas compactas, memos de binding), mas cada um **relê a memória do
  jogo e compara** a cada draw, e antes disso traduz endereços e anda tabelas. O custo está em derivar, não em comparar.
- A resolução de uma view já separa as duas metades: `TextureCache::VisitImageView` resolve (lê a entrada TIC, compara,
  acha ou cria a view) e chama `PrepareImageView`, que é o efeito por uso (envia a imagem suja, sincroniza aliases,
  toca a LRU) (verificado).
- As épocas que existem são globais (`binding_epoch`, `bank_generation`, geração de mapeamento). Com 127 imagens criadas
  e 93 apagadas por segundo parado na sacada, uma época global do cache de texturas muda várias vezes por quadro: um
  draw guardado validado por ela nunca acertaria (hipótese; a linha `Draw coherence` de DP0 mede).
- Os dez fatos que não se misturam num número só de "versão" (bytes, geração de descritor, mapeamento, vida na GPU,
  dependência, trabalho processado, conclusão, publicação, invalidação com motivo, aposentadoria) estão em
  `future-optimizations-plan.md` 1 e valem aqui.

## 3. Princípios, e o mecanismo que cada um vira

Os do usuário (2026-11-14): confiável, fácil de adaptar e de mudar, veloz; a velocidade é a prioridade e, onde os
princípios colidem, uma política escolhe. Mais `architecture-plan.md` 0 (maleável, idempotente) e 2.1.

| Tensão | Mecanismo | Custo assumido | O que se ganha |
| --- | --- | --- | --- |
| veloz × confiável | o acerto é validado **pelo conteúdo que o resultado usou** (os bytes lidos e a geração de cada recurso), não por um aviso de escrita que pode faltar | uma comparação de ~0,1 µs por draw (hipótese) | pula a derivação sem poder ficar mais velho do que o caminho de hoje fica |
| veloz × maleável | o caminho de hoje é o **construtor** do draw guardado: na falta ele roda e o resultado é gravado. Regra nova de um jogo novo entra nele, num lugar só | o caminho de hoje continua vivo | uma implementação da semântica, não duas |
| maleável × confiável | as leituras passam por um **leitor que anota** o que leu (dependência por construção); o modo `verify` roda os dois caminhos e compara | uma indireção nas leituras do preparo do draw | quem acrescenta uma leitura não esquece a dependência; divergência é contada, nunca silenciosa |
| idempotente | **validar** não tem efeito; **aplicar** é "garanta que está em dia" e roda em todo uso, com acerto ou sem | o aplicar continua por draw | repetir é inofensivo; nada depende de um aviso chegar exatamente uma vez |
| estável × veloz | recurso referenciado por **índice e geração do slot**, não por época global | 4 bytes por slot, um incremento ao liberar | o que muda só invalida quem o usa |
| veloz × exato | onde colidirem, política L4: o padrão é o rápido que a medida sustenta, o exato continua selecionável e há contador de quando o relaxamento age (`AGENTS.md` 4.1) | uma política por colisão | decisão reversível por variável, sem recompilar |

## 4. O draw guardado

### 4.1 Três operações

1. **Resolver** (o código de hoje): lê estado do motor, memória do jogo e caches; pode criar o recurso que falta;
   devolve ids, bindings e o payload de descritores. Repetir dá o mesmo resultado.
2. **Validar** (novo, sem efeito): confere as testemunhas gravadas com o resultado. Tudo igual: o resultado vale.
3. **Aplicar** (o que hoje está misturado ao resolver): os efeitos por uso, cada um do tipo "garanta": enviar a imagem
   que a CPU sujou, sincronizar aliases, sincronizar o buffer sujo, marcar o que este draw escreve, tocar a LRU.

Draw com acerto: validar e aplicar. Draw sem acerto: resolver (gravando), aplicar. O que hoje roda entre os dois
(`CheckFeedbackLoop`, barreiras, observadores como `DiscardWatch::ObserveGpuRead`) é inventariado no desenho fechado
de cada seção: ou está no aplicar, ou há prova de que não depende do uso.

### 4.2 Testemunhas: o que um resultado guarda para poder ser validado

| Tipo | Guarda | Valida por | Cobre |
| --- | --- | --- | --- |
| Estado | os valores do estado do motor que a seção leu (bindings de cbuf usados, endereço e limite das tabelas, modos) | comparação dos valores | mudança de registrador ou de binding |
| Memória | ponteiro de host, tamanho e os bytes lidos (palavras de handle, entradas TIC e TSC, palavra de ponteiro, raiz de tabela) | o filtro `IsRegionGpuModified` que já existe e `memcmp`; o ponteiro vale enquanto a geração de mapeamento não muda | escrita do jogo e escrita da GPU já registrada |
| Recurso | id e geração do slot (view, imagem, sampler, buffer) | comparação da geração | recurso apagado ou recriado |
| Versão | carimbo de escrita do buffer, quando os bytes vieram de volta da GPU | comparação do carimbo | produtor na GPU (`speed-round.md` V10.6, lição 3) |
| Global | serial do que muda raramente (reescala, canal, limites do dispositivo) | comparação | mudança de modo |

- **O que não tem testemunha não é guardado:** a seção fica "não guardável" naquele draw, contada por motivo.
- **A memória lida é a de agora, como hoje.** O defeito do Bananza (a versão certa é a do ponto de espera, não a do
  instante) não é consertado nem agravado aqui; o leitor é o lugar único onde esse conserto entrará.
- **Geração por slot (DP1):** os vetores de slots dos caches ganham um contador por posição, que sobe quando a posição
  é liberada. Dono: o cache, sob a trava dele; leitor: a trás, com as duas travas na mão como hoje.

### 4.3 Onde mora e como é achado

- No objeto do pipeline, em memória contígua (um bloco por pipeline, liberado com ele); sem alocação por draw.
- Primeira tentativa: o último uso do mesmo pipeline. Se a simulação de DP0 mostrar alternância (o mesmo pipeline com
  materiais diferentes em sequência), N posições achadas por um hash do estado e dos bytes seletores. O tamanho sai da
  medida, com teto de memória declarado e despejo do menos usado.

### 4.4 Seções independentes

Texturas (handles, views e samplers, payload de imagem: 3,19 µs hoje), storage (0,80), buffers (parte de 0,89) e
uniformes (1,12). Cada seção tem as suas testemunhas e é validada sozinha: a de uniformes muda a cada draw sem derrubar
a de texturas. Dentro de uma seção nunca se recompõe metade nova com metade velha (`speed-round.md` V10.6, lição 2).

### 4.5 Conferência e contadores

- `draw_packets=verify`: em todo acerto, resolve de novo e compara ids, bindings e bytes do payload. Divergência:
  contador, linha de log com orçamento (pipeline, seção, tipo da testemunha que deveria ter pegado), o resultado novo
  é o usado e aquele pipeline deixa de guardar até o fim da sessão (mudança automática só para o lado seguro).
- Toda falta diz o motivo (primeiro uso, tipo de testemunha, não guardável, despejo): a linha do relatório explica a
  taxa de acerto sem perfil.
- Na nuvem: o núcleo (testemunhas, validação, a estrutura contígua) é cabeçalho puro com casos, mutações e TSan; um
  oráculo diferencial compara "sempre resolver" com "guardar" em sequências sintéticas com escritas no meio.

### 4.6 Política

`draw_packets = off | on | verify` (L4). Padrão `off` no primeiro build. Passa a `on` no `dev` quando, nos quatro jogos
de referência, `verify` der zero divergência e a sacada mostrar ganho acima do ruído; o A/B fica devido antes do
`main`. Enquanto o padrão for exato por conteúdo não há relaxamento a declarar; um modo que confie em época em vez de
comparar bytes, se a medida o pedir, entra como mitigação de `AGENTS.md` 4.1, com nome que diga o que ele pula.

## 6. Custos fixos por draw (DP4 e DP6)

- **`FlushCaching`:** 58 mil lotes por segundo, cada um com duas travas. Se a linha `Flush caching batches by origin`
  mostrar que a maioria não toca imagem nem buffer registrado, um filtro negativo por página (o padrão de CQ4) antes
  das travas.
- **Uniformes:** cópia pulada quando os bytes são os da última cópia da mesma posição (linha `Fast uniform copies`,
  campo `fast uniform bytes`); se o memo de binding falha por endereço novo, cache de tradução do endereço
  (`gpu-contract-inventory.md` 7.9.37, P5).
- **Chave do pipeline** recalculada só quando um registrador dela muda (`perf-ledger.md` 8.4, E4): risco de imagem, entra
  com a comparação das duas chaves no modo `verify`.
- **LRU** tocada uma vez por quadro (E7); fatos fixos por pipeline calculados na criação (E6, CQ6), junto de DP2.

## 7. Etapas, portões e o que cada rodada decide

| Etapa | Classe | Portão (o que precisa estar medido) | Teto de ganho (hipótese; por draw, vezes a taxa de acerto) |
| --- | --- | --- | --- |
| DP0: contadores (V10.3) e **simulação** | localizada, só estatística | build MSVC do `dev` | nenhum; decide o resto |
| DP1: geração por slot | contrato (dono: os caches) | nenhum; não muda comportamento | nenhum; habilita |
| DP2: seção de texturas | contrato | acerto simulado da seção ≥ ~50% em pelo menos dois jogos | ~2,7 µs |
| DP3: storage e buffers | contrato | DP2 limpo no `verify`; acerto simulado das seções | ~1,3 µs |
| DP4: uniformes | contrato (toca T4.3) | bytes iguais ≥ ~30%, ou falta por endereço dominante | ~1 µs |
| DP5: macro em bloco | contrato (comandos exatos) | parcela fora da máscara e corridas que paguem o bloco | (ns por entrada − ns no bloco) × escritas; até ~5 ms por quadro |
| DP6: custos fixos | localizada, um commit por item | a linha de cada um | ~0,5 a 1 µs |

- **Simulação (o que falta em DP0):** com as estatísticas ligadas, por pipeline e por seção, uma lista dos últimos 8
  hashes distintos; a cada draw conta em que posição o hash atual estava (1, até 2, até 4, até 8, fora). Dá a taxa de
  acerto de guardar 1, 2, 4 ou 8 resultados por pipeline, sem construir nada. Mais a recorrência entre quadros (o hash
  apareceu no quadro anterior). Uma linha de log; o custo é da partida de medida.
- **Rodada de DP0:** Ocarina na sacada e na cabana, FE na praça, Bananza na caverna, uma partida de cada com
  `EDEN_BACK_THREAD_STATS=3` e `EDEN_TEXTURE_TABLE_STATS=1`. Não valem como medida de velocidade.
- **Ordem:** DP0 e DP1 já; depois o maior entre DP2 e DP5 pela medida; DP3, DP4 e DP6 conforme os portões. Cada etapa é
  um build do usuário com `verify` e A/B na sacada no mesmo dia.
- **Conta de teto, não previsão:** DP2 e DP3 a 80% de acerto, DP5 e DP6 no meio da faixa: ~12 a 15 ms dos 51 da sacada.

### 7.1 DP0, simulação: especificação (planejador, 2026-11-14; classe localizada, só estatística; sobre `2eee4220`)

- **Problema (verificado):** a linha `Draw coherence` (`draw_path_stats.h`, `vk_graphics_pipeline.cpp`) compara o draw só
  com o último uso do mesmo pipeline; não diz se guardar 2, 4 ou 8 resultados por pipeline acertaria mais, nem se o
  acerto se repete de um quadro para o outro.
- **Mecanismo:** (1) por pipeline e por campo (`handle words`, `view and sampler ids`, `uniform bindings`, `storage
  bindings`, `fast uniform bytes`, e os cinco juntos), os últimos 8 hashes distintos em ordem de uso, com o quadro do
  último uso de cada um; (2) a cada draw comparado, conta a posição em que o hash atual estava (1, até 2, até 4, até 8,
  fora) e, nos achados, a idade (mesmo quadro, quadro anterior, mais velho); move o hash para a frente; (3) uma linha
  nova no relatório, depois de `Draw coherence`, no mesmo grupo e nível dela, com as taxas por campo.
- **Dono, thread e lifetime:** estado no pipeline, ao lado de `coherence_last`, escrito só pela trás e só com as
  estatísticas ligadas; alocado no primeiro draw medido do pipeline; morre com ele.
- **Não muda:** nenhum comportamento; o texto das linhas existentes; o custo com as estatísticas desligadas.
- **Testes:** casos do acumulador puro (posição e idade, despejo do nono hash, campos independentes) no harness que já
  hospeda `draw_path_stats.h`, com mutações; a contagem de linhas por nível do `back-stats-harness`.
- **Medidas e validação:** `msvc-check`; Windows: a linha nova nas partidas de 7 ("Rodada de DP0").
- **Pare se:** o estado por pipeline precisar ser lido por outra thread, ou o hash de um campo não estiver disponível no
  ponto em que `Draw coherence` é contada.

## 9. O que não entra, e por quê

- **Rastrear escrita do jogo por proteção de página para as páginas de uniform e de handle:** custa nas threads do
  jogo, que já esperam as travas dos caches (`perf-ledger.md` 3), e a validação por conteúdo dispensa.
- **Memória do jogo ligada direto como buffer (sem cópia de uniform):** em Fast o jogo reaproveita a memória antes de a
  GPU ler (`gpu-produced-data-plan.md` 15.12); pede sinalização exata de conclusão primeiro.
- **Segurar as travas dos caches por vários draws; terceira thread; juntar a gravação do Vulkan:**
  `perf-ledger.md` 8.5 já decidiu, e nada aqui muda as premissas.
- **Trocar o backend:** o Vulkan worker está em 20% de um núcleo (`speed-round.md` V10.1).

## 10. Riscos e o que derrubaria

- **Efeito por uso esquecido no aplicar** (o risco maior): o `verify` compara resultados, não efeitos. Segura: o
  inventário por seção no desenho fechado, o aplicar reaproveitando as funções de hoje (`PrepareImageView`,
  `SynchronizeBuffer`) em vez de reescrevê-las, e a imagem nos quatro jogos.
- **Taxa de acerto baixa** (materiais ou tabelas que mudam a cada draw): é o que a simulação responde antes de codar;
  abaixo do portão a seção não é construída.
- **Custo com a política desligada:** uma leitura da política por draw; medido no A/B.
- **Derruba o plano:** a simulação abaixo dos portões nos jogos de referência; divergência no `verify` que não se
  explique por testemunha faltante; ou ganho medido na sacada abaixo do ruído depois de DP2.

<!-- Seção 5 antes da revisão arquitetural, sobre 2c04ac55. -->

## 5. Escritas de registrador em bloco (DP5)

O pré-desenho e as cinco provas pedidas estão em `ocarina-walk-design.md` 5 ("Escritas de macro em bloco"): a frente
junta as escritas de macro seguidas a registradores sem efeito de escrita numa entrada; a trás aplica sombra e flags
de sujeira de cada uma, em ordem, sem chamada virtual nem o `switch`. Gatilhos continuam um a um. Comandos continuam
exatos. O tamanho sai de DP0: escritas por macro, parcela fora da máscara de execução, tamanho das corridas e
nanossegundos por entrada sem o que ela dispara (linhas `Front macro writes` e `Back thread ring by engine`).


<!-- moved from docs/draw-path-plan.md -->

### 7.2 Relato: simulação das formas de guardar o draw (codador, 2026-11-14; sobre `43e18b9a`)

```text
Item: DP0 (simulação). Commits: `43e18b9a..b8a4b597` (1 commit de código; docs no commit seguinte). Relato: `draw-path-plan.md` 7.2.
Harnesses: frame-stats-harness: 121 casos / 6.338 asserções, -O2, TSan e ASan (7 casos novos de `[draw-path-stats]`); back-stats-harness: 13 casos, 375 de 376 asserções, 1 falha que já existe na base (`cases.cpp` "PrepareCounter (occlusion segments): outside the level (basic)", 374 de 375 sem a mudança); a contagem por nível passa (40 linhas no completo).
Mutações: 10 de 10 derrubadas por asserção (`draw-path-mutants.sh`: 45 aplicadas no total, controle 0 de 22); a primeira versão do teste deixou `sim-bucket-boundary` viva, e o caso de posição 4 foi acrescentado.
msvc-check: 6 file(s): 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `vk_graphics_pipeline.cpp` e `back_thread_stats.cpp` (o `msvc-check` os leu sem achados).
Só o Windows confirma: a primeira compilação MSVC desses dois arquivos; a linha nova nas partidas de "Rodada de DP0" (7), com `EDEN_BACK_THREAD_STATS=3`.
Custo esperado: nenhum com as estatísticas desligadas (o bloco inteiro está atrás de `measure`); ligadas, por draw 6 buscas lineares em até 8 hashes e 1 mistura, mais a alocação de ~770 bytes por pipeline no primeiro draw medido.
Lacunas locais decididas: "cinco juntos" é uma mistura própria dos 5 hashes (`CombineHashes`), vertex e index ficam fora (7.1 lista só cinco campos); idade é a do último uso do hash, contador de quadros `BackStats::shared.frame`; `Position` é mutuamente exclusiva e a linha imprime o acumulado 1/2/4/8; o draw conta como "primeiro uso" quando o estado do pipeline é novo (não entra no denominador).
Parei por: fim da entrega.
```

Texto exato da linha nova (grupo `Descriptors`, nível `Full`, depois de `Draw coherence`; `<n>` e `<n.n>` são números):
`Draw storage simulation (DP0): draws <n>/s, of which a pipeline's first use <n>/s. Of the compared draws, the hit rate of keeping 1/2/4/8 results per pipeline: handle words <n.n>%/<n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>, uniform bindings <...>, storage bindings <...>, fast uniform bytes <...>, the five together <...>. Age of the hits within 8, last use in the same frame/previous frame/older: handle words <n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>, uniform bindings <...>, storage bindings <...>, fast uniform bytes <...>, the five together <...>`

- A idade é do último uso do hash: um hash usado no quadro atual e no anterior aparece como "mesmo quadro". A recorrência pura entre quadros não sai disto.
- Nenhuma condição de "Pare se" de 7.1 ocorreu: o estado só é lido pela trás; os hashes já existiam no ponto de `Draw coherence`.


<!-- moved from docs/draw-path-plan.md -->

### 7.1 DP0, simulação: especificação (planejador, 2026-11-14; classe localizada, só estatística; sobre `2eee4220`)

- **Problema (verificado):** a linha `Draw coherence` (`draw_path_stats.h`, `vk_graphics_pipeline.cpp`) compara o draw só
  com o último uso do mesmo pipeline; não diz se guardar 2, 4 ou 8 resultados por pipeline acertaria mais, nem se o
  acerto se repete de um quadro para o outro.
- **Mecanismo:** (1) por pipeline e por campo (`handle words`, `view and sampler ids`, `uniform bindings`, `storage
  bindings`, `fast uniform bytes`, e os cinco juntos), os últimos 8 hashes distintos em ordem de uso, com o quadro do
  último uso de cada um; (2) a cada draw comparado, conta a posição em que o hash atual estava (1, até 2, até 4, até 8,
  fora) e, nos achados, a idade (mesmo quadro, quadro anterior, mais velho); move o hash para a frente; (3) uma linha
  nova no relatório, depois de `Draw coherence`, no mesmo grupo e nível dela, com as taxas por campo.
- **Fronteira:** o acumulador em `draw_path_stats.h` recebe hashes e índice de quadro como valores; o chamador Vulkan
  calcula/captura e o relatório externo imprime. Não recebe pipeline concreto, cache, logger ou política. Os cinco
  campos de 7.1 são aproximação estatística, não testemunhas completas de DP2.
- **Dono, thread e lifetime:** estado no pipeline, ao lado de `coherence_last`, escrito só pela trás e só com as
  estatísticas ligadas; alocado no primeiro draw medido do pipeline; morre com ele.
- **Não muda:** nenhum comportamento; o texto das linhas existentes; o custo com as estatísticas desligadas.
- **Testes:** casos do acumulador puro (posição e idade, despejo do nono hash, campos independentes) no harness que já
  hospeda `draw_path_stats.h`, com mutações; a contagem de linhas por nível do `back-stats-harness`.
- **Medidas e validação:** `msvc-check`; Windows: a linha nova nas partidas de 7 ("Rodada de DP0").
- **Pare se:** o estado por pipeline precisar ser lido por outra thread, ou o hash de um campo não estiver disponível no
  ponto em que `Draw coherence` é contada.

**Acréscimo de 2026-11-14 (depois de 7.3; mesma classe, só estatística):** a simulação ganha o recorte dos draws
**com tabela compacta** (o mesmo critério da linha `Texture spans by compact table`): para palavras de handle e ids de
view e sampler, os acertos 1/2/4/8 e a idade contados só nesses draws, com o número deles por segundo, como frase a
mais no fim da linha `Draw storage simulation (DP0)`. Os campos e os números que a linha já tem não mudam. Pare se o
critério de "tem tabela" não estiver disponível no ponto em que a simulação é anotada sem ler estado de outra thread.

### 7.2 Relato: recorte dos draws com tabela compacta na simulação (codador, 2026-11-14; sobre `d793af52`)

```text
Item: DP0 (simulação), acréscimo de 7.1. Commits: `d793af52..4ebd4a55` (1 de código; docs no seguinte). Relato: `draw-path-plan.md` 7.2.
Harnesses: frame-stats-harness 122 casos / 6.359 asserções, -O2, TSan e ASan (1 caso novo; o da linha ampliado); back-stats-harness 13 casos, 377 de 378 asserções, a falha que já existe na base ("PrepareCounter (occlusion segments): outside the level (basic)"), idêntico sem a mudança (377 de 378 em `origin/dev`); 40 linhas no completo.
Mutações: 10 novas de 10 derrubadas por asserção (`draw-path-mutants.sh`: 55 aplicadas no total, todas derrubadas; controle 0 de 23).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `vk_graphics_pipeline.cpp` (o `msvc-check` o leu sem achados).
Só o Windows confirma: a primeira compilação MSVC do `vk_graphics_pipeline.cpp`; a frase nova nas partidas com `EDEN_BACK_THREAD_STATS=3`.
Custo esperado: nenhum com as estatísticas desligadas (dentro de `measure`); ligadas, 2 contas a mais por draw com tabela.
Lacunas locais decididas: o critério é `!compact_blocks.empty()` (o mesmo de `table_split.Note`), passado a `Simulation::Note` como parâmetro `has_table` sem valor padrão; o histórico por pipeline continua um só, alimentado por todos os draws; "primeiro uso" do recorte é o primeiro draw do pipeline que também tem tabela; as taxas são sobre os draws comparados com tabela.
Parei por: fim da entrega. Nenhuma condição de "Pare se" ocorreu (o critério está em escopo, só a trás).
```

Frase nova, no fim da linha `Draw storage simulation (DP0)` (a linha e a contagem por nível não mudam):
`... . Draws with a compact table: <n>/s, of which a pipeline's first use <n>/s. Of those compared, the hit rate of keeping 1/2/4/8 results per pipeline: handle words <n.n>%/<n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>; age of the hits within 8, same frame/previous frame/older: handle words <n.n>%/<n.n>%/<n.n>%, view and sampler ids <...>`


<!-- moved from docs/draw-path-plan.md -->

### 7.3 Leitura da rodada de DP0 (planejador, 2026-11-14; `dev` `73a8ed95`; partidas `191657`, `191839`, `192120`, `192431` em `logs/2026-11-14-dp0-73a8ed9/`)

Grau: medido, uma partida por jogo, um relatório de 4 s de cada (o penúltimo), nível completo das estatísticas (os tempos por draw incluem os hashes da própria medida; o custo dela contra
"sem estatísticas" está em 7.4 e em `speed-round.md` V10.7). Não é medida de
velocidade. A sacada tinha ~3.170 draws por quadro contra 2.521 na partida `105948`: não comparo as duas.

| | Ocarina, sacada | FE, praça | Bananza, caverna |
| --- | --- | --- | --- |
| FPS; draws por quadro; µs por draw | 17,5; ~3.170; 8,57 | 18,4; ~3.660; 9,17 | 27,6; ~7.450; 3,48 |
| trás: preparar draw / outras escritas (% do tempo) | 47,6 / 23,8 | 61,8 / 15,4 | 71,5 / 11,8 |
| acerto guardando 1 / 8 por pipeline: palavras de handle | 75 / 85% | 78 / 86% | 97,5 / 98% |
| idem: ids de view e sampler | 78 / 94% | 78 / 86% | 98,5 / 99,9% |
| idem: bindings de storage | 87 / 97% | 81 / 83% | 91 / 91,5% |
| idem: bindings de uniforme | 6 / 22% | 23 / 31% | 35 / 38% |
| idem: bytes de uniforme copiados | 8 / 15% | 44 / 46% | 28 / 30% |
| idem: os cinco juntos | 5 / 10% | 16 / 17% | 26,5 / 28% |
| draws com tabela compacta: parcela; µs de handles + views + descritores | 27%; 8,5 | 9%; 26,9 | 0%; — |
| os mesmos três spans nos draws sem tabela (µs) | 0,81 | 0,51 | 0,49 |
| escritas de uma palavra no 3D, sem o que disparam: por s; ns cada | 2,55 M; 68 | 2,99 M; 37 | 3,36 M; 36 |
| corridas de escritas não executáveis: tamanho médio; parcela em corridas de 4 ou mais | 2,21; 16% | 2,20; 27% | 1,62; 17% |
| cópias de uniforme por draw; falhas do memo por endereço novo, por draw | 5,4 × 3,0 KB; 3,2 | 3,4 × 1,7 KB; 4,9 | 4,3 × 1,6 KB; 1,6 |
| lotes do `FlushCaching` com faixa em buffer registrado | 100% | 100% | 100% |

O que a rodada decide:

- **O draw inteiro guardado não paga** (os cinco juntos: 5 a 28%): os uniformes mudam quase sempre. Seções
  independentes (4.4) confirmadas como a forma. Guardar 8 em vez de 1 rende pouco fora das views do Ocarina; os
  acertos são do mesmo quadro em 80 a 97% (o último draw do mesmo pipeline basta como primeira tentativa).
- **DP2 encolhe para os draws com tabela compacta.** Neles está 80% (Ocarina) e 83% (FE) do tempo de texturas; os sem
  tabela já custam 0,5 a 0,8 µs e o Bananza não tem nenhum. Teto, se todo draw com tabela acertasse: ~7 ms por quadro
  no Ocarina (15,1 mil/s × 8,5 µs) e ~8,7 ms no FE (6,0 mil/s × 26,9 µs); nada no Bananza. **Falta um número:** a
  simulação não separa os draws com tabela; se as faltas (15 a 25%) se concentrarem neles, o acerto ali pode ser
  baixo. O portão de 7 (≥ ~50% em dois jogos) vale para esse recorte, ainda não medido.
- **DP5 vale menos que o estimado.** Corridas de ~2,2 escritas; teto de ordem de 2 a 3 ms por quadro no Ocarina
  (~1 M de escritas não executáveis por s, se cada uma poupasse ~45 ns), menos nos outros. Dois registradores pesam
  sozinhos no Ocarina: `0x6c3` (50 mil/s, 654 ns cada, sempre dispara trabalho: ~1,9 ms por quadro) e `0x556`
  (47 mil/s, 315 ns); pela numeração herdada seriam o report de query e o modo do render condicional (hipótese). Olhar esses dois handlers é mais barato que o bloco e vem antes dele.
- **DP4, cópia pulada por bytes iguais:** portão de 30% cumprido só no FE (44%) e no limite no Bananza (28%); no
  Ocarina 8%. A falha do memo é por endereço novo em todos (1,6 a 4,9 por draw): o caminho é o cache de tradução do
  endereço (6), não a comparação de bytes. Hipótese a conferir no código: se o tamanho copiado (1,6 a 3 KB por
  binding) é o que o shader usa ou o que o jogo liga.
- **DP6, filtro do `FlushCaching`:** a condição ("a maioria não toca buffer registrado") é falsa nos três: 100% dos
  lotes têm faixa em buffer registrado. O filtro negativo por página **não se aplica**; sai da lista.
- **Bananza** não ganha com DP2: o draw dele (3,48 µs, 7.450 por quadro) está em buffers (0,72 µs), uniformes
  (0,62 µs) e `post configure` (0,64 µs, que inclui os hashes da medida). Ganho ali vem de DP3 (buffers de vértice
  iguais em 60%) e de DP4.

Ordem que sai disto: (1) a simulação separada por draws com tabela, mais a leitura dos handlers `0x6c3` e `0x556`
(baratos, decidem DP2 e adiam DP5); (2) DP2 restrito à tabela compacta, se o recorte passar o portão; (3) tradução do
endereço dos uniformes (DP4); (4) DP3; DP5 só depois, se os dois handlers não explicarem as escritas.

**Recorte por tabela compacta (planejador, 2026-11-14; partidas `194357` Ocarina e `194539` FE em
`logs/2026-11-14-gpu-lists-cut-614ff48/`, `dev` `614ff486`; medido, uma partida, três relatórios iguais em ±1 ponto no
Ocarina).** As duas rodaram com `gpu_written_lists=cut` no padrão (o FE a 7 a 8 FPS por isso, `gpu-produced-data-plan.md`
15.22); a taxa é por draw e não deveria depender disso, mas no FE é hipótese até uma partida em `off`.

| Draws com tabela, acerto guardando 1 / 2 / 4 / 8 | Ocarina, sacada | FE, praça |
| --- | --- | --- |
| palavras de handle | 54 / 64 / 70 / 70% | 23–30 / 28–35 / 31–40 / 32–45% |
| ids de view e sampler | 58 / 72 / 81 / 84% | igual às palavras de handle |
| idade dos acertos | 94% do mesmo quadro (handles) | 100% do mesmo quadro |

- O portão de DP2 (≥ ~50% em dois jogos) **só passa no Ocarina**. Ganho estimado: ~4 a 5 ms por quadro no Ocarina
  (teto de ~7 ms × 54 a 70%), ~2 a 3,5 ms no FE (teto de ~8,7 ms × 25 a 40%), nada no Bananza.
- Guardar 4 por pipeline rende +16 pontos no Ocarina e +8 a 10 no FE sobre guardar 1: aqui N > 1 paga.
- No FE quase nada se repete entre quadros nesses draws, e a tabela tem ~1.010 elementos a ~35 ns cada: ali o custo é
  o tamanho da tabela, não a falta de memória do draw. Guardar o draw não é a resposta para o FE; a pergunta certa é
  por que o draw liga 1.010 elementos (quantos o shader usa), a conferir no código antes de qualquer desenho.
- **Decisão:** DP2 não vai a desenho fechado agora. Custa DP1 mais a separação dos efeitos (4.1) para ~4 ms num jogo.
  Antes dele: os handlers `0x6c3` e `0x556`, a tradução do endereço dos uniformes e o tamanho da tabela do FE.


<!-- moved from docs/draw-path-plan.md -->

### 4.1 Três operações

1. **Resolver:** usa o construtor atual para obter a descrição lógica e capturar as entradas que a determinaram.
   Pode criar recursos pelo cache; não é puro. A extração separa os efeitos por uso hoje chamados na resolução.
2. **Validar:** compara as testemunhas com fatos observados válidos. Não grava comandos, não cria recurso, não toca
   LRU nem sincroniza dados; devolve acerto ou falta com motivo.
3. **Aplicar:** executa os efeitos deste uso com funções existentes: preparação de imagem, aliases, sincronização
   de buffer, marcação de escrita, feedback, barreiras, observadores e emissão no ponto original.

Acerto: observar, validar e aplicar. Falta ou `off`: resolver e aplicar. `verify` escolhe um resultado antes de aplicar
(4.5). Consultas de coerência que precisem de efeitos para obter bytes corretos pertencem ao contrato de leitura e
continuam na posição exigida; não são escondidas em validar.

Idempotência vale para operações "garanta que está em dia" dentro do mesmo contexto de uso; **não** autoriza repetir
emissão de draw, query, marcação ou evento. O desenho fechado inventaria a ordem por seção e confere se preparar um
alias ou buffer invalida uma referência: nesse caso ela é resolvida de novo antes de emitir, ou a seção não é guardada.
O inventário inclui `CheckFeedbackLoop`, barreiras e `DiscardWatch::ObserveGpuRead`; comparar payload não o substitui.

### 4.2 Testemunhas: o que um resultado guarda para poder ser validado

| Tipo | Guarda no núcleo | Fatos fornecidos pelo adaptador | Cobre |
| --- | --- | --- | --- |
| Estado | valores realmente lidos (bindings de cbuf, tabelas, limites, modos) | estado deste uso | mudança de registrador/binding |
| Memória | identidade do espaço, faixa, bytes copiados e identidade do mapeamento | bytes cuja leitura é válida e condição de coerência da faixa | escrita da CPU e produtor GPU registrado |
| Recurso | domínio, tipo, índice e geração, mais versão de conteúdo quando necessária | existência e carimbos do cache dono | destruição/reuso; mudança de conteúdo não é geração de slot |
| Versão | proveniência e versão exigida quando houver produtor GPU | versão disponível, conclusão e publicação pertinentes ao consumidor | produtor processado não equivale a bytes concluídos/publicados |
| Global | contexto raro pertinente (reescala, canal, limites) | contexto atual | mudança de modo |

- **O que não tem testemunha não é guardado**, contado por motivo. Hash serve à busca, nunca é prova de igualdade;
  aceitar um acerto exige comparação completa das entradas e identidades que a seção usou.
- `IsRegionGpuModified` continua filtro da autoridade atual; resultado negativo não substitui bytes nem testemunhas.
  Ponteiro de host, se memoizado, fica privado do adaptador; mapeamento e lifetime são conferidos **antes** de dereferir.
  A extração não promete corrigir a corrida herdada de `MapGeneration` (2); o fechamento deve mostrar leitura segura
  para o ponteiro retido, ou usar leitura/cópia pelo caminho existente sem reter esse ponteiro.
- **Versão consumida:** preserva-se a seleção de bytes do caminho atual. O contrato de leitura é o ponto de integração
  da regra de versão dos pontos de espera (`gpu-produced-data-plan.md` 15.17); não cria outra autoridade de coerência.
  Igualdade de bytes agora não prova que são a versão exigida pelo guest. Falta de proveniência necessária impede
  guardar; DP2 não se declara conserto do defeito do Bananza nem exatidão além do caminho atual.
- **DP1:** cache possui geração sob a trava existente; trás consulta com os locks de hoje, na ordem de hoje. Definir
  incremento no descarte/reuso, reset de cache/canal e wrap no desenho fechado. Antes de repetir uma identidade,
  invalidar seus consumidores; geração não é fence e não mantém recurso vivo na GPU. Os 4 bytes por slot são proposta
  a confirmar; aposentadoria da GPU continua no mecanismo existente.

### 4.3 Onde mora e como é achado

A composição associa ao pipeline um bloco contíguo de pacotes lógicos, sem exigir que o núcleo inclua a classe do
pipeline. O pipeline possui o armazenamento; os caches possuem os recursos. Referência guardada não impede despejo.
Os artefatos Vulkan ficam no adaptador, com lifetime próprio; destruir o pacote não antecipa liberação na GPU.

Primeira tentativa: último uso do mesmo pipeline. DP0 decide se N posições por hash de seletores pagam o custo;
colisão sempre confere entradas. Antes de implementar, fechar capacidade por seção, teto por pipeline **e sessão**,
limite de bytes capturados, crescimento e despejo. Ao exceder, caminho atual com motivo contado, sem alocação
inesperada por draw. O bloco pode nascer no primeiro uso e ser reutilizado; não usa frame allocator para dados que
precisam sobreviver ao quadro. Layout AoS/SoA é escolha por acesso medido, não exigência de ECS.

### 4.4 Seções independentes

Texturas (handles, views e samplers: 3,19 µs hoje), storage (0,80), buffers (parte de 0,89) e uniformes (1,12).
Cada seção tem testemunhas próprias; uniformes mudarem não derruba texturas. Não se mistura metade velha com metade
nova dentro de uma seção. Dependência cruzada real (buffer que contém handles, alias, mapeamento) é registrada e
invalida todos os resultados afetados; seção independente não significa coerência independente.

### 4.5 Conferência e contadores

- `draw_packets=verify`: no acerto, recalcula pelo construtor de referência sobre entradas equivalentes e compara
  referências, bindings e conteúdo lógico; artefatos Vulkan têm comparação no adaptador. Efeitos por uso e emissão
  executam **uma vez**, com o resultado escolhido. Se a referência não puder ser separada dos efeitos, essa seção
  não entra até existir um procedimento diferencial que preserve a ordem sem duplicá-los.
- Divergência: usa o resultado novo, conta e registra (pipeline, seção, testemunha), desliga a retenção daquele pipeline
  até o fim da sessão. Falta por primeiro uso, testemunha, limite, despejo e não guardável tem motivo distinto.
- Testes no núcleo real: comparação de bytes, colisão de hash, gerações, reuso/reset/wrap, limites e invalidação
  cruzada. Oráculo diferencial em sequências com escritas; adaptadores falsos conferem ordem e quantidade de efeitos,
  incluindo acerto, falta e `verify`. Casos dos adaptadores reais e imagem no Windows cobrem a fiação que o núcleo não vê.
- Reaproveitar harnesses da seção 2; casos novos derrubados por mutação. TSan cobre acessos concorrentes reais de
  publicação/adaptadores quando existirem; rodar só o validador puro não prova ausência de corrida na integração.

### 4.6 Política

`draw_packets = off | on | verify` (L4), entregue à composição como valor. Padrão inicial `off`. Passa a `on` no `dev`
quando, nos quatro jogos de referência, `verify` der zero divergência, imagem/workload equivalentes e a sacada mostrar
ganho acima do ruído; A/B devido antes do `main`. A comparação é exata quanto às entradas observadas, com as limitações
do caminho atual descritas em 4.2. Confiar só em época em vez de comparar bytes, se a medida pedir, exige mitigação de
`AGENTS.md` 4.1, com nome que diga o que pula; comandos continuam exatos em todos os modos.

### 11.1 Medida antes do código: a espera da trava por núcleo (planejador, 2026-11-15; classe localizada, só estatística)

Linha nova, nível completo, depois de `Cache locks`: por núcleo emulado do jogo (e "outras threads" para quem não é
núcleo), aquisições por segundo e microssegundos de espera por segundo de `OnCPUWrite`, e o mesmo do balde `other`
(leituras, `GetFlushArea`). A linha `Cache locks` e os seus números não mudam. A sonda só roda quando a linha é
impressa (`BackStats::Probes`, `speed-round.md` V10.7). O núcleo chega a quem cronometra a trava sem mudar assinatura
de função do emulador fora das estatísticas. Pare se saber o núcleo exigir estado lido de outra thread.


<!-- moved from docs/draw-path-plan.md -->

## 14. MD: leituras de memória de macro sem o dreno (planejador, 2026-11-15; achado, antes do levantamento)

**O que é (verificado no código daqui):** no canal nativo a macro lê memória por FIFO DMA (`Maxwell3D`, `memory_read`
da macro nativa) e a frente faz `split.Drain` antes de **cada** leitura: 22,9 mil/s no Ocarina com `cut`, ~1.250 por
quadro, mais de um a cada três draws. A frente nunca fica mais que uns poucos draws à frente da trás.

**O que a referência faz (lido em `docs/reference/fritchii-v5.8.4-4f5c531`, `engines/maxwell_3d.cpp`,
`FrontDmaRead`; o Lichii `87d84d5` tem a forma anterior, com `FrontNoteWrites` e `WaitForWrites`).** O comentário dela
descreve o nosso estado: o Ocarina lê um report de oclusão por objeto (macro `0xe2c`), as páginas são escritas pela
GPU, "the front and the back took turns". As correções, nesta ordem no código: (1) palavra que um upload de uniforme
ainda na fila vai escrever é lida do próprio upload (`ForwardRead`; "9,600 waits a second in Ocarina's forest");
(2) depois de uma leitura drenada, a frente guarda as páginas e a posição do anel, e as leituras seguintes dessas
páginas não drenam enquanto nada mandado desde então puder escrevê-las: faixas anotadas pela frente para upload de
uniforme e report, escritores sem faixa, escritas que a trás registrou para cada dispatch, e nenhum report pendente
no cache de queries; (3) um modo que drena de novo, relê e conta diferenças.

**Por que importa:** é a diferença estrutural mais clara contra a referência do Ocarina achada até aqui (grau: a
referência afirma o problema e a correção no código; o ganho aqui é hipótese). **O que não pode ser copiado como
está:** a frente de lá consulta o cache de queries e o de buffers com a trás rodando; aqui a frente não consulta
caches sem `DrainBack` completo (`AGENTS.md` 4), então o desenho próprio precisa de uma forma em que o que a frente
lê é dela ou é publicado sem trava pela trás. **Próximo passo:** levantamento de leitura da referência (os commits,
cada estrutura do split que ela usa, os números que ela relata, o que o nosso `GpuSplit` já tem) e, com ele, o
desenho. Antes do código, a linha de 13 diz quanto da frente está parado nessas leituras.

<!-- moved from docs/draw-path-plan.md -->

## 8. Aproveitar a obra (`AGENTS.md` 4): o que já estava documentado para esta área

| Otimização documentada | Decisão | Motivo |
| --- | --- | --- |
| C0, descriptor set por banco (`future-optimizations-plan.md` 3) | fica para depois de DP2 | o payload guardado por draw cobre o mesmo custo no caminho push; o portão G1 sai de DP0 |
| C, heap bindless (`future-optimizations-plan.md` 4) | não entra | muda o shader gerado e pede os portões C-1 e C-2; reavaliar com o que sobrar depois de DP2 |
| E1, tamanho contíguo (`perf-ledger.md` 8.4) | feito (`speed-round.md` V8.4) | falta a rodada |
| E2, `FlushCaching` por draw | entra em DP6 | o contador que 8.4 pedia existe (V10.4, item 4) |
| E4, chave do pipeline; E6 e CQ6, fatos por pipeline; E7, LRU | entram em DP6 e DP2 | mesma área, commits próprios |
| E5, storage e texture buffers resolvidos em todo draw | é DP3 | — |
| CQ3, tabela de 1 elemento decodificada direto (`perf-ledger.md` 9.1) | absorvido por DP2 | o draw guardado pula a decodificação inteira no acerto |
| ids de view em vetor (Eglantine `863730d82`) | absorvido por DP2 | o acerto não consulta o mapa de ids |
| uniformes pequenos iguais (Eglantine `202c6b035`) | é DP4 | — |
| P-4, escritas de macro em bloco (`ocarina-walk-design.md` 5) | é DP5 | — |
| cache de tradução por thread (`gpu-contract-inventory.md` 7.9.37, P5) | decide-se em DP4 | só se a falta do memo for endereço novo |

## 9. O que não entra, e por quê

- **Rastrear escrita do jogo por proteção de página para as páginas de uniform e de handle:** custa nas threads do
  jogo, que já esperam as travas dos caches (`perf-ledger.md` 3), e a validação por conteúdo dispensa.
- **Memória do jogo ligada direto como buffer (sem cópia de uniform):** em Fast o jogo reaproveita a memória antes de a
  GPU ler (`gpu-produced-data-plan.md` 15.12); pede sinalização exata de conclusão primeiro.
- **Segurar as travas dos caches por vários draws; terceira thread; juntar a gravação do Vulkan:**
  `perf-ledger.md` 8.5 já decidiu, e nada aqui muda as premissas.
- **Trocar o backend:** o Vulkan worker está em 20% de um núcleo (`speed-round.md` V10.1). A fronteira neutra preserva
  a possibilidade de mudar API; não exige portar nem redesenhar todos os backends agora.
- **ECS, work-stealing, triple buffering e timestep fixo:** o texto de engines inspira localidade e fronteiras, mas
  esses mecanismos não têm gargalo/requisito demonstrado aqui. Donos de thread e a ordem do guest continuam os mesmos;
  snapshot é do uso observado, não licença para consumir o quadro anterior.
- **Frame graph e fallback visual genérico:** sem reordenar comandos do guest ou mascarar shader recusado com textura
  padrão. Falhas têm resultado/diagnóstico explícito; falha de memo usa o construtor atual. Hot reload não é objetivo.
- **Asserts como única defesa:** builds de produção também recusam referência inválida e contam o motivo; assertions
  e validation layers complementam os contratos, não são a garantia de correção.

## 10. Riscos e o que derrubaria

- **Efeito esquecido ou repetido** (risco maior): `verify` de payload não prova ordem. Exige inventário, casos de
  efeitos por acerto/falta/verify e integração real, reaproveitando `PrepareImageView` e `SynchronizeBuffer`.
- **Ponteiro obsoleto, reuso ou versão errada:** geração de slot, mapeamento e versão de bytes são fatos distintos.
  Identidade não retém recurso; versão não conclui GPU. Fechamento sem lifetime seguro ou proveniência é incompleto.
- **Acoplamento por tipos ou duplicação:** pacote com `Vk*`, núcleo lendo cache concreto, regra de validade no backend
  ou novo gerenciador paralelo viola 3.1; corrigir a fronteira antes de entregar a etapa.
- **Taxa de acerto baixa:** simulação responde recorrência antes de codar; acerto real inclui todas as testemunhas.
  Abaixo do portão não se constrói a seção; simulação não mede ganho nem certifica correção.
- **Custo residual:** política `off` mantém uma leitura por draw proposta; não aloca/captura/testemunha nesse caminho.
  `on` observa entradas e aplica efeitos em todo uso; custo de indireções, cópias e memória retida entra no A/B.
- **Derruba o plano:** simulação abaixo dos portões; divergência sem explicação por testemunha faltante; ganho da
  sacada abaixo do ruído após DP2; regressão de imagem ou custo acima do orçamento nos jogos que passam pelo caminho.


<!-- moved from docs/draw-path-plan.md -->

### 11.2 Relato: a espera da trava por núcleo (codador, 2026-11-15; `717878bf..1e6c58a7`)

```text
Item: 11.1. Commits: `717878bf..1e6c58a7` (1 código; este relato em commit próprio). Relato: `draw-path-plan.md` 11.2.
Harnesses: back-stats-harness 18 casos / 643 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12; 1 asserção
  falha, a da base (`PrepareCounter ... outside the level (basic)`, `perf-report`); base 16 casos / 638 asserções, a mesma
  falha. Os 2 casos novos rodam também num processo filho com a variável ligada: 4 asserções no pai, 56 no filho.
  storage-cache-harness: 32 casos, 9 execuções do build otimizado (stats off/on/verify × 3 ordens) verdes; os builds
  ASan não fecharam (disco da sessão cheio, `ld`). command-list-harness: não compila na base (`dma_pusher.cpp`, fmt 9).
Mutações: 15 de 15 derrubadas por asserção (9 em `back_thread_stats.h`, 6 em `.cpp`); controle 0 de 17 casos falhando
  (o `perf-report`, falha da base, fora do controle); as 16 mutações antigas continuam derrubadas (31 no total).
msvc-check: 3 file(s): 3 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s). Com -Dslots= -Dsignals=public -Demit= (clang à mão, o msvc-check não aceita defines): `back_thread_stats.h` limpo; `memory.cpp` só com os 7 erros da base (`slots` em `device_memory_manager.h` e `contiguous_run_cache.h`); `back_thread_stats.cpp` usa `emit` como nome local (da base).
Não compilou na nuvem: `core/memory.cpp` no build do projeto (o msvc-check o analisou), `vk_rasterizer.cpp` (não mudou).
Só o Windows confirma: o nível completo imprime a linha com números nas partidas do FE e do Ocarina; a soma das
  células `OnCPUWrite` das linhas bate com `Cache locks: OnCPUWrite` (menos a trava do draw); o nível 1 não paga a sonda.
Custo esperado: caminho por escrita do convidado (`HandleRasterizerWrite`, `HandleRasterizerDownload`,
  `InvalidateGPUMemory`) e por trava de cache fora do draw. Sem o nível completo: uma leitura de `probe_lines` e um
  salto por chamada; nada medido no jogo.
Lacunas locais decididas: grupo `held` e nível completo para a linha; nota do núcleo em `thread_local u32 guest_core`
  em `back_thread_stats.h` (padrão `NUM_CPU_CORES` = "outras threads"), escrita por `NoteGuestCore` nas três funções
  de `memory.cpp` que levam a um bloqueio; balde decidido pelo endereço do contador no `LockTimer`; o teste roda num filho.
Parei por: fim da entrega.
```

Texto exato da linha (`NUM_CPU_CORES` = 6; células `núcleo contagem/s µs/s | contagem/s µs/s`, OnCPUWrite antes da barra):

```text
Lock waits by guest core (11.1; OnCPUWrite | other): core 0 0/s 0 us/s | 0/s 0 us/s; core 1 0/s 0 us/s | 0/s 0 us/s; core 2 3/s 1000 us/s | 7/s 2000 us/s; core 3 0/s 0 us/s | 0/s 0 us/s; core 4 0/s 0 us/s | 0/s 0 us/s; core 5 0/s 0 us/s | 0/s 0 us/s; other threads 11/s 500 us/s | 13/s 3000 us/s
```

- **Núcleo sem estado de outra thread:** a trava é tomada na própria thread do núcleo, dentro de `HandleRasterizerWrite`,
  `HandleRasterizerDownload` ou `InvalidateGPUMemory`; a nota é da thread e só ela a lê. Thread que nunca passou por elas
  (GPU, trás, serviços) fica em "other threads". Verificado no código (`OnCPUWrite` de `vk_rasterizer.cpp` roda no
  chamador); não verificado em execução.
- **Fora das células:** a trava da thread do draw (balde `draw thread outside draws`) e `cached writes`; as células
  somam só os baldes `OnCPUWrite` e `other` da linha `Cache locks`, menos o que a thread do draw tomou.
- **Modo de uma só thread (`is_multicore` falso):** a thread única traz o núcleo atual por `GetCurrentHostThreadID`;
  a nota é refeita a cada chamada, então segue a troca de núcleo. Não medido.
- **`back-thread-split-plan.md` 3.29 ponto 3:** a tabela de linhas é datada e já não lista as linhas da V10.3; não foi
  tocada (índice de linhas, se o planejador quiser, fica para o fechamento).
- **Surpresa:** `mutants.py` não roda na base (o controle cobra o caso `perf-report`, que falha na base); a rodada de
  mutações pulou esse caso só no ambiente. A variável `mode` é `const` lida na partida, então os casos que precisam do
  cronômetro ligado reexecutam o próprio binário por tag (`[lock-by-core]`).



<!-- moved from docs/draw-path-plan.md -->

## 2. O que existe e o que falta

Base conferida em `2c04ac55` (leitura estática, sem execução):

- `TextureCache::VisitImageView`, em `texture_cache.h`, lê a TIC, consulta/cria a view e chama `PrepareImageView`.
  A preparação delega a `PrepareImage`; a separação existe como funções, mas a resolução ainda dispara o efeito.
- `GraphicsPipeline::ConfigureImpl`, em `vk_graphics_pipeline.cpp`, coordena caches, barreira pós-cópia, atualização
  dos alvos e `CheckFeedbackLoop`. A chamada de `draw_coherence.Note` recebe hashes calculados nesse adaptador.
- `draw_path_stats.h` já recebe valores e hashes sem conhecer Vulkan nem a função de hash. DP0 amplia esse núcleo;
  `src/tests/video_core/draw_path_stats.cpp` e `tools/frame-stats-harness` já o exercitam.
- `Common::SlotId`, em `common/slot_vector.h`, guarda índice, sem geração. DP1 precisa ampliar o armazenamento existente
  de identidade, mantendo os caches como donos; não abre um gerenciador de recursos paralelo.
- `MapGeneration`, em `map_generation.h`, carimba resultados derivados do mapeamento, mas documenta que **não elimina
  a corrida herdada** entre escrita e leitura da tabela. Igualdade de geração não prova segurança de um ponteiro.

O levantamento anterior de memos está em `speed-round.md` V10.2: derivar custa mesmo quando comparar acerta. É hipótese
que a geração global de texturas invalide demais; DP0 mede. Os dez fatos distintos (bytes, descritor, mapeamento, vida
na GPU, dependência, processamento, conclusão, publicação, invalidação e aposentadoria) de
`future-optimizations-plan.md` 1 continuam distintos neste desenho.

## 5. Escritas de registrador em bloco (DP5)

O pré-desenho e as cinco provas pedidas estão em `ocarina-walk-design.md` 5 ("Escritas de macro em bloco"): a frente
junta as escritas de macro seguidas a registradores sem efeito de escrita numa entrada; a trás aplica sombra e flags
de sujeira de cada uma, em ordem, sem chamada virtual nem o `switch`. Gatilhos continuam um a um. Comandos continuam
exatos. O tamanho sai de DP0: escritas por macro, parcela fora da máscara de execução, tamanho das corridas e
nanossegundos por entrada sem o que ela dispara (linhas `Front macro writes` e `Back thread ring by engine`).

Aplicação das fronteiras propostas: classificar métodos reaproveita `front_method_class.h`; a frente monta dados de
escritas, sem consultar caches/scheduler; o anel transporta o bloco; a trás aplica sombra, dirty e efeitos na ordem
original. O desenho fechado define quem possui o bloco até o consumo e como ele é reutilizado. O núcleo que decide
se uma corrida pode ser agrupada recebe métodos/valores; não inclui `GpuSplit`, motor concreto ou Vulkan. A extração
não muda os donos das threads nem transforma gatilho em escrita simples.

## 6. Custos fixos por draw (DP4 e DP6)

Cada item fica no dono existente; o caso de uso só recebe o resultado. Nenhum filtro ou memo cria outra autoridade
para dizer se memória está em dia, nem presume que uma nova alocação Vulkan preserva endereço antigo.

- **`FlushCaching`:** 58 mil lotes por segundo, cada um com duas travas. Se a linha `Flush caching batches by origin`
  mostrar que a maioria não toca imagem nem buffer registrado, um filtro negativo por página (o padrão de CQ4) antes
  das travas.
- **Uniformes:** cópia pulada quando os bytes são os da última cópia da mesma posição (linha `Fast uniform copies`,
  campo `fast uniform bytes`); se o memo de binding falha por endereço novo, cache de tradução do endereço
  (`gpu-contract-inventory.md` 7.9.37, P5).
- **Chave do pipeline** recalculada só quando um registrador dela muda (`perf-ledger.md` 8.4, E4): risco de imagem, entra
  com a comparação das duas chaves no modo `verify`.
- **LRU** tocada uma vez por quadro (E7), se preservar a política de retenção do cache; não é regra do núcleo do draw.
  Fatos fixos por pipeline calculados na criação (E6, CQ6), junto de DP2.


<!-- moved from docs/draw-path-plan.md -->

### 14.1 MD-0: simulação na frente, antes do mecanismo (classe localizada, só estatística)

Como o DP0: mede quantas leituras dispensariam o dreno sob cada regra, sem mudar nenhuma leitura (todas continuam
drenando). Uma linha nova, nível completo, com a sonda só quando a linha é impressa (`BackStats::Probes`).

- **Estado, só da frente:** por página de 4 KiB lida, a posição da foto simulada; uma tabela de mapeamento direto,
  de tamanho fixo, da última escrita anotada por palavra de 4 bytes (posição e tipo: upload de uniforme ou report);
  as posições do último dispatch de compute, do último escritor sem faixa, do último draw e da última chamada adiada
  ainda não classificada. Endereços no espaço da GPU do canal (a simulação declara que não resolve apelidos).
- **A cada leitura de macro** (N palavras num endereço), a primeira razão que valer, nesta ordem: sem foto da página;
  escritor sem faixa desde a foto; dispatch desde a foto; colisão na tabela; escrita anotada sobre as palavras lidas
  que não seja upload cobrindo todas (inclui report); todas as palavras cobertas por upload desde a foto
  (**encaminhável**); nada (**acerto**). O acerto e o encaminhável saem separados em "com draw mandado desde a foto" e
  "sem", e em "com chamada adiada não classificada desde a foto" e "sem". Toda razão que não é acerto nem
  encaminhável refaz a foto das páginas lidas na posição atual.
- **Onde anotar:** `FrontWrite` e `FrontCallMultiMethod` (`cb_data`, report, draw pendente), a troca de motor em
  `GpuSplit::SwitchEngine` (o que foi mandado a outro motor: compute como dispatch, os demais como sem faixa) e
  `Defer`/`DeferFunction`. O relato lista cada lugar que chama `Defer` e `DeferFunction`, com o que a função adiada faz
  à memória do jogo (escreve, descarrega cache, nada), lido no código: é a tabela que o mecanismo vai precisar.
- **Linha:** leituras por segundo e palavras por leitura; páginas com foto; por segundo, cada razão; acertos e
  encaminháveis nas quatro combinações; uploads e reports anotados por segundo.
- **Custo declarado:** com a linha desligada, uma leitura de booleano por entrada anotável da frente; ligada, uma
  inserção na tabela por palavra de upload (400 a 530 mil/s).
- **Pare se:** anotar exigir estado da trás ou de cache; ou a posição do anel não estiver disponível no ponto.

**O que a simulação decide:** se "acerto sem draw" for pequeno e "acerto com draw" grande, o item depende da regra 4
dos draws, e ela vai ao usuário e ao revisor com os dois números; se o encaminhável for grande, ele sozinho é uma
primeira etapa só da frente, exata sem hipótese.


<!-- moved from docs/draw-path-plan.md -->

### 7.4 Perfis de CPU sem estatísticas: o alvo muda (planejador, 2026-11-15; `dev` `dbbc07c`; `logs/2026-11-15-perfis-dbbc07c/`)

Grau: medido, um perfil de ~20,7 s por jogo, sem estatísticas (`131625` FE na praça, `off`; `132327` Ocarina na
sacada, `cut`, que é o que desenha a folhagem), mais uma partida de cada com o nível completo (`132927`, `132809`).
O perfil só vê CPU amostrada: espera bloqueada não aparece nele, aparece nas linhas de estatística. Do usuário: o nível
completo custa 6 a 7 FPS no Ocarina e 2 no FE; numa máquina mais forte (5800X3D, 9070 XT) o ponto lento da praça fica
no mesmo FPS (relato, sem partida guardada).

| Thread, % de um núcleo | FE, praça | Ocarina, sacada |
| --- | --- | --- |
| trás (`GPUBack`) | 72 (4% disso é o laço vazio) | 77 (17% disso é o laço vazio) |
| jogo, `CPUCore_0` | 57 (75% JIT; ~4,5% disputando trava) | **93** (64% JIT; ~14,5% lendo o relógio; ~10% lendo memória em cache da GPU) |
| frente (`GPU`) | 29 (24% disso girando no dreno) | 56 (55% disso girando no dreno) |
| worker do Vulkan | 26 (driver) | 23 |
| draws, parcela da trás | 60% | 41% (compute 15%) |

- **Nenhuma thread está saturada no FE**, e a trás tem folga nos dois. O quadro não é limitado só pelo trabalho da
  trás: cortar µs por draw rende menos que 7.3 supunha enquanto a cadeia esperar por outra coisa.
- **FE: as threads do jogo esperam a trava dos caches.** Linha `Cache locks` (`132927`): `OnCPUWrite` 146 mil
  aquisições/s, **751 ms/s esperando** (5,1 µs cada, a ordem de um draw); a trás segura a trava dos draws 40% do
  tempo; 100 mil escritas seguradas/s, 97% em página que o núcleo já segurava. No perfil: `CPUCore_0` em
  `RtlpAcquireSRWLockExclusiveContended`/`RtlBackoff`, e a trás acordando quem espera a cada `unlock`
  (`NtAlertThreadByThreadIdEx`, 2,7% da trás). É o item E2 de `perf-ledger.md` 8.4 (~44 ms por quadro, igual a hoje),
  nunca atacado; o Lichii o resolve (`perf-ledger.md` 6, item 8: `a34e72fe`, `e423d1bd`, `c737012e`). Espera por troca
  de thread do sistema pouco depende da CPU: casa com o relato da máquina mais forte (hipótese).
- **Ocarina: a thread principal do jogo é a mais ocupada (93%)** e gasta ~25% disso em chamadas do emulador: lê o
  relógio (`GetCNTPCT`, milhões de vezes por segundo: laço de espera do jogo, hipótese) e lê palavras em página de
  cache da GPU pelo caminho lento (`Read32` → `HandleRasterizerDownload`). `Cache locks` (`132809`): `OnCPUWrite`
  101 ms/s e "other" 145 ms/s de espera.
- **O que os perfis tiram de 7.3:** os tempos por draw com estatísticas estavam inflados; sem elas o draw do Ocarina é
  ~32% do tempo de parede da trás e o do FE ~43%. As cópias da tabela de ~1.010 elementos do FE aparecem como
  `memcpy` em `PushImageDescriptors` (5,1% da trás) e em `ConfigureDraw` (2,4%).

**Ordem revista:** (1) FE e Ocarina: escritas e leituras do jogo sem a trava dos caches quando a página não precisa
dela (E2; porte do Lichii conferido contra o caminho de escritas seguradas daqui); (2) Ocarina: o que a thread
principal espera em laço e por que a leitura cai no caminho lento; (3) cópias da tabela do FE; (4) o resto de 7.3
(handlers `0x6c3`/`0x556`, tradução do endereço dos uniformes); DP2 continua adiado.

## 13. Esperas de GPU por origem: medida (planejador, 2026-11-15; classe localizada, só estatística)

**Por quê.** `Wait(tick) on other threads` soma 181 ms/s no FE (127/s, 1,4 ms cada) e 204 ms/s no Ocarina (312/s):
8,5 e 11 ms por quadro de threads fora da trás paradas à espera da GPU do host. Espera de ida e volta de GPU não
depende da CPU (casa com o relato da máquina mais forte, hipótese), mas o contador mistura origens de natureza
diferente: a apresentação (thread própria, fora da cadeia), a espera de fence da frente, o download do cache de
buffers. E a thread do jogo que lê dado da GPU e espera a operação síncrona (`GPU::Impl::OnCPURead`,
`WaitForSyncOperation`) não é contada em lugar nenhum.

**Linha nova, nível completo, depois de `Back thread waits`:** (a) `Wait(tick)` fora da trás por origem: fence
(`InnerFence::Wait`), apresentação (`vk_swapchain.cpp`), runtime do cache de buffers (`BufferCacheRuntime::Wait`),
outras; contagem e microssegundos por segundo de cada; (b) threads do jogo em `WaitForSyncOperation`, por núcleo
(e "outras threads"), contagem e microssegundos por segundo, separando a leitura (`OnCPURead`) das outras chamadas.
As linhas existentes e os seus números não mudam. A sonda só roda quando a linha é impressa (`BackStats::Probes`).
A origem chega ao cronômetro por nota da própria thread, como em 11.2, sem mudar assinatura fora das estatísticas.
Pare se a origem exigir estado lido de outra thread.

**O que decide:** se a espera é quase toda da apresentação, a pista cai; se é fence ou leitura do jogo, o item seguinte
é cortar idas e voltas (14).

### 13.1 Relato: GW (codador, 2026-11-15; `4073a3a1..35cdf38a`)

```text
Item: GW (13). Commits: `4073a3a1..35cdf38a` (3 commits, o puro, a origem do `Wait(tick)`, as esperas de sync). Relato: `draw-path-plan.md` 13.1.
Harnesses: frame-stats-harness: 136 casos / 6.523 asserções (base 122 / 6.359), -O2, TSan e ASan+UBSan, 4 casos novos (`[gpu-wait-origins]`);
  back-stats-harness: 23 casos / 759 asserções (-O2 e ASan, 3 ordens; 1 falha, a da base `PrepareCounter ... outside the level (basic)`; base 19 / 667),
  3 casos novos. command-list-harness: não compila na base; `gpu_split.cpp` está nele, `gpu.cpp` e os `vk_*` não.
Mutações: 29 de 29 derrubadas por asserção (15 em `gpu_wait_origins.h`, 10 nos timers de `back_thread_stats.h`, 4 na linha); controles sem mutação:
  0 de 4 (frame-stats), 0 de 23 (back-stats, sem o caso `perf-report` da base).
msvc-check (`origin/dev`): 16 file(s): 15 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (lote inteiro, com MD-0; not checked: `vk_swapchain.cpp`, falta `vulkan/vk_enum_string_helper.h`).
Não compilou na nuvem: `gpu.cpp` (o `msvc-check` o analisou), `vk_swapchain.cpp` (não analisado).
Só o Windows confirma: a linha no nível completo; as quatro origens somam `Wait(tick) on other threads` (dentro do ruído de uma janela); a apresentação
  aparece como `presentation`, não como `other`.
Custo esperado (linha desligada): em `Scheduler::Wait` (tick > 0) um teste de bit e a leitura de `is_draw_thread`, mais um teste de bit na entrada e outro na
  saída de cada escopo de origem; em `WaitForSyncOperation` um teste de bit e duas leituras de variável da thread. Nada por draw, report ou dispatch.
  Ligada: dois carimbos por espera. Nada medido no jogo.
Lacunas locais decididas: grupo `held` (o `NoteGuestCore` já liga por ele; `perf` faria o nível básico pagar); escopos em `InnerFence::Wait`,
  `BufferCacheRuntime::Wait` e `Swapchain::AcquireNextImage`; a leitura é o `SyncReadScope` em volta do `WaitForSyncOperation` de `OnCPURead`; as outras
  chamadas de `Scheduler::Wait` (descritores, `multi_range_buffer`, `Finish`) caem em `other`.
Parei por: fim da entrega.
```

- **Texto exato** (nível completo, grupo `held`, logo depois de `Back thread waits`): `GPU waits off the back thread by origin (GW, draw-path-plan 13): Wait(tick) on other threads: fence (InnerFence::Wait) {:.1f}/s {:.0f} us/s, presentation (vk_swapchain.cpp) {..}, buffer cache runtime (BufferCacheRuntime::Wait) {..}, other {..}; guest threads in WaitForSyncOperation (OnCPURead | other callers), by guest core: core 0 {:.1f}/s {:.0f} us/s | {:.1f}/s {:.0f} us/s; core 1 ...; core 3 ...; other threads ...`
- **Limite declarado:** o núcleo das esperas de sync é o último anotado por `NoteGuestCore`; uma thread que nunca anotou (`WaitForIdle`, `WaitForComposite`, threads do host) cai em `other threads`. Nada contradisse 13; a origem não exigiu estado de outra thread.


<!-- moved from docs/draw-path-plan.md -->

### 14.2 Relato: MD-0 (codador, 2026-11-15; `4d61af56..4073a3a1`)

```text
Item: MD-0 (14.1). Commits: `4d61af56..4073a3a1` (3 commits: simulação pura, mapa método 3D -> escrita, fiação e linha). Relato: `draw-path-plan.md` 14.2.
Harnesses: frame-stats-harness: 136 casos / 6.523 asserções (base 122 / 6.359), -O2, TSan e ASan+UBSan, 10 casos novos (`[macro-read-sim]`);
  cq-harness: `fsn` 4 casos / 138 asserções (novo), -O2 e ASan, 3 ordens; os outros binários verdes e inalterados; back-stats-harness: 23 casos / 759
  asserções (1 falha, a da base; base 19 / 667), 1 caso novo da linha. command-list-harness: não compila na base; `FrontCallMultiMethod`,
  `FrontRunMacro` e `gpu_split.cpp` estão nele, então o `extract.py` ganhou um stub de `NoteSentMethod`; os erros restantes são os da base.
Mutações: 47 de 47 derrubadas por asserção (32 em `macro_read_sim.h`, 11 em `front_sim_note.h`, 4 na linha); controles sem mutação: 0 de 10, 0 de 4, 0 de 23
  (back-stats, sem o caso `perf-report` da base). Incluem ordem das razões, foto não refeita, encaminhável com palavra descoberta, colisão ignorada, draw e
  adiada trocados e `>=` no lugar de `>`.
msvc-check (`origin/dev`): 16 file(s): 15 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (lote inteiro, com GW; not checked: `vk_swapchain.cpp`).
Não compilou na nuvem: `gpu_split.cpp`, `maxwell_3d.cpp` (os dois analisados pelo `msvc-check`).
Só o Windows confirma: a linha no nível completo e `[MacroReadSim]` no log; `no snapshot` não domina por causa das 16.384 células de página; no Ocarina,
  acerto sem e com draw (14.1).
Custo esperado (linha desligada): um teste de ponteiro por `Defer`, por entrada de `Method`/`MacroWrite`/`MultiMethod`, por entrada 3D enviada, por macro e
  por leitura de memória; nenhum objeto criado. Ligada: uma inserção por palavra de upload (400 a 530 mil/s) e ~2 MB. Nada medido no jogo.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Texto exato** (nível completo, grupo `engine`, logo depois de `Front macro writes`): `Macro memory read simulation (MD-0, draw-path-plan 14.1; every read still drains): reads {}/s, {:.1f} words each; pages with a snapshot {} ({} replaced by another page); first reason that holds, per s: no snapshot {}/s, unranged writer since {}/s, compute dispatch since {}/s, table collision {}/s, noted write that is not an upload over all the words {}/s, forwardable {}/s, hit {}/s; hits by what was sent since the snapshot: draw+deferred {}/s, draw only {}/s, deferred only {}/s, neither {}/s; forwardable: draw+deferred {}/s, draw only {}/s, deferred only {}/s, neither {}/s; noted per s: upload words {}/s, reports {}/s`. No início da divisão, `[MacroReadSim] the front simulates its macro memory reads (docs/draw-path-plan.md 14.1); every read still drains`.
- **Desvios do texto de 14.1:** (1) a posição é lida **depois** do `Commit` da entrada: lida antes, um evento logo depois da foto teria a posição da foto e `>` o perderia. (2) `SwitchEngine` não basta para os outros motores: uma leitura de macro sem escrita não troca de motor de volta, e um dispatch depois dela passaria sem nota; a anotação é por entrada (`NoteOtherEngineEntry`) e `SwitchEngine` só diz a classe (`engine_registry`; motor não registrado = sem faixa). (3) as três `Defer` do fim de macro do 3D usam `DeferClassified` (o draw foi anotado ao ser enviado; `ClearNativeFailures` não toca memória); sem isso toda macro contaria uma adiada.
- **Lacunas locais:** 65.536 células de escrita mapeadas direto (chave endereço/4) e 16.384 de foto por página (a troca de página perde a foto e conta em `replaced`); leitura não alinhada = colisão (depois de escritor sem faixa e dispatch); zero palavras = acerto; cada palavra usa a foto da sua página e as razões globais, a mais antiga das páginas lidas; sem apelidos nem canais separados; a simulação existe só com macros na frente e a linha impressa (`MaybeStart`) e zera no `Stop`. Um motor 3D sem `FrontRunsMacros()` manda por `split.Method` direto e não é anotado (lacuna só com dois canais 3D, um nativo e outro não).
- **Métodos 3D classificados** (executáveis de `IsMethodExecutable`; `front_sim_note.h`, testados um a um em `[front-sim-note]`): upload de palavra: `const_buffer.buffer[0..15]` (endereço do buffer + offset antes do incremento); report: `report_semaphore.query` (16 bytes; `ProcessQueryGet` escreve 4 ou 16 por `rasterizer->Query`); escritor sem faixa: `launch_dma`, `inline_data` (`upload_state`); draw (render target, storage, streamout): tudo o que o gerenciador de draws trata (`draw.begin/end`, buffers de vértice e índice, `draw_inline_index`, `inline_index_*`, `vertex_array_instance_*`, `draw_texture.src_y0`, `topology_override`, `clear_surface`); nada em memória do jogo: `wait_for_idle`, `fragment_barrier`, `tiled_cache_barrier`, `invalidate_texture_data_cache`, `sync_info`, `render_enable.mode`, `clear_report_value`, `bind_groups`, `shadow_ram_control`, `load_mme.*`, `falcon[4]`, raiz nativa. Outros motores: compute = dispatch; o resto, e motor desconhecido, = sem faixa.
- **Tabela de `Defer` e `DeferFunction`** (`DeferFunction` só embrulha `Defer` e não tem chamador em `src/` fora de `gpu_split.cpp`; `puller.cpp` `OnBack` chama `Defer` e cada chamador de `OnBack` está abaixo). "escreve" = escreve na memória do jogo; "descarrega" = cache baixa para ela; lido no código, grau verificado salvo o marcado:

| Onde | O que a função adiada faz | Memória do jogo |
| --- | --- | --- |
| `gpu_thread.cpp` `ThreadManager::StartThread` (ocioso) | `OnGpuThreadIdle`: `FlushCoalesced` (um `SignalFence` vazio), `FlushCommands` | nada direto (hipótese: o `SignalFence` não descarrega) |
| `gpu_thread.cpp` (lista enviada) | `InvalidateGPUCache`: aplica nos caches as escritas seguradas da CPU | nada |
| `gpu_thread.cpp` (tick) | `GPU::TickWork`: vazio | nada |
| `gpu_thread.cpp` (flush de região) | `RasterizerVulkan::FlushRegion` | descarrega (texturas e buffers) |
| `gpu_thread.cpp` (invalidação) | `RasterizerVulkan::OnCacheInvalidation` | nada |
| `gpu_thread.cpp` (fim de comando) | `SignalCommand`: sinaliza o fence do comando | nada |
| `dma_pusher.cpp` `DmaPusher::DispatchCalls` (fim da lista) | `FlushCommandsBatched`, `OnCommandListEnd` (`ReleaseFences(false)`) | descarrega (fence solto roda `PopAsyncFlushes`) |
| `dma_pusher.cpp` `DmaPusher::Step` (dados de macro ou inline) | `IsMemoryDirty` na faixa | nada |
| `control/scheduler.cpp` `Scheduler::BindChannel` | `GPU::BindChannel` | nada |
| `engines/maxwell_3d.cpp` `FrontRunMacro` (falha, draw pendente) | `ConsumeSink`, `DrawDeferred`, limpa falhas | draw já anotado (`DeferClassified`) |
| `engines/maxwell_3d.cpp` `FrontRunMacro` (só escritas) | `ClearNativeFailures` | nada (`DeferClassified`) |
| `engines/kepler_compute.cpp` `FrontRunMacro` (antes e depois) | `upload_state.FlushPartial` (e `ClearNativeFailures`) | escreve (fim de um upload inline de compute) |
| `engines/puller.cpp` `Puller::ProcessFenceActionMethod` (acquire) via `OnBack` | `ReleaseFences()` | descarrega (fences) |
| `engines/puller.cpp` `ProcessFenceActionMethod` (increment) | `SignalSyncPoint(id)`: fence com o syncpoint | descarrega ao soltar o fence |
| `engines/puller.cpp` `ProcessSemaphoreTriggerMethod` (`WriteLong`), `ProcessSemaphoreRelease` | `rasterizer->Query` | escreve (semáforo de 4 ou 16 bytes) |
| `engines/puller.cpp` `CallPullerMethod` `RefCnt` | `SignalReference` | descarrega (fence) |
| `engines/puller.cpp` `CallPullerMethod` `WaitForIdle`, `MemOpB` | `WaitForIdle` (barreira de host); `InvalidateGPUCache` | nada |

- `GpuSplit::TryCommandCapture` (`dma_pusher.cpp`, diagnóstico `CmdDiag`) não passa por `Defer`: só lê.
- **Para o mecanismo:** escrevem sem faixa anotada os semáforos do puller, o `FlushPartial` do compute e todo fence solto; a divisão por chamada adiada da linha mede o peso.


<!-- moved from docs/draw-path-plan.md -->

### 11.3 Relato: protótipo de E2a (codador, 2026-11-15; `724d0e8b..21212136`)

```text
Item: E2a (11). Commits: `724d0e8b..21212136` (5 código; este relato em commit próprio). Relato: `draw-path-plan.md` 11.3.
Harnesses (todos os builds e ordens do `run.sh`; base entre parênteses):
  gpu-written-lists-harness: 42 casos / 13.012.047 asserções (base 40 / 13.004.027), -O2 e ASan, 3 ordens; os 11 casos de
    `cache_hooks.cpp` verdes (a base não compilava: ver abaixo).
  memory-tracker-harness: 36 casos / 115.067.785 asserções (base 32 / 90.298), -O2, ASan+UBSan; TSan só no caso
    `[held-mirror-tsan]`: 1 caso / 5.253 asserções, sem aviso do TSan.
  policy-harness: 72 casos puros / 1.044 asserções (base 69), -O2 e ASan, 3 ordens, mais os processos isolados.
  storage-cache-harness: 33 casos (base 32), opt e ASan, stats off/on/verify × 3 ordens: 18 execuções verdes.
  back-stats-harness: 19 casos / 667 asserções (base 18 / 643), -O2 e ASan, 3 ordens; 1 asserção falha, a da base
    (`PrepareCounter ... outside the level (basic)`). command-list-harness: não compila na base; não rodado.
Mutações: 50 novas, 50 derrubadas por asserção; controles sem mutação: 0 de 11 (gpu-written), 0 de 36 (memory-tracker, dois
  grupos), 0 de 33 (storage-cache), 0 de 74 isolados (policy), 0 de 19 (back-stats, sem o caso `perf-report` da base).
  Por harness: gpu_written_pages.h 7; policy 5 + 7 (`held_write_answer.h`); word_manager.h 8 + held_write_mirror.h 10;
  ChangeRegister real 5; RegisterGpuWrittenListPages real 3; linha do back-stats 5. As 10 mutações antigas de
  `gpu_written_lists` e `vk_pipeline_cache` continuam derrubadas (os textos dos testes mudaram); as outras ~150 do
  policy-harness não foram repetidas. A mutação "leitura do espelho em modo `lock`" é `hwa-mirror-read-in-lock-mode`.
msvc-check (`origin/dev`): 20 file(s): 20 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  `--all-lines -- vk_buffer_cache.cpp vk_rasterizer.cpp`: 2 file(s): 2 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)
  (o `origin/dev` já andou por commits só de docs; a base do trabalho é `724d0e8b...
Não compilou na nuvem: `core/memory.cpp` (o msvc-check o analisou), `video_core/gpu.cpp`, `renderer_vulkan/vk_rasterizer.cpp`
  (a consulta e o `verify`), o bloco do construtor de `buffer_cache.h` e `HeldWriteAnswerLocked`; `ChangeRegister` e
  `RegisterGpuWrittenListPages` rodam nos harnesses, extraídos.
Só o Windows confirma: `[Policy] effective` termina com `held_write_answer=lock` (padrão) e, com a chave, `=mirror`; a linha
  `[HeldWriteAnswer]` do construtor; `Held write answers` no nível completo; com `verify`, divergências perto de zero;
  `Cache locks: OnCPUWrite` cai pela parcela segurada; o movimento do FE não fica irregular.
Custo esperado (padrão `lock`): por escrita do convidado, uma leitura de `held_mirror_policy` (membro const) e a mesma
  comparação de `last_address` de antes, a consulta não é chamada; por palavra mutada do tracker, um teste de ponteiro nulo
  (`ChangeRegionState`, `ForEachModifiedRange`, `FlushCachedWrites`); em `ChangeRegister` e `RegisterGpuWrittenListPages`,
  um teste de `unique_ptr` nulo. Nenhum objeto é criado. Nada medido no jogo.
Lacunas locais decididas: ver as linhas abaixo.
Parei por: fim da entrega.
```

Linhas novas (texto exato):

- `[Policy] effective ...` termina com `, held_write_answer=lock (origin: default; compat; boundary: process)` e, com `EDEN_POLICY=held_write_answer=mirror`,
  `, held_write_answer=mirror (origin: EDEN_POLICY; experimental: experiment: a held answer comes from a lock-free page bitmap, not from the buffer cache lock; A/B against lock owed before main; boundary: process)`.
- Construtor do cache de buffers, só com `mirror` e Vulkan: `[HeldWriteAnswer] held_write_answer=mirror: a guest write whose 4 KiB pages all carry a bit of the lock-free mirror (GPU-modified, registered, not a list page) is answered held without the buffer cache lock; anything else takes the lock (docs/draw-path-plan.md 11)`.
- Nível completo, grupo `held`, depois de `Lock waits by guest core`: `Held write answers (11.3; held_write_answer=mirror): held by the mirror without the lock {:.0f}/s; verify: {:.0f} checks/s under the lock, {} disagreements in this window, {} in the process`.
- Com `verify` (até 16 por sessão): `[HeldWriteAnswer] the mirror said held at {:#x} ({} bytes) and the locked question says not (registered and GPU-modified); {} in this session`.

**Onde o espelho liga e desliga** (`word_manager.h` é o ponto único: toda mutação das palavras GPU e Untracked passa por três funções dele):

| Efeito | Onde | Quem chega lá |
| --- | --- | --- |
| liga (página não Untracked, registrada, fora de lista) | `WordManager::ChangeRegionState` (GPU, enable) | `MarkRegionAsGpuModified`: `MarkWrittenBuffer`, `DMACopy` |
| desliga | `ChangeRegionState` (GPU, disable) | `UnmarkRegionAsGpuModified` (sem chamador em `buffer_cache.h`; testado) |
| desliga | `ChangeRegionState` (CPU ou CachedCPU, enable: marca Untracked) | `MarkRegionAsCpuModified` (`WriteMemory`, o fim de um buffer), `CachedCpuWrite` |
| desliga | `WordManager::ForEachModifiedRange` (GPU, clear) | `ForEachDownloadRange` com `clear`, `ForEachDownloadRangeAndClear` |
| desliga | `WordManager::FlushCachedWrites` (os bits em cache viram Untracked) | `MemoryTracker::FlushCachedWrites` |
| desliga e tira a elegibilidade | `HeldWriteMirror::Unregistered` | `BufferCache::ChangeRegister<false>` |
| torna elegível, sem ligar bit | `HeldWriteMirror::Registered` | `ChangeRegister<true>` |
| desliga e nunca mais liga | `HeldWriteMirror::ListPages` | `BufferCache::RegisterGpuWrittenListPages` |

- **Como nenhum caminho passa ao largo:** os testes mexem em todas as funções públicas do tracker numa sequência aleatória
  (`MemoryTracker mirror: random marks ...`, 4 sementes × 6.000 passos) e conferem a cada passo, em cada página, "bit ⇒ o
  tracker diz GPU-modificada, registrada, fora de lista", e que `AllHeld` implica a resposta travada; as 8 mutações de
  `word_manager.h` (uma por ponto da tabela) e as 10 de `held_write_mirror.h` são derrubadas. Não ligar o espelho ao limpar
  no download, ao tirar o registro e numa página de lista, exigir só a primeira página e ler o espelho em modo `lock`: derrubadas.
- **Desvio de 11 (item 2):** a resposta do tracker é o bit GPU **com o bit Untracked tirado** (`IsRegionModified(GPU)` faz
  `mask &= ~untracked`); o bit GPU não é só ligado por `MarkRegionAsGpuModified` e limpo pelas três funções: um
  `MarkRegionAsCpuModified` (por exemplo `WriteMemory` depois de `IsRegionGpuModified`) ou um `CachedCpuWrite` esconde o bit GPU
  sem limpá-lo, e a resposta passa a "não". O espelho segue a resposta, não o bit: desliga nesses pontos (linhas 3 e 5 da
  tabela). Quando o Untracked é limpo e o bit GPU reaparece, o espelho fica desligado (não afirma nada).
- **Lacunas decididas:** três mapas de bits (`allowed`, `listed`, `held`; 1,5 MiB, criados só com `mirror` e fora do OpenGL):
  o filtro "registrada e fora de lista" é aplicado ao ligar, em palavras, no próprio espelho; uma página com bit GPU velho
  que fica registrada depois não liga (conservador). A consulta devolve três valores (`NoMirror`, `NotCovered`, `Covered`):
  num renderizador sem espelho a escrita é planejada como em `lock` (`last_address` continua). A decisão da thread do jogo é
  `PlanHeldWrite` (puro, `video_core/held_write_answer.h`), para o teste de "sem leitura em `lock`". O acerto do espelho soma
  também em `cpu_write_held` (com `Enabled()`), e a linha nova é separada de `Guest CPU writes to cached pages` (nível
  completo, não básica, mas deixada intacta). `verify` é `mode == 2` (`VerifyHeldMirror`); a trava do `verify` conta no balde
  `other_locks`. Em `memory.cpp`, `address == 0` ou `size == 0` com `mirror` vão à trava, como antes ao `OnCPUWrite`.
- **Surpresa:** `tools/gpu-written-lists-harness/cache_hooks.cpp` não compilava na base (`DownloadMemory` do substituto
  devolvia `void`, o real devolve `u64`); o conserto (o substituto devolve os bytes) está no commit do espelho no cache de
  buffers, porque `RegisterGpuWrittenListPages` é extraído por esse harness.
- **Não provado:** o TSan não tem mutação que o derrube (`GpuWrittenPages` é atômico; uma versão não atômica não foi
  construída); `CACHING_PAGESIZE` de 4 KiB (`YUZU_LEGACY`) não foi exercitado; a corrida do item 4 (a trás limpa o bit entre
  a leitura e o `Collect`) só o `verify` no Windows vê. `docs/code-index.md` estava a 43 bytes do teto: as linhas novas
  couberam encurtando a prosa de quatro entradas vizinhas (`binding_memo.h`, `compute_storage_mask.h`, `table_entry.h`,
  `gpu_written_registry.h`), sem tirar caminho.


<!-- moved from docs/draw-path-plan.md -->

### 14.3 Relato: protótipo de MD (codador, 2026-11-15; `d2be8b21..d3568e4e`)

```text
Item: MD, protótipo (14). Commits: `d2be8b21..6219f20a` (7 commits: política, Tracker, núcleo puro, notas da frente, caminho de leitura, linha, stubs do command-list-harness). Relato: `draw-path-plan.md` 14.3.
Harnesses: frame-stats-harness: 160 casos / 137.686 asserções (base 136 / 6.523), -O2, TSan e ASan+UBSan, 24 casos novos (`[macro-read-md]`); cq-harness: `fsn` 8 casos / 459 asserções (base 4 / 138), -O2 e ASan, 3 ordens;
  policy-harness: 73 casos / 1.082 asserções (base 72), -O2 e ASan, 3 ordens, mais os cenários isolados; back-stats-harness: 24 casos / 788 asserções (1 falha, a da base; base 23 / 759), -O2 e ASan, 3 ordens.
Mutações: 139 de 139 derrubadas por asserção (política 5, `macro_read_sim.h` 33 das quais 1 nova, `macro_read_md.h` 54 e Tracker pelo teste novo 23, `front_sim_note.h` 19 das quais 8 novas, linha 5); controles sem mutação: 0 de 24 (md), 0 de 10 (sim), 0 de 8 (fsn), 0 de 73 (policy), 0 de 24 (back-stats, sem o caso `perf-report` da base).
  Cobrem: ordem das razões, encaminhar com palavra descoberta, encaminhar o upload mais velho, geração ignorada, espera de host ignorada, escritor sem faixa e dispatch sem derrubar, semáforo sem nota, foto refeita no acerto do `verify`, `>=`, candidato tomado depois do dreno, `drain` tocando o mecanismo.
msvc-check (`origin/dev`): 17 file(s): 17 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)
Não compilou na nuvem: `gpu_split.cpp`, `maxwell_3d.cpp`, `kepler_compute.cpp`, `puller.cpp`, `dma_pusher.cpp` (os cinco só pelo `msvc-check`); `back_thread_stats.cpp` compila no back-stats-harness.
Só o Windows confirma: o anúncio e a linha; `verify` com zero diferenças e a taxa de acerto no Ocarina; que `FlushRegion` das páginas inteiras depois do dreno é seguro na frente; que os pontos de nota abaixo cobrem tudo o que escreve (o teste é um modelo, não o jogo).
Custo esperado (padrão `drain`): nenhum objeto; um teste de bool por entrada 3D (`FrontNotes`, no lugar do teste do ponteiro da simulação) e por entrada de outro motor; um teste de ponteiro em `NoteListCut`, no `WaitForIdle` do puller, nos dois semáforos do puller (`GpuSplit::Get()` e `MacroMd()`), nos dois `FlushPartial` do compute e em cada entrada 3D que o `DmaPusher` manda direto; por leitura de macro, uma estrutura de três ponteiros na pilha e um teste de nulo. Nada medido no jogo.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- **Textos exatos.** Início da divisão (só com `verify` ou `snapshot`): `[MacroMemoryReads] macro_memory_reads={snapshot|verify}: the front answers its macro memory reads {without the drain when nothing sent since the last drained read can have changed the words|as snapshot would but still drains and returns the drained words, counting the differences} (docs/draw-path-plan.md 14.3); statistics line {on|off}`. Diferença do `verify` (aviso, `LogBudget{8}`: 8 primeiras, depois potências de 2): `[MacroMemoryReads] verify difference: the macro read at GPU address {:#x} word {}: snapshot would have returned {:#010x}, the drained read returned {:#010x}; {} in this session`. Linha (nível completo, grupo `engine`, logo depois da de MD-0, só com mecanismo): `Macro memory reads (MD, draw-path-plan 14.3; macro_memory_reads={mode}): reads {}/s, {:.1f} words each; answered without the drain: hits {}/s, forwards {}/s; drained: misses {}/s (no snapshot {}/s, map generation {}/s, unranged writer or host wait since {}/s, compute dispatch since {}/s, table collision {}/s, noted write that is not an upload over all the words {}/s), not translatable, unaligned or empty {}/s; noted per s: upload words {}/s, other ranged writes {}/s, unranged {}/s; snapshot pages {} ({} replaced by another page)` e, só no `verify`, `; verify: checks {}/s, reads with different words {} in the window and {} in the process`. `[Policy] effective` ganha `macro_memory_reads=drain (origin: default; compat; boundary: process)` por último; `verify` e `snapshot` saem `experimental`. Com `drain` nenhuma linha muda nem aparece.
- **Pontos que anotam** (`position` lida depois do `Commit`; todos pelo `Mechanism`): upload de palavra (valor, endereço antes do incremento) e report 16 bytes, `Maxwell3D::FrontWrite` e `Maxwell3D::FrontCallMultiMethod` via `Maxwell3D::NoteFrontEntry` e `FrontSimNote::NoteSent`; semáforo 4 bytes (`IsAFence`) ou 16 (`HasTimeout`), `Puller::ProcessSemaphoreTriggerMethod` (WriteLong) e 4 bytes `Puller::ProcessSemaphoreRelease` (`puller.cpp`, `NoteSemaphoreWrite`).
- **Pontos que derrubam todas as fotos:** `launch_dma` e `inline_data` (`NoteSent`); `GpuSplit::NoteOtherEngineEntry`, chamado por `Method`, `MacroWrite` e `MultiMethod` (compute: dispatch; outro motor ou desconhecido: sem faixa); `KeplerCompute::FrontRunMacro` (os dois `FlushPartial`, por `GpuSplit::DeferUnranged`); `DmaPusher::CallMethod` e `CallMultiMethod` (entrada direta a um 3D que não roda macros na frente, `GpuSplit::NoteUnnoted3DEntry`); escrita ou página que não traduz e upload não alinhado (`Mechanism::NoteUpload`, `NoteWrite`); mapeamento (`Reason::Generation`, na leitura). Esperas de host, que derrubam as fotos tiradas antes delas (`Tracker::NoteHostWait`): `wait_for_idle` do 3D (`NoteSent`), `BufferMethods::WaitForIdle` (`Puller::CallPullerMethod`) e `GpuSplit::NoteListCut`.
- **Desvios e lacunas decididas:** (1) a espera de host não tem posição que a distinga de uma foto tirada na mesma posição, então conta por época (`host_epoch`, cada foto guarda a sua); posição `>` fica para entradas. (2) A chave de geração leva o id do gerenciador de memória nos bits altos (`MemoryTranslate::Generation`): uma foto de um canal não vale para a leitura de outro. (3) Entrada direta a um 3D que não roda macros na frente (lacuna de MD-0, 14.2) passou a ser sem faixa no `DmaPusher`. (4) Tabela de fotos de 16.384 células mapeadas direto: a troca de página substitui (a antiga fica sem foto) e conta em `replaced`; escritas 65.536 células. (5) A foto da falta usa a posição de `CommandCapturePosition()` depois do dreno e a geração lida antes de traduzir. (6) O `Readable` do ambiente repete `ReadMacroMemory` (alinhado e `IsFullyMappedRange`), então leitura vazia, não alinhada ou não mapeada vai ao caminho de hoje sem decisão (`untranslated`). (7) A simulação MD-0 continua como estava e, com `snapshot`, seu texto "every read still drains" deixa de ser verdade; os números dela seguem sendo a classificação da sequência. (8) `Reason::Generation` ficou no fim do enum para a linha de MD-0 não mudar de coluna. (9) O `command-list-harness` não compila na base: os stubs novos (memory manager e `NoteFrontEntry`) não foram exercitados.
- **Surpresas:** o `verify` conta uma diferença por leitura (a primeira palavra); numa leitura que cruza páginas a foto vale por página, com a razão global da mais antiga. O oráculo aleatório passou a ser sensível a remapeamento só depois de o modelo aplicar as escritas pendentes pelo mapa do momento do dreno, como a trás.
- **Correção de 2026-11-16:** `GpuSplit::NoteEngineSwitch` classifica pelo `BackStats::engine_registry`, que `DmaPusher::NoteBoundEngine` só enchia com a linha completa de `engine`: sem estatística todo motor era `Unknown`, toda entrada um escritor sem faixa e toda foto caía (Ocarina a 5 FPS com `snapshot`).
  Agora o bind enche o registro também com a política diferente de `drain` (`DrawPathStats::NoteBoundEngine`, teste puro em `draw_path_stats.cpp`, derrubado por mutação). Com `drain` e sem estatística nada roda a mais.
  Conferido: o `verify`/`snapshot` e a E2a (`held_write_answer=mirror`) não leem mais nada que só exista sob `BackStats::Enabled()`/`Probes` (`MacroWriteScope` e os contadores são só estatística).


<!-- moved from docs/draw-path-plan.md -->

### 14.5 Relato: 14.4 e 16.1 (codador, 2026-11-16; `0d049108..37343c62`)

- **Desvio:** o modo é `draws-dispatches`, não `draws+dispatches`: o validador do registro (`Token`, `common/policy.h`) só aceita `[a-z0-9_-]` em nome de modo; abrir o `+` mudaria a máquina L4.
- **Texto que mudou:** a coluna de `Reason::Generation` na linha de MD ficou `other address space` (era `map generation`); ordem das colunas igual. Aviso novo, só com modo != `off`: `[DiagSkip] diag_skip={mode}: {what}; the image is wrong on purpose and sample queries return zero (docs/draw-path-plan.md 16.1)`, `what` = `the draw calls are not recorded (everything else of each draw is prepared)` | `Draw and DrawIndirect return at entry` | `Draw, DrawIndirect and DispatchCompute return at entry`.
- **Surpresa (14.4):** o oráculo aleatório com remapeamentos passa só se o remapeamento ocorre sem entrada em voo (`pending` vazio). Com entrada em voo a hipótese declarada aparece: caso novo fixa a diferença (a escrita nota o mapa de quando foi mandada, a trás escreve pelo mapa de quando roda); o `verify` é o que a pegaria no jogo.
- **Memo:** `Generation()` da chave do memo mantém o id do gerenciador nos bits altos (o memo é compartilhado entre canais); `AddressSpace()` (só o id) é a chave das fotos.
- **16.1, lacunas decididas:** `draw-calls` também não grava o lançamento de malha (`DrawMeshTasksEXT`); `submitted` e `note_outcome(DrawRecorded)` seguem como estão (a saída conta o draw como gravado). `Draw`/`DrawIndirect`/`DispatchCompute` saltados chamam `NoteDiagSkipped`: `MaybeReport` e a contagem de draws (sem eles o relatório de estatísticas nunca sairia) e `gpu.TickWork()`. `Clear` e `DrawTexture` não são saltados.
- **Padrão `snapshot`:** com a divisão desligada (`EDEN_GPU_SPLIT` != 2, OpenGL, backend nulo) `MaybeStart` não inicia (`gpu_split.cpp` `MaybeStart`) e nenhum mecanismo é criado; a única coisa nova é `NoteBoundEngine` (`dma_pusher.cpp`) encher o registro de motores (64 posições, uma escrita por bind, sem log).
- **Não compilou na nuvem:** `vk_rasterizer.cpp`, `vk_rasterizer.h` (o `msvc-check` o marcou `checked`, sem achado).

## 15. Rodada de 2026-11-15 no Windows (planejador; `dev` `17798409`; `logs/2026-11-15-desempenho-1779840/`)

Grau: medido, uma partida por braço. As com estatísticas no nível completo valem pelos contadores, não pelo FPS; o FPS
sem estatísticas vem de capturas de tela do usuário no mesmo ponto (três guardadas; a de `fe-play` não foi guardada).

**E2a (FE, praça).** Sem estatísticas, mesmo build e mesmo ponto: `base` (nível 1) 24 FPS (41,8 ms), `fe-play` 26
(39,1 ms), `fe-play-mirror` 29 (35,1 ms; mínimo de 33,3 ms, o teto de 30 do jogo): **~4 ms por quadro, ~10%**. Com o
nível completo: travas de `OnCPUWrite` 146 mil → 57,6 mil/s; espera do núcleo 0 217 → 132 ms/s (a base confirma a
hipótese de 11: ~10 ms por quadro do núcleo principal na trava); frente esperando o jogo 170 → 101 ms/s; trás ocupada
82,9 → 89,4%. `verify`: 9 divergências no processo contra ~800 mil conferências/s, escritas de 4 ou 8 bytes em
endereços distintos ao longo de 30 s (a corrida do item 4 de 11; hipótese sustentada, não prova). Sobra a resposta
"escrita" (25 mil/s, duas travas cada). **Decisão:** `held_write_answer=mirror` vira o padrão no `dev` (faz o FE
encostar na meta; `AGENTS.md` 4), com `lock` selecionável e o A/B formal, mais Ocarina e Bananza com `mirror`,
devidos antes do `main`. **O que derrubaria:** movimento irregular no FE (o usuário ainda não confirmou andando),
defeito de imagem em outro jogo, divergência do `verify` que não seja a corrida.

**MD (Ocarina, sacada, `cut`).** `verify`: 21,1 mil leituras/s, **91% respondidas sem dreno, 0 palavras diferentes**.
`snapshot` com estatísticas: drenos de `macro memory` 21,1 mil → 2,0 mil/s, FPS igual (~19): a frente passa a ser o
limite com o nível completo (58% ocupada). Faltas que sobram: geração do mapeamento 1,4 mil/s, escritor sem faixa ou
espera de host 0,3 mil/s. **Defeito achado:** sem estatísticas o `snapshot` rodava a 5 FPS, porque a classe do motor
vinha de uma tabela só preenchida com as estatísticas; corrigido em `27f37e06` (falhou para o lado lento, não para o
errado). O FPS sem estatísticas com `snapshot` ainda não foi medido.

**GW.** A espera de `Wait(tick)` fora da trás é de fence, não de apresentação (1 µs/s): FE 106/s, 180 ms/s (8,3 ms por
quadro); Ocarina fence 155/s, 157 ms/s, mais "outras" 158/s, 57 ms/s. Nenhuma thread do jogo espera operação síncrona
de leitura. **Retirada:** a conta de 13 de que "a maior parte parece ser a apresentação" caiu com esta medida.

**UM-0.** Resultado em `unified-memory-plan.md` 4.

**Próximos:** (1) padrão `mirror`; (2) Ocarina sem estatísticas com `snapshot`; (3) por que a geração do mapeamento
muda 1,4 mil vezes/s no Ocarina; (4) o que são os fences que a frente espera no FE; (5) UM-1.


<!-- moved from docs/draw-path-plan.md -->

## 16. Meta: Ocarina a 60 FPS (planejador, 2026-11-16; direção do usuário: "é pra quebrar as regras", "sem medo")

Um quadro de 60 FPS tem 16,6 ms. Na sacada com `cut` o quadro tem 50 ms e ~3.170 draws. O que cada thread gasta hoje
por quadro, sem estatísticas (perfil `132327`, 7.5; medido, um perfil), e o que precisa gastar:

| Parede | Hoje, por quadro | Para 16,6 ms | O que derruba |
| --- | --- | --- | --- |
| P1: frente e trás se alternam | a frente trabalha ~12,6 ms quase toda fora de sobreposição | as duas em paralelo | MD (14): 91% das leituras já sem dreno em `verify`; falta a geração do mapeamento por página |
| P2: trabalho da trás | ~32 ms, ~10 µs por draw tudo somado | ≤ ~14 ms: ~4,4 µs por draw, ou o mesmo trabalho em vários gravadores | (a) UM tira cópia, rastreio e invalidação dos buffers (~23% da trás); (b) draw como pacote imutável com estado resolvido por chave e sets guardados: a trás deixa de reexecutar ~45 escritas de registrador e de re-resolver bindings por draw; (c) gravação dos comandos do Vulkan em paralelo por trechos, que só é possível depois de (b) |
| P3: a frente espera fences | ~8 ms | perto de zero | com UM o dado da GPU já está na memória do jogo: some o download; sobra esperar a placa, uma vez por quadro |
| P4: a thread principal do jogo | 46 ms de CPU, dos quais ≥ 11 ms lendo o relógio e memória pelo caminho lento; quanto do resto é espera em laço não se sabe | ≤ 16 ms | medir o teto com a trás de graça (16.1); leitura lenta some com UM |

Ordem de ataque: P1 (pronto para ligar) → medir os tetos (16.1) → UM (P2a, P3, parte de P4) → pacote de draw (P2b) →
gravação em paralelo (P2c). Cada passo entra no `dev` ligado por padrão assim que a conferência dele der zero
diferença num jogo; revisão em lote no fim; o que quebrar volta por política.

### 16.1 Medir os tetos antes de cavar (classe localizada, só diagnóstico, desligado por padrão)

Política `diag_skip = off | draw-calls | draws | draws-dispatches`, lida uma vez pelo rasterizador do Vulkan:
- `draw-calls`: `RasterizerVulkan::PrepareDraw` faz tudo (pipeline, bindings, descriptors) e só não grava a chamada
  de draw. Tira o custo do driver e da placa por draw; o que sobra na trás é preparo nosso.
- `draws`: `RasterizerVulkan::Draw` e `DrawIndirect` voltam na entrada. A trás ainda processa registradores,
  uniformes, macros, clears e apresentações. O FPS é o teto de qualquer corte no draw; o resto do quadro é frente,
  jogo e esperas.
- `draws-dispatches`: também `DispatchCompute`.

**Interferência declarada:** imagem errada de propósito; queries de amostras dão zero (o jogo pode esconder ou
mostrar mais objetos e mudar a carga); nada que um draw ou dispatch escreve chega à memória. Só serve para ler FPS e
a repartição do quadro. Uma linha de aviso no início dizendo o modo; `off` não muda nem acrescenta linha.

## 17. O perfil do Ocarina relido para os 60 (planejador, 2026-11-16; perfil `132327` de `logs/2026-11-15-perfis-dbbc07c/`, sem estatísticas, 20,7 s, uma partida; levantamento por subagente, conferido por amostragem)

Por quadro de 50 ms (medido; 1 amostra = 1 ms de CPU):

| Thread | ms/quadro | O que é |
| --- | --- | --- |
| jogo, núcleo 0 | 46,7 | código do jogo 30,0; leitura de relógio (`GetCNTPCT`, callback do JIT a cada leitura) 6,7; leitura de memória pelo caminho lento (`Read32` → `HandleRasterizerDownload`) 5,8; SVCs 2,1 (só `SignalToAddress` e `WaitForAddress`) |
| jogo, núcleos 4 e 5 | 39,5 e 38,6 | 88% código do jogo, quase sem callbacks |
| trás | 38,6 | ociosa em laço 6,6; `PrepareDraw` 16,1 (5,3 µs por draw; `ConfigureImpl` 12,4); compute 5,6 (uploads inline 2,7; dispatch 2,3); escritas de registrador e despacho do anel ~3,2; clear 1,1; reports 1,1 |
| frente | 28,2 | girando em `Drain` 15,4 (58% leitura de macro, 32% semáforo do puller); trabalho próprio 12,7 |
| worker do Vulkan | 11,7 | ≥ 61% dentro do driver; barreiras > 20% |
| `TurboMode` | 8,2 | `force_max_clock` ligado: 94% dentro do driver |
| 3 threads `bsdsocket` | 13,5 (soma) | só tráfego de acordar e dormir do kernel emulado, sem rede |

**O que isso diz:**
- **P4 (o jogo) segue em aberto, com um indício de espera em laço:** 27% do núcleo 0 são duas operações de laço de
  espera (ler o contador, ler uma palavra de página que a GPU escreve). O perfil não separa; `diag_skip=draws` decide.
- **A trás não tem um ponto quente:** metade do tempo próprio está em nós abaixo de 0,5%. Cortes locais somam, no
  máximo, ~10 ms dos 32: descritores por taxa de mudança, uniforme sem cópia (UM), `FlushCaching`, memo de handles,
  alocações de heap, uploads inline, pista rápida de registrador. Isso leva a ~45 FPS (hipótese), não a 60.
- **Para os 60 a trás precisa virar duas etapas** (estado e pacote de draw numa thread; resolução de recursos e
  gravação noutra), ou o draw precisa de um caminho de diferença (mesmo pipeline do draw anterior em 72,9% dos draws;
  texturas iguais em 75 a 85%, storage em 85 a 98%; só o uniforme muda sempre).
- **A máquina está no limite de núcleos:** 6,1 núcleos ocupados em 8 físicos, com três threads de jogo acima de 77%.

**Rota:** MD (feito; ~30 FPS esperados) → cortes locais na trás e UM (~45) → caminho de diferença do draw e a trás em
duas etapas (60). Candidatos baratos fora da GPU, se `diag_skip` mostrar o jogo como limite: `CNTPCT` emitido em
linha pelo JIT (hoje é callback mesmo com `wall_clock_cntpct`, `arm_dynarmic_64.cpp`), `TurboMode`, as threads
`bsdsocket`.

## 18. O draw passo a passo e os cortes locais 1 (planejador, 2026-11-16; mapa por subagente sobre a ponta do `dev`, conferido por amostragem; desenho fechado dos itens de 18.2)

### 18.1 O que o mapa mostrou (verificado no código, salvo indicação)

- Um draw na trás: `FlushCaching` → chave e busca do pipeline → duas travas → `ConfigureImpl` (storage, handles,
  views, buffers, uniformes, descritores, render targets) → um registro para o worker → estados dinâmicos → queries
  → a chamada de draw. Spans da partida `210106` (com estatísticas, que inflam `stage buffers` e `post configure`
  com o próprio hash): handles 8,1%, stage buffers 8,0%, post configure 5,1%, buffers 4,6%, resolve 3,2%,
  flush caching 3,1%, push images 2,8%, pipeline 1,4% do tempo de parede.
- **Roda todo draw, sem portão:** `FixedPipelineState::Refresh` (~40 registradores) e a comparação da chave inteira;
  `BindHostIndexBuffer` (toque, sincronização e um registro ao worker); o laço de `BindHostVertexBuffers`;
  `UpdateRenderTargets` preparando 8 cores e a profundidade; a releitura das tabelas de textura em buffer inteiras;
  `views.resize` zerando; no worker, as constantes de reescala e **todos** os descritores por push (90% dos draws
  do Ocarina vão pelo caminho de push; um set só, sem offsets dinâmicos).
- **Reuso que já existe e o que rende:** bancos de views e samplers (replay por imagem), memo de storage nativo
  (1,90 acertos por draw), memo de uniforme (0,50 acertos e 3,30 faltas: o endereço muda); `descriptor_cache` não
  age no Ocarina; `sets kept 0/s`.
- **O que um atalho não pode perder:** sincronização de buffer (a CPU do jogo escreve entre draws), marcas de
  escrita da GPU, `RefreshContents` de imagem, `MarkModification` dos alvos, queries. Toque de LRU basta por quadro.

### 18.2 Cortes locais 1 (classe localizada, cada um em commit próprio; política `draw_shortcuts = on | off`, padrão `on`)

Com as estatísticas completas ligadas, cada atalho também faz o caminho antigo e conta a diferença (linha
`Draw shortcuts`): partida de jogo roda rápido, partida de medida se confere. Diferença diferente de zero é defeito.

1. **Chave do pipeline só quando muda:** flag suja própria, ligada por todo registrador que `Refresh` e a montagem
   da chave leem; entradas que não são registrador (topologia do draw e o que mais a chave ler de `draw_state`)
   comparadas por valor. Limpa, com `Dirty::Shaders` limpa: o pipeline é o do draw anterior.
2. **Bind de índice só quando muda** (buffer, offset, tipo), com o estado zerado quando o command buffer troca.
   A sincronização e o toque continuam por draw.
3. **`views` sem zerar** o que vai ser escrito em seguida, se o código provar que todo elemento é escrito.
4. **Constantes de reescala só quando mudam** no worker, com o mesmo cuidado da troca de command buffer e de layout.
5. **Contador ID-0 (só estatística):** dos lotes de `InnerInvalidation`, quantos não mudam nada em nenhum cache
   (nenhuma imagem na faixa, páginas de buffer já marcadas como modificadas pela CPU e não pela GPU, nenhum shader,
   nenhuma query), separando lotes de `FlushCaching` e de upload inline. Decide o item ID de 18.3.

**O que não muda:** o que cada draw desenha; sincronização, marcas e queries por draw. **Derrubaria:** diferença na
linha `Draw shortcuts`; imagem diferente com `on` e igual com `off`.

### 18.3 Na fila, depois das medidas do Windows

| Item | Ideia | Teto por quadro (hipótese) |
| --- | --- | --- |
| ID | invalidação que não acha nada não pega as duas travas: mapa de interesse por página na frente dos caches | ~3,5 ms (`FlushCaching` 1,7; uploads inline ~1,8) |
| UM-2 | uniforme ligado direto da memória do jogo | ~2,4 ms, mais parte de ID |
| DS | descritores por taxa de mudança: uniformes num set com offset dinâmico, texturas e storage em sets guardados por chave (generaliza DT, 12) | trás ~1,5 ms; worker ~2,5 ms |
| RT | `UpdateRenderTargets` sem repreparar alvos iguais quando nada mais foi modificado | ~0,7 ms |
| P2 | metade de texturas e metade de buffers do draw em paralelo (uma thread auxiliar por draw); pede desenho de contrato: o scheduler não aceita registro de duas threads | ~6 ms |

### 18.4 Relato: cortes locais 1 (codador, 2026-11-16; `2d2c5df8..HEAD`)

```text
Item: 18.2 itens 1, 2, 4 e 5; item 3 não feito. Commits: `49b36f7a`, `284ec803`, `79ec1ed1`, `b61d8ece`, `a36f72b9`, `ad366d99` + este (docs).
Harnesses: frame-stats 194 casos/140.321 asserções (O2, TSan, ASan); policy-harness 78 casos, todas as seleções; pipeline-key 2 casos/3.753 (O2, ASan); memory-tracker 37 casos (+1); back-stats 24 casos, 1 falha de base (PrepareCounter).
Mutações: 28 (draw-shortcuts) + 5 (policy) + 11 (pipeline-key) + 2 (memory-tracker) derrubadas, controles 0.
msvc-check: 28 arquivos, 0 achados.
Não compilou na nuvem: vk_pipeline_cache.cpp, vk_rasterizer.cpp, vk_graphics_pipeline.cpp, vk_buffer_cache.cpp, vk_scheduler.cpp, buffer_cache.h e texture_cache.h (templates), back_thread_stats.cpp, shader_cache.cpp (só o msvc-check).
Só o Windows confirma: zero em `differed` na linha `Draw shortcuts` com `EDEN_BACK_THREAD_STATS=3` (ou `descriptors`), imagem igual com `draw_shortcuts=off`, o custo (A/B devido).
Custo esperado: caminho por draw tocado em todos os jogos: `CurrentGraphicsPipeline` (menos), `BindIndexBuffer` e `ConfigureDraw` (menos); a terceira tabela suja custa uma carga e uma escrita por escrita de registrador; medida falta.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega; item 3 por falta de prova.
```

- Linhas (grupo `descriptors` e `held`, nível completo): `Draw shortcuts (draw-path-plan 18.2): pipeline key {n}/s taken, {d} differed; index bind {n}/s taken, {d} differed; rescaling push {n}/s taken, {d} differed (a difference is a defect: the old result was used)` e `Quiet invalidations (ID-0): flush caching batches {n}/s, quiet {p}%; first cache with something: image {n}/s, buffer armed {n}/s, buffer GPU-modified {n}/s, shader {n}/s, query {n}/s; inline upload invalidations {n}/s, quiet {p}%; first cache with something: (as before)`. Erros: `[DrawShortcuts] pipeline key|index bind|rescaling push: ...` (8 primeiros, depois potências de dois).
- Item 1: lista de registradores em `pipeline_key_registers.h` (derivada de `FixedPipelineState::Refresh` linha a linha, com as estruturas inteiras e os três subblocos; os flags `VertexInput`, `ViewportSwizzles`, `Blending` não são usados pelo atalho). Terceira tabela suja (`Maxwell3D::DirtyState::Tables` 2 para 3), flag `Vulkan::Dirty::PipelineKey`; `InvalidateState` (troca de canal) marca tudo. Comparados por valor: topologia do draw, `engine_state`, `Settings::values.use_squashed_iterated_blend`, o motor 3D (endereço), os 6 hashes de `RefreshStages`, e `key_reusable` (cai quando o draw volta sem pipeline). `DynamicFeatures` só muda no construtor.
- Itens 2 e 4: a decisão é da thread que grava, em `Scheduler::State` (zerado em `InvalidateState`, que cada submissão e cada `blit_image` chamam); o worker só lê um bool capturado. Desvio do texto "no worker": não há estado compartilhado. Binds de índice fora do caminho (quad, nulo) esquecem o estado. A auto-checagem mantém uma sombra só do worker (`WorkerShadow`, zerada em `AllocateWorkerCommandBuffer`); não vê pushes de `blit_image` (cobertos por `InvalidateState`).
- Item 5: imagem "algo" = imagem na faixa ainda sem `CpuModified`; buffer = registrado e (GPU escreveu | página não CPU-modificada e não untracked | bit CachedCPU); shader = entrada nas páginas (rejeições não consultadas); query = query no cache. Upload inline só com `EDEN_INLINE_DEFER` fora. Consultas novas: `WordManager::IsCpuWriteQuiet`, `BufferCache::ClassifyWrite`, `TextureCache::WriteMemoryWouldMark`, `ShaderCache::AnyEntryOnPages`, `QueryCacheBase::AnyQueryIn`.
- Item 3 (não feito): `vk_graphics_pipeline.cpp` `views.clear(); views.resize(num_image_elements)` (~524) zera, e `add_compact_block` soma `view_count += count` sem escrever os elementos (~946; `compact_texture_table.h` "left as they were"): os intervalos de blocos compactos sem expansão só são definidos pelo zero; sem prova de que nenhum leitor os vê, e sem alocador de inicialização por omissão o `resize` zera de qualquer forma.
- Novo `tools/pipeline-key-harness` (o teste inclui `maxwell_3d.h`, que pede fmt 10; o policy-harness usa o fmt do sistema). Trechos de `code-index.md` encurtados para caber no teto: linhas de `dispatch.h`, `translation_revision.h`, `degradation.h`, `operands.h`, `native_shader_captured.cpp`, `host_shader_caps.h`, `scratch_collision.h`, `pipeline_cache_owner.h` e duas de ferramentas do `native-lowering-diff`.
- `windows-pending.md` não recebeu a linha desta rodada: o doc está no teto (32 KiB); o que a rodada precisa mostrar está no bloco acima.


<!-- moved from docs/draw-path-plan.md -->

### 20.3 Ordem

1. Medidas do piso: três partidas com nível 1 (normal, `diag_skip=draws`, `=draws-dispatches`), o teste de RF, uso
   da placa e FPS com resolução menor.
2. Pelo que o piso mostrar: jogo (RF, relógio já entregue, SVCs), frente, ou trás sem draw (ID).
3. P3, as ~11 esperas síncronas da placa por quadro: precisa saber o que cada uma entrega (linha
   `Acquire fence waits`: 11,6 MB/s de downloads de buffer) antes de desenhar.

<!-- moved from docs/draw-path-plan.md -->

## 19. Rodada dos tetos (planejador, 2026-11-16; `dev` `8ed8b124`; `logs/2026-11-16-tetos-8ed8b12/`; uma partida de cada, capturas do usuário, ruído de ±1 FPS)

| Ocarina, sacada, sem estatísticas | FPS | Quadro |
| --- | --- | --- |
| padrões antigos (`drain`, `lock`, atalhos desligados) | 23 | 43,1 ms |
| padrões novos | 24 | 42,4 ms |
| `diag_skip=draw-calls` e `=draws` (o mesmo nos dois, relato do usuário) | 30 | 33,3 ms |
| `diag_skip=draws-dispatches` | 35 | 27,8 ms |

FE na praça: 25 FPS (39,7 ms) nos padrões antigos, 28 (35,7 ms) nos novos; o jogo limita em 30.

Partida `055831` (nível completo, 16,8 FPS): MD responde 20,2 de 21,8 mil leituras/s sem dreno (faltas 1,6 mil/s,
1,4 mil por escritor sem faixa ou espera de host); `Draw shortcuts` 0 diferenças (chave 32,8 mil/s, índice 25,6
mil/s, reescala 37,2 mil/s de 51 mil draws/s); ID-0: 100,0% dos 60 mil lotes/s de `FlushCaching` e 98,7% das 177
mil invalidações/s de upload inline não mudam nada; esperas de GPU fora da trás 234 ms/s (fence 177, `Finish` 57);
frente esperando a trás 468 ms/s em 5,1 mil drenos/s; trás ociosa 25,8%; frente esperando o jogo 0.

**Leitura (os dois primeiros pontos e o piso caíram: ver a retirada em 21):**
- **O preparo do draw na trás não está no caminho crítico.** Tirar só a chamada de draw dá o mesmo que tirar o draw
  inteiro. **Retirada:** a parede P2 de 16 ("trabalho da trás de 32 para 14 ms") e a rota de 17 e 18.3 por cortes
  no draw (DS, RT, metades em paralelo, uniforme direto) não compram quadro nesta cena; ficam como economia de CPU.
- **A placa executando os draws custa ~9 ms do quadro** (43 → 33): o quadro espera a placa de forma síncrona,
  ~11 vezes (P3 de 16, maior do que eu tinha estimado). A causa provável é o jogo desenhar por listas que a GPU
  escreve: a frente precisa ler de volta o que o compute produziu para saber o que desenhar (hipótese).
- **Os dispatches custam ~5,5 ms** (33 → 28).
- **O piso é 27,8 ms (36 FPS) com todo o trabalho de GPU fora.** É frente, trás sem draw e jogo; a rodada não diz
  qual. Com o piso acima de 16,6 ms, **60 FPS nesta cena não saem só do caminho de GPU**.
- **MD funciona e rendeu ~1 FPS:** a espera total da frente não caiu, porque os pontos de sincronização que
  sobraram (acquire de semáforo, 1,9 mil/s) esperam o mesmo trabalho da trás.
- **UM-1:** uniforme rápido elegível em 82,3% dos bindings; o risco de H3 de 15,5% é quase todo colisão da tabela
  (4.451 páginas por quadro), então H3 segue sem resposta. Vértice 83,7%, índice 97,0%, storage nativo 1,1%.

**O que vale agora:** (1) ID, certo pelo ID-0, que também tira trava das threads do jogo; (2) saber o que compõe o
piso: partidas `diag_skip` com estatísticas no nível 1 e contadores na thread do jogo (leituras de relógio e de
memória pelo caminho lento); (3) as esperas síncronas da placa (P3).

### 19.1 Relato: `guest_counter_read` e contadores dos callbacks (codador, 2026-11-16; `98cd520f..818de049`)

```text
Item: 19 (2) e relógio do jogo. Commits: `98cd520f`, `10124605`, `a3b3880d`, `fd569cc6`, `818de049` + este (docs).
Harnesses: policy 82 casos/1.297; wall-clock 3/1.400.004; back-stats 26, 1 falha de base (PrepareCounter, igual a `3bd959db`).
Mutações: 31 derrubadas (policy 10, back-stats 16, wall-clock 5), controles 0.
msvc-check: 16 file(s): 14 checked, 0 partial, 2 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `arm_dynarmic_64.cpp`, `dynarmic_cp15.cpp`; `core_timing.cpp` (caso novo incluso) e `gpu.cpp` só no build integrado.
Só o Windows confirma: sem anomalia de tempo com `plain`; a linha com números; A/B contra `fenced`.
Custo esperado: `plain` tira os dois `lfence` (nuvem, 1 rodada: 24,3 para 13,4 ns por leitura); estatísticas ligadas: um `lock add` por callback.
Lacunas locais decididas: `CoreTiming::GetGuestClockTicks` à parte (SVC e serviços usam `GetClockTicks`); só callbacks de 64 bits; 128 bits contam 2; exclusivas contam como escrita lenta.
Parei por: fim da entrega.
```

- Linha (nível 1, grupo `perf`, depois de `Held write answers`): `Guest callbacks by core (draw-path-plan 19): core 0: counter reads {}/s, slow reads {}/s (cached pages {}/s, of them GPU-modified {}/s), slow writes {}/s, SVCs {}/s; core 1: ...; other threads: ...`. Onde: `arm_dynarmic_64.cpp` (`GetCNTPCT`, `MemoryRead*`, `MemoryWrite*`, `CallSVC`), `Memory::HandleRasterizerDownload`, `GPU::Impl::OnCPURead` (achou o que despejar). Desligado: uma carga e um desvio. "other threads" fica em 0.
- Leitura lenta com fastmem (verificado): `memory.cpp:482-488` tira `Read` e `Write` da arena de **toda** página em cache (`use_reactive_flushing`, `settings.h:596`), não só a da GPU; `memory.cpp:510`, `page_table.h:103,112` a marcam sem ponteiro; a falta vai ao callback e, com `recompile_on_fastmem_failure` (`config.h:272`, padrão), `emit_x64_memory.cpp.inc:62-76` recompila a instrução sem fastmem; ela usa a tabela de páginas (`arm_dynarmic_64.cpp:229`), acha ponteiro nulo e chama o callback sempre. Hipótese: quase todas são de página em cache sem escrita da GPU.

### 20.2 RF: leitura do jogo em página de cache (`encerrado`, 2026-11-16)

Com `use_reactive_flushing` (padrão ligado), toda página com cópia em cache da GPU perde leitura e escrita no
fastmem (`memory.cpp`, verificado), e a instrução que falha vai para o callback para sempre. **Medido (21):** com a
opção desligada o Ocarina cai de 27 para 20 FPS e a imagem estoura (o brilho lê dado velho). E as leituras lentas do
núcleo 0 são um laço de espera: 8,0 milhões por segundo, uma leitura de relógio para cada, nenhuma em página que a
GPU modificou. Torná-las baratas só faria o laço girar mais. **Retirada:** a hipótese de 19 e de `settings-audit.md`
de que desligar a opção renderia. Não há item aqui.


<!-- moved from docs/draw-path-plan.md -->

### 7.5 Revisão geral depois dos perfis (planejador, 2026-11-15; mesmas partidas e perfis de 7.4)

**A conta da cadeia (medido nas partidas com estatísticas; sem elas os valores absolutos caem, a forma não).**

| Por quadro | FE, praça (47,2 ms) | Ocarina, sacada com `cut` (54,6 ms) |
| --- | --- | --- |
| frente: trabalho próprio | 11,8 ms | 22,2 ms |
| frente esperando a trás (drenos) | 27,9 ms (40 drenos de `semaphore acquire`) | 32,4 ms (~1.450 drenos; ~1.250 de `macro memory`) |
| frente esperando o jogo | **7,4 ms** | 0 |
| trás ocupada / ociosa | 39,8 / 7,4 ms | 41,4 / 13,2 ms |

- **FE:** a trás só fica ociosa quando a frente espera o jogo. O teto de E2a é esse atraso do jogo (7,4 ms com
  estatísticas; hipótese de que a causa é a trava, a decidir pela linha por núcleo de 11.2).
- **Ocarina:** o jogo está sempre adiantado. A trás fica ociosa 13,2 ms por quadro **enquanto a frente trabalha
  sozinha**: frente e trás se alternam, e o trabalho da frente entra no quadro quase 1 para 1, como
  `perf-ledger.md` 8.5 já dizia. Sem estatísticas a frente trabalha ~12,6 ms por quadro e a trás gira ociosa ~6,6 ms.
  E2a não ajuda aqui.

**Onde a trás gasta, sem estatísticas (perfis; % das amostras da thread, soma de nós da árvore):**
- **O complexo "uniforme por comando"** no Ocarina: ~23% da trás (~17% do tempo de parede, ~8 ms por quadro). O jogo
  escreve ~7,5 palavras de uniforme por draw por comando (`cb_data`, 400 mil/s; FE 528 mil/s). Cada draw paga: as
  escritas na memória do jogo (`WriteBlockCached`), um lote de `FlushCaching` com duas travas, a cópia de ~16 KB de
  uniformes (`BindHostStageBuffers`), a sincronização dos buffers que cobrem as mesmas páginas e a troca de proteção
  de página (`HostMemory::Protect` na trás, 1,3%), mais os uploads inline (`AccelerateInlineToMemory`, 6,8%).
- **Tabelas de textura no FE:** cada draw com tabela (6,9 mil/s) liga ~2.950 elementos em ~2,9 arrays. Os descritores
  já são reaproveitados em 83% dos arrays, mas vão no mesmo descriptor set dos uniformes, que mudam a cada draw:
  `sets kept 0/s`. Custo por draw com tabela: ~70 KB copiados para a fila, ~70 KB guardados para comparar e o driver
  reescrevendo o set inteiro no worker (26% de um núcleo, quase todo num laço do driver). Na trás: `memcpy` de
  `PushImageDescriptors` 5,1%, de `ConfigureDraw` 2,4%, `memcmp` ~1%: ~2,3 ms por quadro.
- **Queries no Ocarina:** um report por draw (47 mil/s; `CounterReport` 2,9% da trás). É o `0x6c3` de 7.3: `report_semaphore.query`
  (`maxwell_3d.h`, 0x1B00 / 4 + 3; verificado), e o `0x556` é `render_enable.mode` (render condicional, 1,0%).
- O resto é difuso: nenhuma função da trás passa de 2% fora do que está acima.

**Itens, na ordem (tetos por quadro, hipótese salvo indicação):**

| # | Item | Teto | Classe | Estado |
| --- | --- | --- | --- | --- |
| 1 | E2a: resposta "segurada" sem trava | FE até ~7 ms; Ocarina ~0 | contrato | 11; protótipo com o codador |
| 2 | DT: arrays de tabela em descriptor set próprio, guardado junto dos descritores reaproveitados | FE ~2,3 ms na trás e ~15 pontos do worker | localizada com desenho curto (muda a tradução: revisão de cache) | `aberto`; desenho depois de E2a |
| 3 | UM: memória unificada, que tira a cópia e o rastreio de página dos buffers; o "uniforme por comando" (UC) fica para depois dela | Ocarina e FE: os ~20% de buffers da trás e a trava do jogo | contrato, estrutural | `unified-memory-plan.md`; sonda UM-0 primeiro |
| 4 | **MD: leituras de memória de macro sem o dreno** (porte do Fritchii: leitura encaminhada de upload de uniforme ainda na fila, e foto das páginas lidas com a posição do anel) | Ocarina: frente e trás deixam de se alternar; até a trás ociosa (~13 ms com estatísticas, ~6,6 sem) mais a espera de GPU de cada leitura | contrato (comandos exatos; split) | `aberto`; levantamento da referência primeiro (14) |
| 5 | memo da tabela compacta por bytes de handle | Ocarina ~1 ms | localizada | `aberto` |
| 6 | DP2, DP3, DP5 | ver 7.3 | contrato | adiados |

**Estruturais, registradas para não se perderem:**
- **Memória unificada** (`perf-ledger.md` 7, ideia 3): ligar a memória do jogo como buffer com
  `VK_EXT_external_memory_host`. As duas placas do usuário têm a extensão, com alinhamento de 4 KiB
  (`reference/host-rtx5060ti-610.88`, `reference/host-rx9070xt-2.0.416`; verificado nos perfis guardados). Tiraria
  cópias, rastreio de escrita e a trava de E2. Dois obstáculos de contrato: o uniforme por comando precisa de ordem
  de comando (a escrita na memória não pode ser vista por draws já gravados), e o fence do jogo teria de esperar a GPU
  do host de verdade. Não é para agora.
- **Perfil da referência:** um perfil de CPU do Fritchii na mesma cena, com PDB, mostraria função a função onde os
  nossos ~40% a mais por quadro estão. É a medida que mais encurtaria a busca; depende de o usuário compilar a cópia.

As listas "aproveitar a obra", "o que não entra" e "riscos" do plano do draw guardado estão no registro, rótulos 8, 9 e 10.

## 21. O que compõe o quadro (planejador, 2026-11-16; `dev` `8294e9bd`; `logs/2026-11-16-piso-8294e9b/`; uma partida de cada, nível 1)

| Ocarina, sacada, por quadro | normal `080237` | `diag_skip=draws` `080640` | `=draws-dispatches` `080454` |
| --- | --- | --- | --- |
| quadro (CSV) | 47,3 ms (21,2 FPS) | 37,7 ms | 29,3 ms |
| trás ocupada | 33,9 ms | 25,7 ms | 22,4 ms |
| da qual `composite` | 0,2 ms | **10,0 ms** | **9,9 ms** |
| outras threads esperando a placa (`Wait(tick)`) | 13,4 ms | 9,4 ms | 2,4 ms |
| frente esperando a trás | 24,3 ms | 8,5 ms | 5,2 ms |
| frente esperando o jogo | 0 | 5,2 ms | 5,0 ms |
| draws por quadro | 2.863 | 1.815 | 1.750 |

**Retirada (erro meu em 19):** "o preparo do draw não está no caminho crítico" e "o piso é 27,8 ms" estavam
errados. `diag_skip=draws` e `=draws-dispatches` têm uma interferência que eu não declarei: sem draw o alvo de
tela nunca é criado, `RasterizerVulkan::AccelerateDisplay` não acha a imagem e a apresentação cai no caminho de
CPU, ~10 ms por quadro na própria trás; e o jogo passa a mandar um terço a menos de draws. O empate entre
`draw-calls` e `draws` em 30 FPS foi coincidência desses dois efeitos.

**O que os logs mostram:**
- **Quadro = trás ocupada + esperas da placa:** 33,9 + 13,4 = 47,3 ms na partida normal. A frente nunca fica parada
  (ou trabalha, ou espera a trás, ou espera a placa) e não espera o jogo.
- **A trás, por quadro:** preparo de draw 18,3 ms (38,7%); outras entradas do anel 9,8 (escritas de registrador);
  upload inline 2,9; compute 2,0; clear 0,4. Sem o `composite` do diagnóstico, o que não é draw soma ~12,5 a 15 ms.
- **A thread principal do jogo espera girando:** núcleo 0 lê o relógio 8,0 milhões de vezes por segundo e lê uma
  palavra de página em cache outras 8,0 milhões (nenhuma modificada pela GPU). Com menos trabalho de GPU o laço
  encolhe (1,4 milhão sem draws, 0,5 sem draws e dispatches). **P4 não é parede** na partida normal; só aparece
  (5 ms por quadro) quando a GPU sai da frente.
- **Opções do menu (capturas, uma troca por vez, referência 27 FPS neste build):** `use_reactive_flushing`
  desligado 20 FPS e imagem estourada; `force_max_clock` desligado 24; `cpu_accuracy=Unsafe` 21; resolução 0,5x 23.
  Todas pioram. `force_max_clock` ligado ajuda porque as esperas da placa são caminho crítico (hipótese).
- A referência subiu de 24 para 27 FPS entre `8ed8b124` e `8294e9bd` (uma partida de cada; a diferença de código é
  `guest_counter_read=plain` e os contadores; não sei atribuir).

**As três parcelas e o que ataca cada uma (por quadro, nível 1):**

| Parcela | Hoje | Itens |
| --- | --- | --- |
| preparo de draw na trás | 18,3 ms | a fila do registro 18.3: descritores por taxa de mudança, uniforme sem cópia (UM-2), alvos iguais sem repreparar, metades de textura e de buffer em paralelo |
| trás fora do draw | ~15 ms | ID (20.1, vai ao codador); pista rápida para escrita de registrador sem efeito; uploads inline |
| esperas síncronas da placa | 13,4 ms | ~20 por quadro; falta saber o que cada uma entrega antes de desenhar |

**Ordem:** ID agora (certo pelo ID-0); `diag_skip` corrigido para não cair no caminho de CPU da apresentação; depois
o desenho das esperas da placa e o caminho de diferença do draw. Para 60 FPS as três parcelas precisam cair juntas
para 16,6 ms: é uma reescrita das três, não um corte.


<!-- moved from docs/draw-path-plan.md -->

### 20.4 Relato: ID e `diag_skip` sem a apresentação de CPU (codador, 2026-11-16; `95a4012f..HEAD`)

```text
Item: ID (20.1) e diag_skip (21). Commits: `95a4012f..HEAD` (11 de código e teste, 1 de docs). Relato: `draw-path-plan.md` 20.4.
Harnesses: frame-stats 206 casos/140.428 asserções (O2, ASan, TSan); policy 84 casos; memory-tracker 39; back-stats 26, 1 falha de base (PrepareCounter).
Mutações: quiet-pages 18, tracker 7, policy 10, draw-shortcuts 9, derrubadas; controle 0.
msvc-check: 21 file(s): 21 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_rasterizer.cpp, present/layer.cpp, back_thread_stats.cpp, shader_cache.cpp, templates de buffer_cache.h, texture_cache.h e query_cache.h.
Só o Windows confirma: `self-check disagreements 0` com EDEN_BACK_THREAD_STATS=3; imagem igual com `quiet_invalidations=off`; FPS e `Cache locks` contra `off`; `diag_skip=draws` sem `composite`.
Custo esperado: FlushCaching e upload inline em todos os jogos: duas travas viram bits e uma cerca; cada ponto que arma, um incremento atômico e uma limpeza, sob travas já tomadas; medida falta.
Lacunas locais decididas: PageRange no rasterizador; `Arming` em lote no tracker; ganchos de teste em SetBatch/Arm.
Parei por: fim da entrega.
```

**Pontos que armam** (epoch++, depois limpa; na seção crítica da mudança, antes de o cache ler a memória):
- `word_manager.h` `ChangeRegionState` (CPU desligado, CachedCPU) e `ForEachModifiedRange` (clear de CPU/CachedCPU), sob `buffer_cache.mutex`; em produção só `ForEachUploadRange` (`SynchronizeBuffer`, trás).
- `buffer_cache.h` `MarkWrittenBuffer` e `DMACopy` (faixas GPU-modificadas): trás, mesma trava.
- `texture_cache.h` `RefreshContents`, `JoinImages`, `PrepareImage(invalidate)` (antes de limpar `CpuModified`) e `RegisterImage`: trás e apresentação, sob `texture_cache.mutex`.
- `shader_cache.cpp` `Register`: quem monta o shader, sob `invalidation_mutex`. `query_cache.h` `CounterReport`: sob `cache_mutex`.

**Desvios:** a classificação roda **antes** da passagem de hoje, sobre páginas inteiras. `ClassifyWrite` não pede mais registro (`WriteMemory` marca o tracker e subtrai faixas GPU também sem buffer). Fora das quatro consultas: `InvalidateRegions` dos shaders roda `RemovePendingShaders` para entradas só marcadas por `OnCacheInvalidation` (`SyncGuestHost` não tem chamador), então o leitor também exige `!HasPendingRemovals()`; `DropRejections` não entra (`ThrowIfRejected` confere o hash). `AllQuiet` faz `atomic_thread_fence(seq_cst)`: a escrita no guest não é atômica e no x86 se reordena com a leitura do bit. O shader arma em `Register`, a janela de hoje (a leitura do código vem antes). Mudança entre classificação e nova pergunta aos bits é `raced`, não divergência.

**Linha** (fim de `Quiet invalidations (ID-0)`): `; quiet bits (draw-path-plan 20.1): called quiet by the bits, flush caching {n}/s, inline {n}/s; bits set {n}/s, cleared by arming {n}/s, epoch conflicts {n}/s; self-check disagreements {d} (must be 0), raced with an arming {r}` (`: off` com a política desligada). Bits postos em `InnerInvalidation` e `AccelerateInlineToMemory`.

**Dúvida:** o risco é estado fora das quatro consultas (como as pendências de shader). `diag_skip`: sem `UpdateRawImage` a imagem crua nunca recebe layout (só diagnóstico).

### 23.1 Relato: RR1, três cortes nas escritas de registrador (codador, 2026-11-16; `cf394818..abf2feb6`)

```text
Item: RR1. Commits: `cf394818..abf2feb6` (6 de código e teste, 1 de docs). Relato: `draw-path-plan.md` 23.1.
Harnesses: frame-stats 211 casos/140.498 asserções (O2, TSan, ASan); policy 87 casos (O2, ASan); cq-harness 6 binários, `front_method_class` 2 casos; back-stats 26, 1 falha de base (PrepareCounter).
Mutações: ring-shortcuts 29 de 29 derrubadas (2 equivalentes fora da lista); policy 4 de 4; controles 0. Mutação do teste congelado de máscara: derrubada.
msvc-check: 18 file(s): 18 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: gpu_split.cpp, maxwell_3d.cpp, memory_manager.cpp, vk_rasterizer.cpp, back_thread_stats.cpp, query_cache.h (instanciado e conferido pelo msvc-check em vk_query_cache.cpp).
Só o Windows confirma: `self-check disagreements 0` com EDEN_BACK_THREAD_STATS=3; imagem e uniformes iguais a `off`; FPS e `Ring shortcuts` contra `off`.
Custo esperado: menos trabalho por escrita de macro e de uniforme; extra por palavra de uniforme: leitura de geração, um virtual e `AllQuiet`; medida falta.
Lacunas locais decididas: memo guarda o endereço de dispositivo, não o ponteiro; virtual `QuietCommandWrite` no rasterizador.
Parei por: fim da entrega.
```

- **Item 1, equivalência:** `Maxwell3D::CallMethod` abaixo de `0xE00` (`NUM_REGS`) = `ProcessShadowRam` + `ProcessDirtyRegisters` + `ProcessMethodCall`; `ConsumeSinkImpl` faz os dois primeiros por modo (Track e TrackWithFilter gravam a sombra, Replay lê, o resto passa o valor) e `shadow_ram_control` é executável, logo não muda no meio. Os rótulos de `ProcessMethodCall` e de `DrawManager::ProcessMethodCall` estão todos em `IsMethodExecutable` (`front_method_class.cpp`, cópia congelada); `topology_override` é executável sem rótulo. Contadores D3 e `MacroWriteScope` ficam (mesma função e mesmo escopo). Nenhum rótulo toca `native_execution_failed`: a escrita não falha, e `ClearNativeFailures` já não rodava em escrita de macro. Só o 3D (a frente marca; a trás confere a máscara e `method < NUM_REGS`). Aplicada na hora, não no `method_sink`: o sink é consumido antes (ordem) e o D3 mantém a origem de macro. Única diferença: o `ASSERT(executing_macro)` de CallMethod (depuração; a trás tem 0 com macros na frente).
- **Item 2:** `WriteBlockCached` por chamada: `WriteBlockImpl` sem invalidar (ponteiro de `GetPointer` e `memcpy`; página grande não contínua usa `WriteBlockUnsafe`; página sem mapa é pulada), `accumulator.Add`, e com `Probes(held, full)` as marcas `flush_origins` e `NoteAddition`. Mantidos: o `NoteUnifiedMemoryWrite` (fica em `ProcessCBMultiData`) e as marcas ao acumular; ao pular, nada é marcado (marca sem lote sujaria o próximo). Threads: costura em `CallMultiMethod`, `CallMethod` e o HLE `ClearConstBuffer`, sempre na thread que aplica comandos (trás com o split, GPU sem); a frente roda só `FrontWrite`. Escrita que cruza página, página sem host ou sem mapa: o caminho de antes. Hipótese: pular na escrita e não no flush é equivalente (ordem de 20.1).
- **Item 3, achado (leitura, sem medida):** por report: `std::function` de captura ~80 bytes (aloca em qualquer biblioteca), `GpuToCpuAddress`, dois `GetPointer`, `cache_mutex` com `Arm` (época e limpa) e `insert_or_assign` num mapa de mapas (alocação do nó), fila de `std::deque<std::function>` do gerenciador de cercas e depois a execução sob `cache_mutex`. Feito: captura de 56 bytes (`static_assert`), que a MSVC guarda sem alocar (hipótese: a biblioteca não está na nuvem); com libstdc++ ainda aloca. Não feito (muda dono ou ordem): o mapa de consultas registradas e o tipo da fila.
- **Linha:** `Ring shortcuts (draw-path-plan 23): macro writes to methods that execute nothing, short path {n}/s, full path {n}/s; constant buffer words, short write {n}/s (translation memo hit {p}%, left out of the accumulator {p}%), path of before {n}/s; self-check of the left out: {k} classified, disagreements {d} (must be 0), raced with an arming {r}; reports with the compact capture {n}/s` (`: off` com a política desligada).


<!-- moved from docs/draw-path-plan.md -->

## 22. Invalidação quieta medida e os tetos sem o artefato (planejador, 2026-11-16; `dev` `6d70cdc4`; `logs/2026-11-16-quietas-6d70cdc/`; uma partida de cada)

| Ocarina, sacada, nível 1, por quadro | normal `091353` | `diag_skip=draws` `091719` | `=draws-dispatches` `091532` |
| --- | --- | --- | --- |
| quadro (CSV) | 45,1 ms (22,2 FPS) | 29,1 ms (34,3) | 19,5 ms (51,2) |
| trás ocupada | 31,2 ms | 15,4 ms | 11,4 ms |
| outras threads esperando a placa | 13,4 ms | 10,1 ms | 2,8 ms |
| frente esperando o jogo | 0 | 0 | 0,5 ms |
| `composite` | 0,2 ms | 0,1 ms | 0,04 ms |

- **ID (20.1, 20.4):** `091203`, nível completo: os bits respondem 100% dos 58,5 mil lotes/s de `FlushCaching` e 169
  de 173 mil invalidações/s de upload inline; **0 divergências, 0 corridas**; `Draw shortcuts` 0 diferenças. Entre
  os builds `8294e9bd` e `6d70cdc4`, no nível 1: trás ocupada 33,9 → 31,2 ms, quadro 47,3 → 45,1 ms, upload inline
  6,2% → 2,2% da parede (uma partida de cada; o A/B no mesmo build não é conclusivo: só há duas capturas sem
  estatísticas, 22 e 23 FPS, e uma delas é a primeira partida do build).
- **O `diag_skip` corrigido funciona:** `composite` voltou a ~0. Os tetos de 21 estavam 8 a 10 ms piores do que o real.
- **A conta fecha:** trás ocupada mais esperas da placa dá 44,6 de 45,1 ms.
- **Ruído entre sessões:** no mesmo ponto, sem estatísticas, as capturas de hoje foram de 22 a 27 FPS. Comparação
  entre partidas só vale pelo CSV, com o mesmo nível de estatísticas, alternando.

**O quadro normal, por parcela (nível 1):**

| Parcela | ms | Como se vê |
| --- | --- | --- |
| preparo de draw na trás | 17,3 | span `prepare draw` 38,4% |
| entradas do anel fora de draw, clear, compute e upload (escritas de registrador e o que elas disparam) | 10,0 | `other busy` 22,2%; sem draws nem dispatches ainda são 10,3 ms |
| compute, upload inline, clear | 3,4 | 4,3% + 2,2% + 1,1% |
| esperas da placa ligadas aos dispatches | ~7,3 | 10,1 → 2,8 ms ao tirar os dispatches |
| esperas da placa ligadas aos draws | ~3,3 | 13,4 → 10,1 ms ao tirar os draws |
| outras esperas da placa | 2,8 | o que sobra sem draws nem dispatches |

**O que isso muda na ordem:** as esperas da placa (13,4 ms) e as escritas de registrador (10 ms) passam à frente
dos cortes no draw: são maiores do que eu supunha e nenhuma das duas tem desenho. Primeiro o levantamento das
esperas (o que cada uma entrega e quem a pede), depois o desenho.

### 24.2 Relato: PD-0 (codador, 2026-11-16; `07a17e13..HEAD`)

```text
Item: PD-0 (24), só estatística. Commits: `68f9b254`, `0837acd7`, `dd00d250`, `1d728d8b` + este (docs).
Harnesses: frame-stats 222 casos (O2, TSan, ASan; 11 novos `[draw-sides]`); back-stats 26 casos, 1 falha de base (PrepareCounter).
Mutações: 27 derrubadas, controle 0. msvc-check: 14 arquivos, 0 achados, 1 `not checked` (device_memory_manager.inc).
Não compilou na nuvem: vk_graphics_pipeline.cpp, vk_compute_pipeline.cpp, vk_scheduler.*, vk_update_descriptor.*, vk_staging_buffer_pool.cpp, buffer_cache.h e texture_cache.h, back_thread_stats.cpp, memory_manager.cpp.
Só o Windows confirma: a linha com `EDEN_BACK_THREAD_STATS=3` (ou `perf`) nos quatro jogos. Interferência: um carimbo por troca de lado (~12 por draw) e uma carga por sonda.
Parei por: fim da entrega.
```

- **Lados de `ConfigureImpl`** (T texturas, B buffers, M misto, N nenhum; spans de `Mark` não servem: `Setup` e `PostConfigure` misturam, o tempo é um carimbo por troca): T = `SynchronizeDescriptors`, handles e tabelas, samplers e bancos, `FillImageViews`, `PushImageDescriptors`, `UpdateRenderTargets`, `CheckFeedbackLoop`. B = `SetUniformBuffersState`, binds de storage, `UnbindGraphicsTextureBuffers`, xfb + `UpdateGraphicsBuffers` + `BindHostGeometryBuffers`, `BindHostStageBuffers`. M = `add_buffer` (view do cache de texturas + `BindGraphicsTextureBuffer`), `Acquire` da fila, `PostCopyBarrier`. N = VPRS, hashes de estatística, `render_area`; fora de `ConfigureImpl`: chave, `ConfigureDraw`, estados, queries, draw. Compute igual (`Configure`).
- **Cruzamentos por construção:** os três M; `BufferCache::DownloadMemory` na tabela de handles (T entra em B); flags sujas num `std::bitset<256>` só (todos os índices < 64: RMW da mesma palavra); pool de staging dos dois caches.
- **Sondas:** entradas dos dois caches, `Scheduler` (Record, RequestRenderpass, RequestOutside..., Flush, Finish, InvalidateState), `Add*` e `Acquire` da fila, leituras do `MemoryManager` e do `DeviceMemoryManager`, `StagingBufferPool`; escritas: flags (`Dirty*`, 15 pontos), cache de handles do pipeline (3, só anotadas: só a textura lê).
- **Linha:** `Draw sides (PD-0, draw-path-plan 24): draws {n}/s, splittable {p}%; not splittable by the first reason: {6 motivos} {n}/s; splittable if the descriptor interleave is set aside {p}%; per draw: texture side {t} us, buffer side {b} us, mixed {m} us, neither {x} us; scheduler records texture {a} buffer {b}; other scheduler calls ...; descriptor entries ...; guest memory reads ...; top crossing sites: {sítio} {n}/s, ...; compute: no dispatches | dispatches {n}/s, splittable {p}%; ...` (grupo `perf`, completo).
- **Não sondado:** getters inline (`BankGeneration`, `ViewGeneration`, `TakeVirtualRangeCounts`, `any_buffer_uploaded`); leitura por `GetPointer` (só `read_handle_word` conta); `runtime.*` dos caches fora do scheduler e do pool.

### 24.4 Relato: PD-1a (codador, 2026-11-16; `cd8f953b..87c7a3db`)

```text
Item: PD-1a (24.3), `draw_sides=legacy|split`. Commits: `cd8f953b`, `6416e893`, `afe0e4e5`, `29537f86`, `8193cdd3`, `755a4de6`, `87c7a3db` + este (docs).
Harnesses: frame-stats 237 casos (O2, TSan, ASan), policy 86 + 2 processos, back-stats 26 casos, 1 falha de base (PrepareCounter).
Mutações: draw-split 35, draw-sides 38, policy 6; controle 0. msvc-check: 13 arquivos, 0 achados (clang, só sintaxe).
Não linkou nem rodou: vk_graphics_pipeline, vk_update_descriptor, vk_state_tracker, texture_cache.h, buffer_cache.h. Quebrados desde PD-0 (iguais em `eeed7444`): gpu-written-lists, storage-cache.
Só o Windows confirma: imagem `legacy` contra `split` (os dois corpos não rodam no mesmo draw); nenhum `[DrawSides]` no log.
Parei por: fim da entrega. Para PD-1b: `SeekInDraw` move o cursor único da fila; duas threads pedem um cursor por lado.
```

- **Ordem de `ConfigureSplitImpl`** (depois do VPRS): (1) pré-passo: `SynchronizeDescriptors`, por estágio `single_record` e `table_base` + `download_table`, `Acquire`; (2) texturas: handles, `FillImageViews`, `PushImageDescriptors`, `UpdateRenderTargets`, `CheckFeedbackLoop`; (3) buffers: `SetUniformBuffersState`, storage, xfb, `UpdateGraphicsBuffers`, `BindHostGeometryBuffers`, `BindHostStageBuffers`; (4) junta: `Conflicts`, flags (texturas, buffers), `EndDrawRanges`, `PostCopyBarrier`, conferência, `ConfigureDraw`.
- **Ordem:** `SynchronizeDescriptors` fica antes dos downloads (gravam a memória das tabelas); a base da tabela é validada antes do download e levada ao lado das texturas. Handles simples de estágios anteriores passam a ser lidos depois de todos os downloads: só difere se o download de uma tabela cobre a constante de outro estágio (aceito). Imagens, alvos e realimentação antecedem os envios de buffer na lista.
- **Flags:** texturas escrevem `RenderTargets`, `RenderTargetControl`, `ColorBuffer0..7`, `ZetaBuffer`, `RescaleViewports`, `RescaleScissors`, `DepthBiasGlobal`; buffers, `VertexBuffers`, `VertexBuffer0..31`, `IndexBuffer`: nenhum lido pelo outro (por leitura; `Conflicts` confere). Achado: `Scheduler::SubmitExecution` põe os de vértice direto nas flags (`StateTracker::InvalidateCommandBufferState`); `DirtyOverlay::NoteSets` evita que um clear pendente o desfaça.
- **Legacy sob `split`** (contado): buffer de textura ou de imagem; faixas que não ladrilham o layout.
- **Linha:** prefixo igual; antes de `compute:`: `...; split body {n}/s; legacy body under split by reason: texture or image buffer descriptors {n}/s, descriptor ranges disagree with the layout {n}/s; payload check: ranges {n}, short {n}, long {n}, unwritten entries {n}; flag conflicts {n}; compute: ...`

<!-- moved from docs/draw-path-plan.md -->

## 12. DT: arrays de tabela em descriptor set próprio (planejador, 2026-11-15; rascunho de desenho curto para o revisor; sobre `9cf4ed0e`)

**Classe:** localizada com desenho curto (cria mecanismo e muda a saída da tradução; `docs/roles/planner.md` 2).
**Estado:** `em desenho`; não foi ao codador.

**Problema (medido, 7.5):** no FE, 6,9 mil draws/s ligam ~2.950 descritores de tabela em ~2,9 arrays. Os descritores
de cada array já são reaproveitados em 83% das vezes (`CompactTextureTable::descriptor_cache`, validado por carimbos de
views, de samplers e pela geração de views), mas são copiados para a fila do draw, comparados, guardados de novo e
reescritos pelo driver, porque o array mora no set 0 com os uniformes, que mudam a cada draw (`sets kept 0/s`).

**Mecanismo.**
1. **Tradução:** o descritor de textura com `buffer_source.enabled` (o array que o backend trata como tabela) recebe
   `DescriptorSet = 1 + n` e `Binding = 0`, com `n` contado entre os estágios do pipeline, até um limite que vem do
   perfil (`Profile`); acima do limite, e em compute, fica no set 0 como hoje. Limite 0 reproduz a saída de hoje.
2. **Layout:** `DescriptorLayoutBuilder` produz o layout do set 0 sem esses arrays e um layout por array; o set 0
   volta a caber no caminho de push quando tem até `maxPushDescriptors`. O limite é 0 quando o pipeline usaria
   descriptor buffer (os layouts de um pipeline não misturam os dois modos) ou quando `maxBoundDescriptorSets` não
   comporta.
3. **Set guardado por array:** junto de `descriptor_cache` fica o `VkDescriptorSet` escrito com aquelas palavras. Com
   o array reaproveitado como está (a condição `same_banks` de `PushImageDescriptors`, a mesma de hoje), o draw só
   liga o set. Com remendo ou falta, as palavras são refeitas como hoje, um set novo é alocado e escrito, e o antigo é
   aposentado pelo mecanismo de destruição adiada que já existe (um draw gravado pode ainda citá-lo). Os sets vêm de
   um pool próprio do pipeline, não do alocador por quadro.
4. **Ligação:** os sets de tabela são ligados numa chamada, a partir do set 1, quando mudam ou quando o pipeline é
   ligado. O estado de reescala por textura (`RescalingPushConstant`) continua vindo de `descriptor_cache.rescaled`.

**Donos, threads, lifetime, erro.** Tudo na trás, sob as travas de hoje; o set é do pipeline (morre com ele) e a
validade é a das palavras: carimbos e geração de views iguais. View ou sampler destruído muda a geração, e o set
antigo não é mais ligado. Falha de alocação do pool: não há caminho alternativo, porque o array
não está no set 0; o draw é recusado com erro contado e logado (como `Failed to reserve descriptor memory`).

**O que não muda:** o que cada elemento amostra; a resolução de handles, views e samplers; os pipelines sem tabela;
compute; OpenGL; o caminho de descriptor buffer.

**Revisões e testes:** `TRANSLATION_REVISION` e o `CACHE_VERSION_BASE` do Vulkan sobem, `fingerprint.sh write` no
mesmo commit. A decisão "reaproveita o set" sai como função pura testada com mutações (carimbo, geração, tamanho);
caso de tradução com limite 0, 1 e N conferindo set e binding de cada descritor; `native-shader-harness` e
`fingerprint.sh check`. Política L4 `table_descriptor_sets = split | single` enquanto o A/B não é feito.

**Medida e aceite (Windows):** FE na praça, `split` contra `single`: `sets kept`/`rewritten`, KB copiados e guardados
por draw, ocupação do worker, FPS e cauda; imagem igual nos quatro jogos (as tabelas são de materiais e de luzes).
**O que derrubaria:** driver que custe mais para ligar vários sets do que para reescrever um; imagem diferente.


<!-- moved from docs/draw-path-plan.md -->

## 11. E2a: a resposta "segurada" sem a trava dos caches (planejador, 2026-11-15; rascunho para o revisor; sobre `b1c6ec60`)

**Classe:** contrato (sincronização entre as threads do jogo e a trás). **Estado:** `em desenho`. O protótipo entra
no `dev` como experimento declarado com padrão `lock` (nada muda sem a chave), para um build só do usuário trazer a
medida por núcleo e o A/B; o revisor recebe desenho e diff juntos, e o padrão só muda depois disso.

**Problema (medido em 7.4; caminho verificado no código, levantamento de subagente conferido nos pontos citados).**
Toda escrita do jogo em página de cache da GPU, fora da última página segurada do núcleo, entra em
`RasterizerVulkan::OnCPUWrite`, pega `buffer_cache.mutex` e pergunta a `BufferCache::OnCPUWrite`. No FE: 100 mil/s
respondem "segurada" (uma trava) e 23 mil/s "escrita" (duas travas, a de buffers e a de texturas): 146 mil travas/s
contra uma trás que segura as duas 40% do tempo. A resposta "segurada" só lê `IsRegionRegistered` e
`memory_tracker.IsRegionGpuModified`, e depois da trava solta o núcleo faz `Collect`, que não usa trava.

**O que já foi tentado, e por que isto é outra coisa.** `EDEN_CPU_WRITE_PAGES=16` (`back-thread-split-plan.md` 3.13)
lembrava 16 páginas por núcleo e segurava sem perguntar: 140 → 31 mil travas/s, +2,5% de draws/s, e o usuário viu o
jogo "parecer 10 FPS". Ele **adivinhava** a resposta e segurava escritas em páginas que tinham deixado de ser da GPU.
Na época a trás era o limite (43 ms por quadro); hoje ela tem folga (7.4). O Fritchii (`a34e72fe`, `e423d1bd`,
`c737012e`; `docs/reference/fritchii-v5.8.4-4f5c531`) segura **toda** escrita sem perguntar (EXP35=2), só em título de
Switch 2: muda quando a escrita chega aos caches, precisou depois de uma barreira para download que pousa sobre escrita
não aplicada, e liga por tipo de título. Não é seguido: aqui a resposta continua a mesma, só deixa de custar a trava.

**Mecanismo.**
1. **Espelho por página:** um mapa de bits atômico, 1 bit por página de 4 KiB do espaço de dispositivo (a granularidade
   do `WordManager`: `BYTES_PER_PAGE`), do buffer cache, na forma de `gpu_written_pages.h` com `Clear` (ampliar o que
   existe, não criar paralelo). **Invariante:** bit ligado ⇒ a página tem o bit GPU do tracker, está dentro de um
   buffer registrado e não é página de lista conhecida do `gpu_written_registry`. É conservador: bit desligado não
   afirma nada e cai na trava de hoje.
2. **Quem escreve:** só quem já tem `buffer_cache.mutex`, no mesmo trecho crítico da mudança que espelha. Liga: onde o
   tracker liga o bit GPU (`MarkRegionAsGpuModified`: `MarkWrittenBuffer` e `DMACopy`), para as páginas dentro de buffer
   registrado e fora de lista. Desliga: onde o tracker limpa o bit GPU (`ForEachDownloadRange` com `clear`,
   `ForEachDownloadRangeAndClear`, `UnmarkRegionAsGpuModified`), ao tirar o registro de um buffer (a faixa dele) e ao
   registrar página de lista. O espelho fica junto do tracker para toda mutação do bit GPU passar por um lugar só.
3. **Quem lê:** a thread do jogo, em `HandleRasterizerWrite`, antes de `OnCPUWrite`: se **todas** as páginas da escrita
   têm o bit, o resultado é "segurada" (o mesmo `last_address`, o mesmo `Collect`); senão, o caminho de hoje. Leitura
   relaxada, sem trava. A consulta chega pelo GPU ao rasterizador como chamada que só lê o mapa.
4. **Por que é a mesma resposta.** Buffers são alinhados a 64 KiB (`CACHING_PAGEBITS`), então página de 4 KiB com bit
   GPU dentro de buffer registrado está inteira dentro dele: `IsRegionRegistered` e `IsRegionGpuModified` valem para
   qualquer faixa da página. A corrida que sobra (a trás limpa o bit entre a leitura e o `Collect`) já existe hoje
   entre soltar a trava e o `Collect`; `CachedWriteMemory` já trata a escrita segurada cuja região deixou de ser da GPU.
5. **Política L4** `held_write_answer = lock | mirror`, **experimento declarado** (`AGENTS.md` 4): padrão `lock`, em que
   nada muda (o espelho nem é mantido); `mirror` é o braço novo do A/B. Destino: virar o padrão depois da revisão do
   desenho e do diff e do A/B no FE, ou sair do código. Em `mirror` a memória de uma página por núcleo
   (`last_address`, que nunca é invalidada) não é usada: o espelho é a resposta, e o que ele não afirma vai à trava.
6. **Contadores (não falha em silêncio):** "segurada" continua contada; soma-se quantas saíram do espelho. Com
   `verify` nas estatísticas, o acerto do espelho também pega a trava e faz a mesma pergunta por uma consulta sem
   efeito (não por `OnCPUWrite`, que aplicaria a escrita): divergência contada e logada (só a corrida do item 4 a
   explica; esperado perto de zero).

**Conferido no código (planejador, `a6f9262e`):** `WordManager` tem 1 bit GPU por página de 4 KiB (`BYTES_PER_PAGE`);
`IsRegionGpuModified` responde "algum bit GPU na faixa, fora das páginas com o bit Untracked" (correção do
codador em 11.3: o espelho segue essa resposta efetiva e também é limpo quando uma marca de CPU esconde o bit GPU); buffers nascem alinhados a `CACHING_PAGESIZE` (64 KiB, ou 4 KiB
com `YUZU_LEGACY`) em `CreateBuffer`; o bit GPU só é ligado por `MarkWrittenBuffer` e `DMACopy` e limpo pelas três
funções do tracker citadas; o registro sai em `ChangeRegister<false>`; página de lista entra por
`RegisterGpuWrittenListPages` e se consulta por `IsListPage`; na resposta "segurada" a trava só serve às duas
leituras e ao contador de lista (`CpuWriteOverListWords`), que fica exato porque página de lista não entra no espelho.

**Donos, threads, lifetime, erro.** Dono: o buffer cache (vive e morre com ele; as threads do jogo já chamam o GPU no
mesmo ponto hoje). Escritor: quem tem `buffer_cache.mutex`. Leitor: threads do jogo, relaxado. Endereço fora do mapa:
responde "não", cai na trava. W1 e P0 intactos (o `Collect` é o mesmo, por núcleo). A frente do split não ganha
consulta a cache. Comandos: nada muda; página de lista fica sempre na trava, com o contador de 15.13 como está.

**O que não muda:** as respostas "não registrada" e "escrita" (continuam na trava; são 46 mil travas/s no FE, item
seguinte se a medida pedir); a leitura do jogo (`GetFlushArea`); o grão de 4 B; quando as escritas seguradas são
aplicadas.

**Testes** (ampliar `memory-tracker-harness` e `storage-cache-harness`): sequência aleatória de marcar, baixar com
limpeza, registrar, tirar registro, registrar página de lista, com o oráculo "bit ⇒ resposta travada é segurada" em
toda página a cada passo; caso que prova que o bit liga (o caminho não é vazio); mutações: não limpar no download, não
limpar ao tirar o registro, ligar em página de lista, exigir uma página só numa escrita que cruza duas; TSan com
leitor e escritor.

**Aproveitar a obra:** leitura sem trava para página sem imagem e sem bit GPU (`a34e72fe`, `GetFlushArea`): fica para
depois, porque `NoteCpuRead` alimenta o copy-back em título de Switch 2 e as áreas de leitura por núcleo não têm
invalidação (a conferir; pode ser defeito vivo). A resposta "escrita" sem trava: depois, com a medida por núcleo.

**Medida e aceite (Windows, FE na praça, mesmo dia, `mirror` contra `lock`):** `Cache locks: OnCPUWrite` cai pela
parcela segurada (~100 mil/s); FPS e cauda; o usuário confere que o movimento não ficou irregular (o sintoma de 3.13);
Ocarina e Bananza sem piora. **Antes do código**, uma medida só de estatística: a espera de `OnCPUWrite` por núcleo
(7.4 soma todos); se o núcleo 0 esperar perto do que lhe falta de CPU no quadro (~19 ms), o ganho esperado é grande; se
esperar pouco, este item cai de prioridade. **O que derrubaria:** irregularidade vista de novo; divergência do
`verify` fora da corrida; a trava de "escrita" dominar a espera do núcleo 0.

O relato da medida por núcleo (a linha `Lock waits by guest core`, nível completo, grupo `held`) está no registro,
rótulo 11.2.

O relato do protótipo de E2a (os pontos que ligam e limpam o espelho, o texto das linhas, o que não compila na nuvem)
está no registro, rótulo 11.3.

Padrão `mirror` desde `35d99b41` (decisão de 15; `lock` selecionável com `EDEN_POLICY=held_write_answer=lock`).
Devido antes do `main`: A/B formal contra `lock` no FE, mais Ocarina e Bananza com `mirror`.
Voltaria a `lock`: movimento irregular no FE, defeito de imagem em outro jogo, divergência do `verify` fora da corrida.


<!-- moved from docs/draw-path-plan.md -->

### 26.1 Entrega de PD-1b e conferência do planejador (2026-11-16; branch `pd1b`, `44563c22..15ff0863`; implementação por subagente, conferida por mim)

**Entregue (relato do subagente):** `video_core/draw_side_worker.h` (vaga única, portão `DRAW_SIDE_BACK_ONLY`,
`RunOnBack`, `Join` atendendo pedidos em ordem, `Stop` que atende o trabalho em curso); o portão no scheduler, no pool
de staging, no `BlitImageHelper`, nas passadas de compute, nas entradas de memória do rasterizador e **no alocador**
(o VMA é criado `EXTERNALLY_SYNCHRONIZED` em `vulkan_device.cpp`: conferido; o levantamento dizia o contrário e
errou); rascunhos num `DrawScratch` da trás; escritor de faixa de descritores por lado; política `draw_sides=parallel`;
linha `Draw sides parallel` no nível 1 e o marco `side join`. Não ficaram no portão, por não terem caminho a partir do
lado das texturas: `OnCachedWrite(s)`, `TryCacheInvalidation`, `OnCPUWrite`, `QueryHeldWriteMirror`.

**Conferido por mim no diff:** a passagem da vaga (release no `fetch_add`, acquire na auxiliar), o sono sem aviso
perdido (`sleeping` e `sequence` em seq_cst, com nova leitura antes do `wait`), o retorno dos pedidos e a junta sempre
chamada, mesmo com exceção no lado dos buffers.

**Defeito achado na conferência e corrigido em `15ff0863` (classe contrato, dentro de 26):** o state tracker da trás
escrevia as palavras das flags (invalidação de command buffer, viewport, scissor, `StateEnable`) enquanto a auxiliar as
lia. Era uma corrida, e havia pior: uma submissão pedida pelo lado das texturas é atendida **depois** do lado dos
buffers, e a junta (texturas, depois buffers) deixava a limpeza anterior das flags de vertex buffer apagar o "sujo" da
submissão. O draw seguinte, no command buffer novo, sairia sem vertex buffers. Agora, dentro de um draw paralelo, essas
escritas vão para `LateSets` (só a trás escreve), continuam anotadas no lado atual e são aplicadas depois dos dois
overlays (`ApplyParallelJoin`). Muda o item 5 de 26. O `split` só passa a anotar também as invalidações de uma flag no
lado atual.

**Rodou:** frame-stats 251 casos, 156.636 asserções (O2, TSan, ASan+UBSan); mutações do `draw_split` 43 de 43 (6 novas,
das late sets), controle 0 de 17; do `draw_side_worker` 11 de 11 (relato); policy 86 casos (relato); `msvc-check` 25
arquivos (relato) e 4 depois da correção, 0 achados. **Não rodou:** compilação real dos `vk_*`, jogo.

**O Windows tem de mostrar:** build; com o padrão `split`, imagem e quadro iguais; com `parallel` no Ocarina, imagem
igual e sem travar, `Draw sides parallel` com os draws em paralelo perto dos draws/s, pedidos à trás em ~6% ou menos,
espera na junta bem abaixo do lado dos buffers, e o quadro contra `split` na mesma sessão; uma partida com ASTC (FE ou
Bananza) com `parallel`, para exercitar os pedidos de memória, de passada de compute e de alocador.

### 26.2 Rodada de `f49ab9a8`: PD-1b medido (planejador, 2026-11-16; `logs/2026-11-16-paralelo-f49ab9a/`; uma partida de cada)

- **Build:** o MSVC compilou o lote de PD-1b (primeira compilação dos `vk_*`); nenhuma linha `[DrawSides]` de erro.
- **Ocarina, nível 1, com `cut`:** `split` (`194041`) 45,6 ms (21,9 FPS), trás ocupada 31,8 ms por quadro; `parallel`
  (`194434`) 44,6 ms (22,4 FPS), trás 30,9 ms. **Ganho de ~1 ms (2%)**, com os draws por quadro 1,8% diferentes
  (2.906 e 2.855): triagem, não medida fina. Na linha `Draw sides parallel`: todos os draws em paralelo, 5,3% com
  pedido à trás (o desenho previa ~6%), quase todos do scheduler; **a trás espera a auxiliar na junta 1,30 µs por
  draw** (~3,7 ms por quadro), o que come o ganho; a auxiliar acorda do sono ~700 vezes/s.
- **FE (`194750`) e Bananza (`195421`), com `parallel`:** rodam, sem erro; espera na junta 0,66 e 0,27 µs por draw;
  pedidos à trás 1,4% e 0,9%. Sem braço `split` no mesmo dia: não medem o ganho.
- **Decisão (portão escrito antes, `performance-roadmap.md` 5 passo 1):** menos de 2 ms, então `parallel` fica
  opcional e o roteiro segue. **Retirada:** a hipótese de 24 e 26 de −4 a −6 ms por quadro. **Hipótese do porquê, não
  medida:** o lado das texturas fica mais lento na auxiliar (dados do cache de texturas e os rascunhos aquecidos no
  núcleo da trás); uma contagem do tempo do lado na auxiliar diria. Não se retoma sem uma razão nova: o que sobra do
  quadro está nas esperas (passo 4), não no preparo do draw.


<!-- histórico do primeiro delta; parecer em 28.2 -->

### 28.1 Delta de MD-B1 e C3-B1 (planejador, 2026-11-18; `d7fd0675`, `bb6fb1c3`)

- **C3-B1 (`d7fd0675`):** `DecideAcquireAnswer` reúne primeiro o que exclui escritor da trás (página escrita pela GPU,
  escrita na fila, endereço desalinhado ou sem tradução, dispatch, sem faixa, shim, fences atrasados) e só lê a palavra
  quando `NativeAcquireReadable::MayReadWord` deixa. Os motivos da palavra passam ao fim da ordem. Escritor que sobra:
  a CPU do próprio jogo. Teste e mutante `word-read-always-allowed`; grupo do acquire 24/24.
- **MD-B1 (`bb6fb1c3`): fallback conservador.** Depois das regras da foto, `GuardGpuWrittenPages` recusa acerto e
  encaminhamento quando alguma página lida tem o bit de `GpuWrittenPages`; com as listas desligadas os bits não são
  alimentados e toda leitura drena (motivos `GpuWrittenPage` e `GpuWrittenUnfed`, na linha). Marcam o bit: storage
  gráfico e de compute (só a janela provada, como o download), buffers de textura escritos, transform feedback, cópia
  DMA. Custo num acerto: uma carga atômica por página lida.
- **Resíduos declarados, não fechados:** (1) a **primeira** escrita da GPU numa página, por draw ainda na fila quando a
  frente decide (o bit só sobe quando a trás executa); contador sempre ligado `written_during_drain` nas leituras
  drenadas. (2) **Imagens** do cache de texturas não entram no bitmap: só a regra da espera as cobre. (3) Valor de
  report selado tarde: só a regra da espera, como antes. A prova do contrato de visibilidade não foi feita.
- **Rodou:** frame-stats 289 casos ×3; back-stats 31; 13 mutações `mdb1-*` e as suítes inteiras (120, 42, 24, 16, 48)
  mortas; msvc-check 0 achados. **Não rodou:** jogo; quanto a guarda custa em drenos no Ocarina.


<!-- moved from docs/draw-path-plan.md -->

### 25.2 Um planejador só, e o que isso muda na ordem (planejador, 2026-11-16)

**Decisão do usuário (2026-11-16):** "não tem outro planejador no momento; avoque as competências de qualquer outro
planejador" (`plan.md` 4). As command lists escritas pela GPU (`gpu-produced-data-plan.md` 15) e os shaders passam a
este roteiro.

**Convergência (verificado nos docs, não no código):** a leitura de lista escrita pela GPU é ao mesmo tempo (a) o que
segura o `cut` fora do padrão (Bananza ~28% de custo, 15.48), (b) 2,8 ms das esperas da placa no Ocarina (23, passo 4
do roteiro) e (c) o que o Fritchii faz de outro jogo (cópia na hora do produtor, 15.48 item 2). Os contadores que
decidem entre a metade barata (15.52 B1: página sem escrita nova da GPU não drena) e a cópia (B2) já estão no `dev`
(15.53) e nunca rodaram no Windows.

**O que falta para o `cut` virar padrão (15.48):** FE, imagem certa (15.56); Ocarina, a folhagem aparece desde S17.6,
falta o usuário dizer se está igual à do Fritchii; Bananza, a medida de 15.53 e o custo; Pokopia, nenhuma partida com
`cut`. Os três dados entram na próxima rodada (`performance-roadmap.md` 6).

**Ordem:** PD-1b continua o próximo código (o levantamento do estado compartilhado está em curso). Se a linha de 15.53
no Bananza mostrar que B1 pega a maior parte, B1 passa à frente de PD-1b: destrava a imagem do Bananza e o Ocarina sem
`EDEN_POLICY` (`AGENTS.md` 1, imagem antes de velocidade) e tira espera do Ocarina. **Derrubaria:** a linha mostrar
download com escrita nova em quase toda entrada positiva (então é B2, com desenho próprio, e PD-1b segue primeiro).

## 27. C-3: o acquire sem dreno (planejador, 2026-11-17; levantamento por subagente sobre o `xFritchx` `85c513f`, conferido por amostragem; relato inteiro fora do repositório)

**Medido (Zelda na sacada, `173845`, nível completo):** drenos da frente por origem: acquire novo 1.506/s (205 ms/s; o
dreno incondicional do ramo nativo de `Puller::ProcessSemaphoreTriggerMethod`), sondagem de acquire em espera 572/s
(`CanResumeNativeAcquire`), memória de macro 1.395/s. Dos acquires, 775/s já estavam satisfeitos antes do dreno; 1.185/s
são `gequal`.

**O que a referência faz (lido, não rodado):** cinco regras em cadeia; a primeira responde pela palavra quando a página
não foi escrita pela GPU e nenhuma escrita conhecida está na fila; uma guarda (`EXP34`) recusa quando há escritor na
fila da palavra (reset de contador: a imagem lavada do Castle Town). A liberação por conclusão de QMD de compute é ponto
cego declarado lá. O corte das listas dela só faz esperar quando há escritor de compute ou cópia pendente.

**O que muda o tamanho do item aqui (verificado):** o dreno do acquire é também o corte das listas (`dma_pusher.cpp`,
"Acquires (semaphore, native) drain already"). Sem dreno, a entrada seguinte espera a trás chegar ao corte
(`WaitListCut`). O ganho depende de estreitar essa espera, o que é mudança de 15.13, além do porte.

**Passo A, desenho fechado (classe contrato; não muda comportamento):** política `native_acquire_answer = drain | verify`,
padrão `drain`. Com `verify`, antes do dreno do acquire novo, uma decisão pura (`engines/native_acquire_readable.h`)
responde "satisfeito sem dreno" só quando: operação `gequal`; a palavra lida já satisfaz; a página não tem o bit de
escrita da GPU; nenhuma escrita anotada à palavra, dispatch de compute nem escrita sem faixa acima do `consumed` da trás
(o rastreador de `macro_memory_reads`, com uma consulta nova e `ConsumedNow()`); fora do apelido de syncpoint; sem
fences atrasados. Depois drena como hoje e conta: acquires que seriam respondidos; os que o dreno desmente (**defeito,
tem de ser ~0**); recusas por motivo; e, dos respondidos, quantos têm escritor pendente antes do corte (o que a espera
estreitada ainda pagaria). Sem o rastreador (política `drain` de macro, sem macros na frente) ou sem listas: sempre
`drain`, contado.

**Portão para o passo B (responder de fato e estreitar o corte):** respondidos ≥ ~500/s no Zelda com desmentidos em 0, e
a maior parte sem escritor pendente. Senão o item morre aqui, com o número.

### 27.1 Rodada de `c2502df6`: a escolha das listas acertou; C-3 não passa o portão (planejador, 2026-11-17; `logs/2026-11-17-auto-c3a-c2502df/`; 60 s parado, uma partida de cada)

- **Build:** primeira compilação MSVC do overlay, de LW-1c e de C-3 A: compilou. Overlay: as linhas aparecem (captura do
  usuário); a altura fixa cortava o texto, corrigido (cresce até o que o layout pede).
- **`auto` das listas (15.65), padrão:** Zelda `065841` 46,1 ms (21,7 FPS; melhor modo fixo 46,5); DK `070024` 36,7 ms
  (27,2 FPS; melhor modo fixo 36,5); FE `065626` 37,0 ms, sem entrada positiva. Dentro do critério de 1 ms. Zelda: 239
  cortes/s só alugados e 87/s comprados na primeira entrada; DK: 59/s comprados na primeira. Os custos medidos ainda
  parecem altos (`E` 208 a 1.009 µs no Zelda, 936 no DK): a decisão acertou, a escala de `E` fica a conferir.
- **C-3 passo A (`070301`, `verify`):** 2.460 acquires novos/s; **respondidos sem dreno 24/s**; desmentidos 0. Recusas:
  palavra ainda não satisfeita 1.016/s, dispatch de compute na fila 812/s, operação não `gequal` 562/s. O portão pedia
  ≥ ~500/s. **Decisão: C-3 `encerrado` aqui** (a regra exata quase nunca se aplica: o jogo de fato espera trabalho da
  trás em 4 de cada 10 acquires, e em outro terço há compute pendente). A partida 173845 que dava 775/s "prontos antes
  do dreno" contava os prontos sem olhar o que estava na fila. O modo `verify` fica como diagnóstico.

### 28. Parecer dos diffs de desempenho sobre `3c226016` (revisor, 2026-11-17)

**Veredito:** MD e C-3 bloqueados. E2a, PD-0/1a/1b, CL1, GC, ID, RR1 e diagnóstico `diag_skip` aprovados na leitura; os gates de produto continuam. [B] abertos: MD-B1, C3-B1.

- **[B] MD-B1:** a leitura sem dreno ignora draws desde a foto. O item 14.3(5) assume a semântica do hardware. Há
  escrita de SSBO gráfica em `BufferCache::BindHostGraphicsStorageBuffers` (`SynchronizeAndMarkStorageBinding`), mas
  `Tracker::ClassifyAs` só barra dispatch, notas sem faixa e escritas anotadas. Uma macro na mesma página pode ler
  RAM sem o flush que vê a escrita. Fecha com prova do contrato de visibilidade e caso dirigido, ou fallback
  conservador para escrita gráfica que possa atingir a leitura. Zero diferenças na partida do Ocarina não prova esse caso.
- **[B] C3-B1:** `DecideAcquireAnswer` lê com `TryRead<u32>` antes de saber se há escritor enfileirado ou se o
  endereço é alinhado. `TryRead` faz memcpy comum e o escritor da trás pode estar copiando para o mesmo endereço;
  o acquire de `ConsumedNow` só ordena trabalho já consumido. Rejeitar entradas inseguras antes da leitura e
  demonstrar que qualquer escritor simultâneo remanescente é excluído ou usa o mesmo acesso sincronizado.
- **[D] E2a-D1:** o espelho não reserva o estado que observou entre a leitura do bit e Collect. A rodada do FE já contou
  nove divergências num modo de conferência; ainda faltam os demais jogos e um caso com mudança de dono nesse intervalo.
- **[D] PD-D1:** as sondas de lados/faixas serializam `parallel` (`ConfigureSplitImpl`). A rodada nível 1 exercita a
  thread, mas não compara o conteúdo dos descritores. Antes de promover, comparar payloads no caminho realmente
  paralelo e cobrir pipeline que cai no corpo legado, retomada após submit e render target que muda de escala.
- **[D] CL1/GC/ID/RR1:** as comparações registradas são locais. As sondas completas de ID/CL1 executam o caminho
  antigo, e o ganho somado de FE não isola o relógio. Manter o A/B por política antes do `main`.
- **Fora do diff:** nada.

**Rodou:** leitura e os resultados registrados em 14, 19, 25–27. **Não rodou:** Windows/Vulkan nesta sessão.

### 28.2 Parecer dos deltas de MD-B1 e C3-B1 sobre `32264541` (revisor, 2026-11-17)

**Veredito:** bloqueado. [B] abertos: MD-B1 e C3-B1.

- **[B] MD-B1:** a guarda cobre páginas de buffer já marcadas e drena quando os bits não são alimentados.
  A primeira escrita ainda permite um acerto: tire uma foto, enfileire um draw com SSBO gravável, e leia o
  mesmo endereço antes de a trás chegar a `MarkWrittenBuffer`. `Tracker::ClassifyAs` não barra o draw,
  `GuardGpuWrittenPages` vê o bit limpo e `AnswerRead` lê RAM sem flush. `written_during_drain` só mede os
  casos que já drenavam. Imagens continuam fora do bitmap mesmo depois da gravação. Esses dois resíduos
  mantêm o bloqueio: a espera do guest só bastaria se o contrato de visibilidade fosse demonstrado.
  Fecha com essa prova ou fallback antes de ler nesses casos, mais casos dirigidos para primeira escrita e imagem.
- **[D] MD-D1:** o resíduo de report selado tarde foi declarado. A cobertura desse produtor deve acompanhar
  a prova de visibilidade, sem usar o contador de primeira escrita como evidência de correção.
- **[B] C3-B1:** `MayReadWord` agora roda antes de `TryRead` e barra os escritores rastreados da trás. Ela não
  exclui a CPU do guest. `TryRead<u32>` e `Memory::Impl::Write<T>` ainda fazem memcpy comum na memória
  compartilhada, sem ordem entre o probe e um store concorrente. Modelar a corrida do guest não autoriza
  a corrida C++ no host. Fecha com um protocolo válido nos dois lados ou retirada do probe de leitura.
- **Fora do diff:** a sonda antiga de estatísticas `word_before` em `ProcessSemaphoreTriggerMethod` também
  lê antes de `DrainBack`, sem a nova guarda. Risco preexistente, independente do delta, para a fila do planejador.

**Rodou:** leitura dos dois diffs, integração e relatos. **Não rodou:** suítes já registradas, Windows e jogo.

### 28.3 Segundo delta de C3-B1; MD-B1 fica aberto (planejador, 2026-11-18; `6e4e274c`)

- **C3-B1: a leitura saiu.** Nenhuma leitura de memória do jogo pela frente antes de `DrainBack` no acquire nativo:
  saem o modo `verify` e a política `native_acquire_answer` inteira (valor antigo em `EDEN_POLICY` passa a ser erro),
  `native_acquire_readable.h`, a linha "Native acquire answer" e a sonda `word_before` que o parecer apontou fora do
  diff. Em "Split drains by caller" ficam os acquires prontos **depois** do dreno, pela última liberação.
- **MD-B1 não tem delta:** decisão do usuário em `plan.md` 4 (foto padrão só no `dev`; `drain` na promoção ao `main`).
- **Rodou:** policy 90 ×6, frame-stats 283 ×3, back-stats 31 ×6; msvc-check 0 achados. **Não rodou:** a suíte inteira
  de mutantes de política; `command-list-harness` (não compila desde antes), então `puller.cpp` só passou no msvc-check.

### 28.4 Parecer do segundo delta de C3-B1 sobre `4a2ba7a7` (revisor, 2026-11-17)

**Veredito:** aprovado. [B] abertos neste delta: nenhum.

- **C3-B1 fechado.** Em `Puller::ProcessSemaphoreTriggerMethod` a leitura da palavra vem depois de
  `DrainBack`. Tanto o probe `verify` quanto a leitura antiga da estatística `word_before` saíram.
  A política removida é rejeitada como desconhecida; o caminho drenado de produção permanece.
- **Fora do delta:** MD-B1 continua aberto. Pela decisão em `plan.md` 4, a foto fica padrão no `dev`;
  enquanto o bloqueio existir, uma promoção ao `main` usa `drain` por padrão.

**Rodou:** leitura do diff e busca por consumidores da política e dos contadores removidos.
**Não rodou:** suítes já registradas, Windows e jogo.

<!-- moved from docs/draw-path-plan.md -->

### 29.1 E1 entregue: o lado dos buffers por valor (planejador, 2026-11-18; `740cdd6f`..`1a67434a`; padrão `direct`)

- `video_core/buffer_commands.h` (puro): registro fixo de 48 bytes, 15 tipos (um por chamada do scheduler), área de
  payload, sem alocação por comando. O runtime do Vulkan grava no pacote dentro do escopo do draw e reproduz no fim
  do lado dos buffers, antes de alvos, descritores e do draw. **Portão no scheduler:** toda entrada que grava ou lê
  estado de gravação reproduz antes o pacote pendente, o que mantém a ordem do caminho direto.
- Ficam diretos, com o pacote reproduzido antes: reconstrução da tabela de quads e os passes de compute de índice.
- `staged` com `draw_sides=parallel` é recusado em voz alta e roda `direct`.
- `verify` compara, comando a comando, o pacote com o registro do caminho direto e grava o direto se diferir.
- **Rodou:** frame-stats 314 ×3, policy 92 ×6, back-stats 33 ×6; mutantes 28+4+5 mortos; msvc-check 0 achados (com
  `--all-lines` nas unidades do Vulkan). **Não rodou:** build real, jogo; `blit_image.cpp` e `vk_compute_pass.cpp`
  fora do msvc-check. **O que E2 ainda precisa:** vida de buffers e staging pelo tick do pacote, o portão virando
  passagem entre threads, um anel de pacotes, regra para os chamadores que ficaram diretos.

### 29.2 Rodada da E1 (planejador, 2026-11-18; build `9ebcd7b4`; `logs/2026-11-18-e1-9ebcd7b/`; sacada, `Aggressive`, uma partida por braço)

- **Compilou** (primeira compilação real das unidades do Vulkan da E1). **`verify`** (linhas coladas pelo usuário, log não
  guardado): 0 diferenças em 48 mil a 203 mil comandos/s; 1,4 a 1,5 comandos por draw; nenhuma reprodução antecipada.
- **Portão:** `staged` 52,0 ms, sem política 52,2 ms; trás ocupada 34,6 e 34,9 ms. Empate, dentro de ±1 ms. **E1 passa.**
- **Retirada (`performance-roadmap.md` 0):** "o `Conservative` custa ~6 ms ao antes". O antes em `Aggressive` neste lote
  também é 52 ms. A subida de 46 (`c2502df6`, sem mods) para 52 não está explicada: candidatos são os mods e as
  correções de 18/11. E o `macro_on_back=on` em `Aggressive` deu 45,3 ms (`080005`, build `c11d0ec2`): contra este
  antes seriam ~7 ms, entre builds, não A/B.
- **Sem o Max Resolution (`085937`, mesmo build, sem política; só o Dynamic FPS aplicado):** 49,4 ms contra 52,2 com
  ele: **o mod custa ~2,8 ms** (espera de outras threads pela GPU 16,2 contra 18,4 ms por quadro). Explica metade da
  subida; os outros ~3 ms (46,1 → 49,4) seguem sem causa: sobram o Dynamic FPS e as mudanças de 18/11. O Texture
  Pool x2 não estava instalado em nenhuma das partidas.

### 29.3 E2 entregue: a thread de render com todo draw emprestado (planejador, 2026-11-18; `6b69ae4a`..`256cc500`; `render_thread` padrão `off`; não rodou em jogo)

- **`macro_on_back` passa a padrão `on`** (`6b69ae4a`; A/B contra `off` devido antes do `main`).
- **Corte:** a chamada inteira de `RasterizerVulkan::Draw`, `DrawIndirect` e `DrawTexture` vai para `GPURender`
  (`render_thread.h`: anel SPSC de 64 pacotes por valor, empréstimo com espera, exceção relançada na trás). Cortar a
  partir do lado das texturas partiria `PrepareDraw` com travas tomadas numa thread e soltas na outra.
- **Identidade de thread:** `LentIdentity` leva os valores de thread da trás para a de render e os devolve
  (estatísticas, dono do composite, diagnóstico de listas); a de render se registra como thread do host.
- `verify` conta, em cada entrada do scheduler e em cada corpo de draw, quem rodou fora do dono (tem de dar 0).
  Recusado com `draw_sides=parallel`.
- **Rodou:** frame-stats 324 ×3 com TSan (20 mil pacotes, exclusão, parada com pendentes, exceção), policy 93 ×6,
  back-stats 34 ×6; mutantes 18+4+5 mortos; msvc-check 0 achados. O teste de estresse achou uma perda de despertar
  no anel (corrigida). **Não rodou:** build real, jogo; os 11 pontos reais de identidade só pelo gabarito puro.


<!-- moved from docs/draw-path-plan.md -->

### 29.4 E3 entregue; a E4 parou numa lacuna e segue como modo relaxado sob política (planejador, 2026-11-18; `b99d7706`..`b6678296`; padrão `off`; não rodou em jogo)

- **E3:** `render_view.h` (visão de registradores da render, deltas por palavra escrita, motivos de empréstimo,
  `PacketTicks`, `PostedEntries`); `render_thread=verify` mantém a visão e a compara com a engine em cada draw
  emprestado (3.584 palavras e as flags da render; tem de dar 0). Todo draw continua emprestado.
- **Entradas do rasterizador que tocam o que é da render** (clear, dispatch, queries, flushes, invalidações, fences,
  quadro): começam por `CatchUpRender`, antes de qualquer trava, em vez de emprestar. Na E3 nunca espera (contado).
- **Previsão da E4 por draw** (`ForecastDraw`, só em `verify`): a linha `Render thread` diz quantos draws poderiam
  ser postados e o motivo dos que não (indireto, índice inline, pipeline não pronto, mesh, texel buffer, condição,
  transform feedback). É o primeiro número a ler antes de cobrar o ganho da E4.
- **E4 não feita (lacuna):** a render lê memória do jogo (pools TIC/TSC, upload e criação de imagem, palavras de
  handle em `ConfigureImpl`) e a trás, correndo à frente, escreve antes (dados de uniforme, upload inline, DMA). A
  referência não fecha: guarda só páginas que já tinham imagem, shader ou pool, e conta o resto depois
  (`Check::TextureReadAhead`).
- **Decisão (regra nova de `AGENTS.md` 4, `plan.md` 4):** a E4 entra como **modo relaxado declarado**,
  `render_thread=on`: palavras de handle e entradas TIC/TSC do draw lidas na trás e mandadas por valor; guarda de
  escrita do fluxo em página que guarda ou guardou imagem (a render alcança antes); o que sobra (página que vira
  imagem para um draw ainda não tocado) é **contado** como leitura adiantada. Exato selecionável: `lent`, `off`.
  Derruba o padrão `on`: imagem errada num jogo de referência com o contador acima de zero na cena.
- **Rodou:** frame-stats 337 ×3 (TSan; modelo de 40 sementes, estresse de 5.000 deltas), back-stats 33 de 34 (a que
  falha, `cases.cpp:1333`, falha igual no `dev` anterior: conserto pedido à parte); mutantes 26+5+6 mortos;
  msvc-check 0 achados. **Não rodou:** build real, jogo.


### 29.5 Parecer dos diffs PD-2 E1–E3 sobre `f569d7f2` (revisor, 2026-11-18)

**Veredito:** E1 e E2 aprovadas no recorte entregue. E3 bloqueada. [B] aberto: PD2-E3-B1.

- **[B] PD2-E3-B1:** a visão não acompanha todas as escritas entre draws. `NoteHleMacroFields` marca
  `vertex_id_base` na entrada e na saída da macro. No laço de `HLE_MultiDrawIndexedIndirectCount::Fallback`,
  cada iteração atribui outro `base_vertex` diretamente e chama `DrawIndex`. O primeiro `PackRenderView`
  consome a marca e limpa `WrittenWords`; o segundo draw carrega o valor do primeiro na visão se o vértice
  mudou. `CatchUpRender` só resincroniza flags. Também faltam marcas de produtores diretos, por exemplo
  `ProcessFirmwareCall4` (`shadow_scratch[0]`), o incremento de `load_mme.start_address_ptr` e o ajuste AMD
  de `logic_op.enable` no próprio Vulkan. Fecha quando as escritas chegarem à visão na fronteira de cada
  draw, com um caso dirigido de dois draws HLE com bases diferentes e cobertura dos outros produtores.
  Em E3 o draw ainda usa a engine real; a falha demonstrada é da visão e do verificador.
- **[D] PD2-E1-D1:** se o executor lança depois de gravar parte do pacote, `Stager::Replay` deixa o
  pacote inteiro pendente. Se houver recuperação, o próximo replay pode gravar novamente o prefixo.
  A sonda reproduz isso; não identifiquei recuperação desse erro no Vulkan. Definir e testar essa
  fronteira antes de consumir pacotes fora do escopo atual. A rodada de E1 ficou em 52,0 contra 52,2 ms.
- **[D] PD2-E2-D1:** o anel e a devolução de identidade passaram nos modelos registrados. O mesmo draw
  é executado com o produtor estacionado; falta confirmar as identidades do rasterizador real na
  rodada do lote. `macro_on_back=on` no `dev` mantém o A/B devido antes do `main`.
- **[D] MD-D2 (antes MD-B1):** primeira escrita de draw e imagens continuam resíduos de visibilidade,
  sem caso observado em jogo. Com a regra nova, o parecer deixa de bloquear a fila por esses resíduos.
  `drain` é selecionável e o modo sai no log. `written_during_drain` cobre apenas páginas de buffer
  que ganham bit em leituras já drenadas; não conta acertos nem imagens. Para formalizar a mitigação,
  registrar em `plan.md` 4 o gatilho de retorno a `drain` (divergência de palavras ou efeito em jogo
  atribuível ao modo) e declarar esse ponto cego. A promoção continua com `drain` conforme a
  decisão já registrada; a virada desse padrão exige decisão e validação próprias.
- **Fora do diff:** E4 fica no pedido próprio.

**Rodou:** duas sondas C++ sobre os cabeçalhos reais (dois deltas e replay interrompido).
**Não rodou:** suites já registradas, Vulkan, Windows e jogo. Sem pedido de partida por etapa.


<!-- moved from docs/draw-path-plan.md -->

### 24.1 O que os recomps do mesmo jogo fazem (levantamento de leitura, 2026-11-16; Longshot `01d3ee79`, NX2navi `52569592`; relato de subagente, não conferido por mim)

Os dois recompilam o código do jogo e implementam a API NVN2 direto em Vulkan; não têm fluxo de comandos de GPU para
interpretar, então o custo de registrador que temos (23) não existe neles. O que serve aqui, como regra geral:

| Ideia deles | O que trocaria aqui | Onde entra |
| --- | --- | --- |
| argumento de draw escrito pela GPU fica na GPU: conversão na placa e `IndirectCount` | a leitura de volta das listas (8 esperas por quadro, item LW) | substitui o desenho de LW quando a lista só carrega contagens; pede leitura de `gpu-produced-data-plan.md` |
| passada só de estado, foto a cada N draws, e segmentos de ~160 draws gravados em paralelo | a fila de uma thread da trás | é a forma de PD-2; confirma a ordem PD-1 → PD-2 |
| esperar só o valor da escrita de volta que a CPU vai ler; terminar a espera do jogo antes do trabalho de fim de quadro | o acquire forçado (item AW) | AW ganha desenho a partir disso |
| escrita da GPU fica no espelho; a CPU traz no primeiro toque, por falha de página | os 13 MB/s de downloads | UM-3 muda de forma (`unified-memory-plan.md`) |
| laço de espera detectado e cedendo o núcleo | o núcleo 0 girando 8 milhões de vezes por segundo | sem item: aqui seria no tradutor de CPU |

**O que derruba uma hipótese nossa:** leitura direta da memória importada foi lenta nos dois (voltaram a espelhos):
UM-2 como "ligar direto" perde prioridade; H2 de `unified-memory-plan.md` fica como provavelmente falsa.

## 25. Rodada de `12bc77a3`: o draw em dois lados e o lote de registradores (planejador, 2026-11-16; `logs/2026-11-16-lados-12bc77a/`; uma partida de cada)

- **PD-0 e PD-1a (24, 24.3):** com `draw_sides=legacy` o draw é 0% divisível (escrita de flag compartilhada 34 mil/s,
  cache de buffers entrado do lado das texturas 13 mil/s); com `split`, **100% divisível**, 813.992 faixas de
  descritor conferidas sem nenhuma curta, longa ou não escrita, 0 conflito de flag, nenhum pipeline caindo no corpo
  antigo. Por draw, nível completo: texturas 2,55 µs, buffers 3,67 µs, resto 1,40 µs. Quadro igual nos dois (59,3 e
  58,6 ms). As duas capturas sem estatísticas mostram a mesma imagem, 24 e 23 FPS; **falta o usuário confirmar**.
- **RR1 (`ring_shortcuts`, 23):** 0 divergências em 1,55 milhão de classificações; o caminho curto pega 862 mil de
  2,0 milhões de escritas de macro por segundo e 100% das palavras de uniforme ficam fora do acumulador (os lotes de
  `FlushCaching` foram a zero). **Ganho em quadro: nenhum** (45,9 ms com e sem, nível 1; trás 31,8 contra 32,2 ms).
  **Retirada:** a hipótese de 23 de que o custo das escritas de registrador está no caminho por entrada.
- **FE com `gpu_written_lists=cut`:** 28 FPS na captura (era 7 FPS em `gpu-produced-data-plan.md` 15.21); o log
  `172739` tem erros `Unmapped Device ReadBlock` a comparar com uma partida sem `cut`.
- **Compute:** os dispatches são 0% divisíveis pelo mesmo motivo do draw antigo (o `Acquire` da fila no meio) e o
  lado dos buffers domina (10,9 µs de 12,2 por dispatch): paralelizar o compute não rende.

**Teto de PD-1b:** o lado menor, ~2,5 µs por draw × ~2.900 draws ≈ 7 ms por quadro no nível completo; menos sem
estatísticas e menos o repasse. O que vem a seguir, em ordem e com portões, está em `performance-roadmap.md`.

### 25.1 Respostas do usuário ao pedido de `performance-roadmap.md` 6 e o alvo (planejador, 2026-11-16)

- **Imagem de `oot-split` igual à de `oot-play`: sim** (usuário). Com 25 (100% divisível, 0 erro de faixa, 0 conflito
  de flag), `draw_sides=split` passa a padrão em `c8dfb952` (decisão vigente de `plan.md` 4: conferência com zero
  diferença liga por padrão no `dev`). Devidos antes do `main`: a imagem com `split` no FE, Bananza e Pokopia (cada
  partida comum do próximo build já a mostra) e o A/B contra `legacy`. **Derrubaria:** imagem diferente num desses
  jogos que volte com `EDEN_POLICY=draw_sides=legacy`.
- **FE com `cut`: imagem certa** (usuário). Vai ao dono do item (`gpu-produced-data-plan.md` 15.48: o padrão ainda pede
  a folhagem do Ocarina e o custo nos quatro jogos). Falta a partida `fe-play` com log para ver se os `Unmapped Device
  ReadBlock` de `172739` também aparecem sem `cut`.
- **Fritchii `v5.8.4` na sacada (captura do usuário, mesmo dia das nossas de 25):** 37 FPS, 27,54 ms, escala 1x,
  modo TV, com "Preparing shaders 8%" na barra (compilação em segundo plano, que pode baixar o número dele). É
  triagem (armadilha 1 do roteiro), não medida por CSV. As nossas, sem estatísticas: 23 e 24 FPS (~42 ms).
  **Alvo provisório: 1,2 × 37 ≈ 44 FPS, ~22,5 ms por quadro** (era ~49 sobre os 41 de um perfil antigo).
- **Leitura (hipótese, a conferir com o perfil de CPU):** a distância é ~15 ms por quadro. O Fritchii tem a mesma
  divisão em frente e trás (`findings.md`, linhas de EXP3 e EXP10), e a nossa trás fica ociosa ~14 ms por quadro
  (roteiro 2: frente parada esperando a placa 7 a 8,5 ms, frente sozinha 5 a 7 ms). A maior parte da distância
  deve estar no que serializa as duas threads, não no preparo do draw. O alvo (~22,5 ms) fica perto do piso sem
  draw nem compute (19,5 ms, registro 22): PD-1b sozinho não chega lá. Por isso o roteiro passa a pedir também
  um perfil do Fritchii no mesmo ponto, e a leitura das listas sem `Finish` (passo 4, LW) sobe de peso: é o que a
  referência faz (`Nx2ReadListCopy`, `gpu-produced-data-plan.md` 15.48 item 2) e nós não. **Derrubaria:** o perfil
  do Fritchii mostrar a trás dele ocupada perto dos 27 ms, ou o nosso mostrar a trás como o caminho crítico.
- Parte do quadro do Fritchii pode vir de remendo por título (EXP24 e EXP25, que não portamos: `findings.md`); a
  comparação mede o que temos de cobrir com regra geral, não o que ele faz de forma limpa.


<!-- moved from docs/draw-path-plan.md -->

### 29.7 Parecer dos deltas e da E4 sobre `339bbb63` (revisor, 2026-11-18)

**Veredito:** delta de E3 aprovado. E4 bloqueada. [B] abertos: PD2-E4-B1 a PD2-E4-B5.

- **PD2-E3-B1 fechado:** `PackRenderView` e `RenderViewState::Fill` usam `PackAtDraw` enquanto `hle_writing` está
  ativo. `NoteDirectWrite` anota os produtores listados em 29.5. O caso dos dois draws cobre a marca consumida
  pelo primeiro pacote, com mutante no segundo.
- **PD2-E1-D1 fechado no recorte da duplicação:** `Stager::Replay` descarta os comandos e o log direto ao lançar,
  e o caso de `Flush` verifica que o prefixo é gravado uma vez. **[D] PD2-E1-D2:** quando é o próprio `End` que lança,
  `Stager::open` continua ativo e `DrawCommandsScope::End` já marcou `ended`. Se o chamador recuperar a exceção,
  um `Emit` fora do draw pode entrar no pacote. Alternativa: fechar o escopo também nessa saída e cobrir `End`
  diretamente. A recuperação do erro nesse ponto do Vulkan permanece hipótese.
- **[B] PD2-E4-B1:** E e R usam o mesmo `StagingBufferPool` simultaneamente sob mutexes diferentes.
  Evidência: `vk_rasterizer.cpp:522` passa `staging_pool` aos dois runtimes. `TryPostDraw` configura buffers
  sob `buffer_cache.mutex` (1306) e `PlayDraw` configura texturas sob `texture_cache.mutex` (1368). Ambos podem
  chamar `StagingBufferPool::Request`, que altera cursores e listas de alocações sem sincronização própria
  (`vk_staging_buffer_pool.cpp:191`, `:244`). R também faz `BufferCommands::stats.Take()` pelo relatório, enquanto
  E pode atualizar o mesmo `Stats` no `Stager` (`back_thread_stats.cpp:279`, `buffer_commands.h:676`).
  **Fecha quando:** alocação e relatório têm propriedade ou sincronização definida, com uploads concorrentes
  e fechamento de uma janela de estatísticas cobertos pelo teste.
- **[B] PD2-E4-B2:** a fila pode travar com E à espera de R segurando o cache que R precisa. Evidência: o
  `Acquire` da fila de descritores em `ConfigureSplitImpl` (2260) pode chamar `Scheduler::WaitWorker` no estouro
  da fatia (`vk_update_descriptor.cpp:50`). `GateOnEngine` espera o último pacote com E ainda segurando `buffer_cache.mutex`. O `PlayDraw` desse pacote só termina depois de `gpu.TickWork` (1361), que pode executar `GPU::RequestFlush`
  (`gpu.cpp:646`) e entrar em `FlushRegion` para tomar o mesmo mutex (2115). `TickWork` também roda por comando na
  thread da GPU (`gpu_thread.cpp:91`, `:118`). Em `GPU::Impl::TickWork`, duas threads podem retirar callbacks
  seguidos e publicar a conclusão do segundo antes do primeiro (`gpu.cpp:317`). **Fecha quando:** o dreno é feito
  antes de adquirir travas que R requer, e os pedidos de sincronização têm um executor ordenado. Cubra estouro de
  descritores com callback de flush pendente e a ordem de conclusão de dois pedidos.
- **[B] PD2-E4-B3:** um tick de staging pode ser concluído antes de o último pacote que o usa gravar seus comandos.
  Evidência: `TryPostDraw` reserva e carimba staging em E, posta e libera `e_preparing`. `PlayDraw` chama `FlushWork`
  (1363) antes de `ReplayDetached`. Para o último pacote, `PostedPublished() == playing_packet`; o teste de 2955
  permite o submit, que sinaliza o tick anterior (`vk_scheduler.cpp:469`). `TryGetReservedBuffer` confia nesse tick
  para devolver a mesma alocação. Olhar `e_preparing` também deixa E começar a preparar depois da checagem.
  **Fecha quando:** staging e buffers preparados por E ficam vivos até a submissão que grava o último uso,
  inclusive quando R está no último pacote e decide submeter antes do replay. Cubra esse intercalamento.
- **[B] PD2-E4-B4:** depois de uma falha em E, R pode gravar de novo comandos do uso anterior do slot.
  Evidência: `TryPostDraw` zera `configured` e preserva `slot.cont.commands` (1298–1324). O pacote anterior
  continua lá porque `ReplayDetached` recebe `const Packet&` (`vk_buffer_cache.cpp:431`). Uma `Shader::Exception`
  antes de `Detach`, como a validação de VPRS (`vk_graphics_pipeline.cpp:591`), leva `PlayDraw` ao replay do pacote
  antigo (1390). Além disso, no caminho de falha, R escreve `native_execution_failed` no contexto compartilhado
  (`AttachViewEngine`, 1157; `PlayDraw`, 1396), lido em E por `DrawManager::ProcessDraw` e limpo por `GpuSplit`.
  **Fecha quando:** um slot que falha só pode expor comandos da sua geração, e a falha chega ao dono do contexto sem
  corrida. Cubra o reúso de um slot com comandos seguido por exceção antes de `Detach`.
- **[B] PD2-E4-B5:** a guarda prometida dos pools TIC/TSC tem buracos sem verificação e a mitigação ainda precisa
  de linha própria no plano. Evidência: `PostedDraws::NotePool` (490) conserva oito faixas para até 64 pacotes, de
  modo que um pool de pacote ainda pendente pode sair. O TSC de `ViaHeaderBinding` usa o limite do TIC em
  `TextureCache::SynchronizeDescriptors`, mas `TryPostDraw` registra o limite do TSC (1328). `OnPool`
  também compara endereços virtuais, sem reconhecer aliases da mesma página física. O alarme de `RegisterImage`
  observa páginas da imagem, sem observar as leituras TIC/TSC. **Fecha quando:** pools pendentes têm cobertura
  efetiva (inclusive TSC vinculado e aliases), ou o relaxamento adicional fica explícito e contado. Registrar a
  mitigação específica em `plan.md` 4 com a evidência, o exato selecionável e o gatilho de retirada.
- **[D] PD2-E4-D1:** `TryPostDraw` pode consultar o pipeline e recusar por mesh, tabela ou pipeline não pronto;
  `PrepareDraw` repete a busca no draw emprestado. A duplicação é verificável em 1277 e 928. Os motivos já são
  contados. Medir a contribuição na rodada do lote e reutilizar a busca quando seu resultado ainda for válido.
- **[D] PD2-E4-D2:** a leitura adiantada de imagem, os envios periódicos retidos e a falta de comparação do draw
  postado pelo `verify` seguem como limites de 29.6. Na invalidação, `WriteMemory`
  e `WriteMemoryWouldMark` operam sob `texture_cache.mutex` e usam os registros de imagens do cache.
  O risco de espera sob trava aparece no caminho do callback em PD2-E4-B2.
- **Fora do diff:** nada.

**Rodou:** leitura dos deltas, chamadores e casos registrados em 29.6. **Não rodou:** suites e mutantes já relatados,
Vulkan, build MSVC e jogo. A partida com `render_thread=on` fica pendente dos deltas.


<!-- moved from docs/draw-path-plan.md -->

### 29.9 Parecer dos deltas de E4 sobre `4b1c4243` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: PD2-E4-B1, B2, B3 e B5. B4 e PD2-E1-D2 fechados.

- **[B] PD2-E4-B1, tardio:** o pool de staging agora tem trava e a janela de `BufferCommands::Stats` é
  fechada em E ou com E em espera. A fila de descritores de compute continua compartilhada. E pode chegar a
  `QuadIndexedPass::Assemble` pela conversão de índices de quads (`vk_buffer_cache.cpp:1050`), enquanto R decodifica ASTC.
  Os dois recebem `compute_pass_descriptor_queue` (`vk_rasterizer.cpp:536`) e chamam `Acquire`/`Add*`
  (`vk_compute_pass.cpp:396`, `:677`). `Acquire` e `Add*` alteram os mesmos cursores, e `Acquire` pode realocar
  o payload. A trava do pool termina após a reserva de staging. **Fecha quando:** a fila tem um dono por vez
  durante toda a reserva e gravação e o payload dura até o consumo. Cubra conversão de índice com upload ASTC pendente.
- **[B] PD2-E4-B2:** tirar `TickWork` de R fecha o ciclo via callback de CPU. R ainda pode tomar `buffer_cache.mutex`
  em `PlayDraw → PrepareCounter → Drain → SignalFence → ShouldFlush` (`vk_query_cache.cpp:212`, `:534`,
  `fence_manager.h:322`). Simultaneamente E pode estar no estouro da fila de descritores, esperando R em
  `GateOnEngine` com o mesmo mutex tomado (`vk_rasterizer.cpp:1198`, `:1356`). A exclusão em `ExclusiveServer`
  também deixa uma janela entre soltar `sync_request_mutex` e liberar o servidor (`gpu.cpp:320`), na qual uma
  solicitação enfileirada pode perder seu único tick se houver dois chamadores. A sonda com o helper real confirmou
  o pedido pendente nessa janela. **Fecha quando:** o dreno de queries pode terminar com E esperando, e um tick
  concorrente que encontra o servidor ocupado garante a passagem do novo pedido. Cubra ambos os intercalamentos.
- **[B] PD2-E4-B3:** o envio periódico passou para depois do replay e o `SubmitGate` protege esse envio. O
  transcode ASTC chama `scheduler.Flush()` dentro da metade de textura (`vk_texture_cache.cpp:2151`), antes de
  `ReplayDetached` (`vk_graphics_pipeline.cpp:2558`). A pressão de consultas também pode chamar `scheduler.Finish()`
  em `PrepareCounter` antes da metade de textura (`vk_query_cache.cpp:237`). R passa pelo `GateOnEngine` sem
  essa checagem. O tick pode completar e liberar staging preparado por E para o mesmo draw ou um posterior.
  A deixa contada da preparação em E não cobre essas submissões em R. **Fecha quando:** todos os envios em R
  preservam o staging e os buffers até o último comando que os usa. Cubra ASTC ou pressão de queries antes do replay.
- **[B] PD2-E4-B5:** as marcas por página resolvem alias, expulsão e limite do TSC vinculado. A validade do cache
  de pools ainda falha em remapeamento. `NativeRemap` chama `Map` sobre o endereço anterior
  (`nvhost_as_gpu.cpp:573`). `PageTableOp` grava o novo endereço de dispositivo e só notifica mudança de tipo
  (`memory_manager.cpp:143`, `:157`). Um `Mapped → Mapped` pode manter a chave e deixar a página nova sem marca, sem
  contar `pool_unmapped`. Além disso, `UnmapMemory` roda em threads de serviço (`memory_manager.cpp:287`) e grava
  `pools.valid` sem sincronizar com `NotePools` (`vk_rasterizer.cpp:503`, `:520`, `:2674`). `CatchUpRender` sai fora
  de E. **Fecha quando:** a chave pertence a E e acompanha a geração do mapeamento, com caso de remapeamento
  mantendo tipo, base e limites seguido de escrita por alias. A linha de mitigação em `plan.md` 4 está presente.
- **B4 e PD2-E1-D2 fechados:** o reúso limpa o pacote, a render só reproduz a geração corrente e publica a falha
  para E. `Stager::End` fecha o escopo antes do replay que pode lançar.
- **[D] PD2-E4-D1, mantida:** a busca de pipeline duplicada continua para medir no lote. As deixas contadas de
  29.8 continuam visíveis na linha `Render thread`.
- **Fora do diff:** nada com efeito independente no veredito.

**Rodou:** leitura dos seis deltas, chamadores e casos relatados. Uma execução da sonda C++ da passagem do
`ExclusiveServer`, com um pedido pendente após o primeiro tick e atendido no segundo. **Não rodou:** suítes e
mutantes de 29.8 já registrados, build MSVC, Vulkan e jogo. A rodada com `on` aguarda os bloqueios.


<!-- moved from docs/draw-path-plan.md -->

### 29.8 Deltas de PD2-E4-B1 a B5 e PD2-E1-D2 (planejador, 2026-11-18; `1714f891`..`003e4524`; não compilou no MSVC nem rodou em jogo)

- **B1 (`1714f891`):** com `on`, o pool de staging toma o próprio mutex em `Request`, `FreeDeferred` e `TickFrame`
  (`SharedGuard`; nos outros modos, um teste de bool). O relatório de estatística roda na trás, dona dos contadores.
- **B2 (`516c4960`):** draw postado não roda `gpu.TickWork` na render; a trás roda depois de postar, sem trava. A
  render não toma a trava do cache de buffers em draw postado. Pedidos de sync têm um servidor por vez
  (`ExclusiveServer`), conclusões na ordem da fila. O travamento em si não tem teste direto; a ordem tem.
- **B3 (`64574a52`):** o envio periódico da render fica no fim de `PlayDraw`, depois do replay e da gravação, só
  quando nada foi postado depois; `SubmitGate` o separa da preparação da trás. **Deixa contada:** a trás chegando
  ao scheduler dentro da própria metade ("E at the scheduler while preparing"). `PacketTicks` segue não ligado.
- **B4 (`dae59b55`):** os comandos de um slot têm geração (`SlotCommands`): o reúso limpa, a render só recebe os do
  próprio pacote. A falha na render vira contador atômico; quem escreve `native_execution_failed` é a trás.
- **B5 (`9f55d006`):** pools TIC/TSC guardados por página de dispositivo (alias é a mesma página), marcas que não
  saem, remarcadas a cada troca de pool e depois de `UnmapMemory`/`ModifyGPUMemory`; TSC com o limite do TIC sob
  `ViaHeaderBinding`. **Deixa contada:** página de pool não mapeada na hora da marca ("pool pages unmapped when
  guarded"); mitigação em `plan.md` 4.
- **PD2-E1-D2 (`003e4524`):** `Stager::End` fecha o escopo antes do replay. **PD2-E4-D1 não feito** (busca de
  pipeline em dobro no draw emprestado; medir na rodada).
- **Rodou:** frame-stats 352 ×3 (TSan: 200 mil pedidos concorrentes ao pool, dois servidores de sync, portão de
  envio), back-stats 34 ×6; 10 mutantes novos mortos; msvc-check 0 achados, também com `--all-lines` em 5 unidades.
  **Não rodou:** build real, jogo, policy (não tocado); os intercalamentos de B2, B3 e B5 em código não puro.

### 29.11 Parecer dos segundos deltas de E4 sobre `05376485` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: PD2-E4-B2, B3 e B5. B1 fechado.

- **PD2-E4-B1 fechado:** `TryPostDraw` empresta quads, quad strips e índices de 8 bits que o dispositivo não
  lê diretamente. Isso cobre `QuadIndexedPass`, a tabela de quads e `Uint8Pass`, que podiam alcançar a fila
  de descritores de compute em E durante um upload de R. O VMA usa a própria sincronização sob `on`, e a
  fila de descritores de draw alcança R antes do estouro. Esse fechamento cobre a propriedade dos objetos.
- **[B] PD2-E4-B2:** a regra deixa uma espera da mesma família fora da própria metade. Depois de postar,
  `TryPostDraw` encerra `prepare` e chama `FlushStorageWrites` sob `buffer_cache.mutex`
  (`vk_rasterizer.cpp:1417`, `:1423`). Para armazenamento agrupado gravável com fallback de cópia,
  `FlushStorageWrites` chama `PreCopyBarrier → Scheduler::Record → GateOnEngine` (`vk_buffer_cache.cpp:949`,
  `:257`). E espera R com o mutex. R pode precisar do mesmo mutex no dreno de queries via
  `PrepareCounter → Drain → SignalFence → ShouldFlush`, como em 29.9. O alarme consulta `Preparing()` e
  fica em zero nessa espera. A passagem de `ExclusiveServer` relê a fila após liberar o servidor e fecha
  o pedido perdido de 29.9 na saída normal. **Fecha quando:** qualquer espera por R, inclusive o scatter,
  ocorre sem a trava de buffers. O alarme deve observar a trava real. Cubra scatter com dreno de query pendente.
- **[B] PD2-E4-B3:** o teto protege contra reúso prematuro. A espera sob pressão pode ficar sem progresso
  mesmo com R em dia. `MultiRangeBufferCache::Get` pode chamar `RetireEntry` dentro da metade E. Com a fila
  de retirados no limite, `RetireEntry` repete `Wait(oldest)` e `DrainRetired` (`vk_multi_range_buffer.cpp:171`,
  `:248`). Se `oldest == Cap()`, `Wait` pode concluir o tick na GPU e `CappedTicks::Free` ainda exige `tick < Cap()`
  e `CatchUpRender` não publica novo teto enquanto `Preparing()` está ativo (`render_thread.h:626`,
  `vk_rasterizer.cpp:1158`, `vk_scheduler.h:273`). A sonda confirmou três esperas completas sem liberar a
  retirada. **Fecha quando:** devolver de `Wait` garante progresso ao consumidor do teto. A saída por dreno
  ou empréstimo precisa acontecer antes de entrar na metade com trava. Cubra pressão de retirados com tick no teto.
- **[B] PD2-E4-B5:** a geração elimina a escrita compartilhada na chave e detecta remaps concluídos antes da
  marcação. A regra ainda deixa um remap da mesma família passar entre `RefreshPools` e a consulta das páginas
  da escrita em `GuardStreamWrite` (`vk_rasterizer.cpp:1247`, `:1254`). Um remap move um pool retido de A para B
  após a atualização e antes de E escrever por um alias já mapeado para B. `Mapped → Mapped` pode dispensar
  `ModifyGPUMemory` (`memory_manager.cpp:145`). R tem um pacote pendente que lê o
  pool pelo endereço virtual. A marca ainda cobre A, sem `pool_unmapped` ou `pools dropped` para esse caso.
  A sonda com `MapGeneration`, `PoolSet` e `Marks` confirmou a falta da marca e sua recuperação na próxima
  atualização. **Fecha quando:** a tradução que decide a guarda fica estável até a escrita ou E drena R antes de escrever. Cubra o remap nesse intervalo com alias de B já mapeado.
- **[D] PD2-E4-D1, mantida:** medir a segunda busca de pipeline na rodada do lote. As deixas de pools não mapeados
  ou expulsos seguem contadas. Alinhar a linha do plano com o relatório atual: o contador geral de E no scheduler
  durante preparação foi substituído pelo alarme de espera sob trava.
- **Fora do diff:** nada com efeito independente no veredito.

**Rodou:** leitura dos quatro deltas e seus chamadores. Duas sondas C++ em uma execução usaram os helpers reais
com finalização de GPU e tradução de páginas simuladas. **Não rodou:** suítes e mutantes de 29.10 já registrados,
build MSVC, Vulkan e jogo. A rodada com `render_thread=on` aguarda os deltas.


<!-- moved from docs/draw-path-plan.md -->

### 29.10 Segundos deltas de PD2-E4-B1, B2, B3 e B5: regra estrutural por item (planejador, 2026-11-18; `e281c588`..`52ccd8dc`; não compilou no MSVC nem rodou em jogo)

- **B2 (`e281c588`):** a trás não espera a render dentro da própria metade (onde segura `buffer_cache.mutex`):
  espaço da fila de descritores conferido antes (`Fits`; sem espaço, alcança a render sem trava, contado), pacote
  de comandos cheio cresce em vez de reproduzir, conversão de índice emprestada. **Alarme, tem de dar 0:** "E waited
  for R holding a cache lock". `ExclusiveServer::ServeUntilEmpty` olha de novo depois de soltar o servidor.
- **B1 (`6f095088`):** tabela de dono de cada objeto que os dois runtimes recebem (no relato; scheduler, filas de
  descritores, passes de compute, caches, alocador). Motivo novo de empréstimo: conversão de índice (quads, índice
  de 8 bits sem suporte), o único uso de passe de compute pela trás. Com `on`, o VMA é criado com as próprias travas.
- **B3 (`90820bd3`):** `CappedTicks`: com `on`, um tick só conta como concluído abaixo de um teto publicado quando a
  render tocou tudo o que foi postado e a trás não preparava; vale para qualquer envio (periódico, ASTC, `Finish`
  de queries). Custo possível: outras threads veem a conclusão mais tarde, até o teto seguinte.
- **B5 (`52ccd8dc`):** `PoolSet` remarca as páginas dos pools sempre que a geração de mapeamento do gerenciador de
  memória anda (todo `Map`, `MapSparse`, `Unmap`); outras threads só movem a geração. **Deixas contadas:** página
  de pool não mapeada na marca; além de 8 pools distintos o mais antigo deixa de seguir remapeamento ("pools dropped").
- **Rodou:** frame-stats 355 ×3 (TSan), back-stats 34 ×6; 13 mutantes mortos; msvc-check 0 achados, também com
  `--all-lines` em 7 unidades. **Não rodou:** build real, jogo; as regras de posição no código (nada de espera na
  metade, tabela de donos, espera limitada da trás) não têm teste direto: o alarme cobre a primeira numa partida.

### 29.12 Terceiros deltas de PD2-E4-B2, B3 e B5 (planejador, 2026-11-18; `bdb8e41d`, `a9e531e3`; não compilou no MSVC nem rodou em jogo)

- **B2 (`bdb8e41d`):** `CacheLockMark` segue cada trava de cache de `vk_rasterizer.cpp` (48 pontos) e toda espera
  pela render consulta a trava real (`NoteWaitInsideHalf`), não mais `Preparing()`. O scatter de storage alcança
  a render sem trava antes de `FlushStorageWrites` (contado). Alarme "E waited for R holding a cache lock", 0.
  **Deixa:** trava nova sem o marcador só se pega em revisão.
- **B3 (mesmo commit; não deu para separar barato):** `Scheduler::Wait` com tick no teto chama `ProgressCap` (a
  trás fora da preparação e a render em pacote emprestado publicam o teto); o que não move o teto é contado
  ("waits that could not move the cap", 0). Dentro da metade, a retirada do multi-range no limite vai para uma
  lista de transbordo em vez de esperar ("storage retirements deferred"). Sem mutante de `Scheduler::Wait` (não
  compila no harness); só o modelo.
- **B5 (`a9e531e3`):** `GuardStreamWrite` lê a geração de mapeamento antes de `RefreshPools` e depois da busca da
  página; se andou ou está ímpar (remap em curso), alcança a render antes da escrita ("guard retried after a
  remap"). **Deixa declarada:** a janela entre a segunda leitura e a cópia em si, sem caso em jogo.
- O contador "E at the scheduler while preparing" de 29.8 não existe mais: virou o alarme de espera sob trava.
- **Rodou:** frame-stats 367 ×3 (TSan), back-stats 35; 3 mutantes novos mortos; msvc-check 0 achados, também com
  `--all-lines` em 5 unidades. **Não rodou:** build real, jogo.


<!-- moved from docs/draw-path-plan.md -->

### 30.1 Parecer do C-3 relaxado sobre `1b08f48a` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: C3-B1 e C3-B2.

- **[B] C3-B1:** o contador e o `verify` não bastam para a leitura concorrente. `DecideWithoutDrain` chama
  `ReadWordWithoutCaches` antes do dreno nos dois modos (`puller.cpp:122`, `:157`, `:474`). O `atomic_ref`
  protege apenas a leitura. Um release QMD na trás pode publicar a mesma palavra sem passar pelas notas da
  frente (`kepler_compute.cpp:176`, `query_cache.h:254`). A publicação usa `memcpy` e a carga não compartilha
  sua sincronização. O teste de página escrita pela GPU cobre escritas do buffer cache. Essa publicação ocorre fora dele. A leitura de
  um valor antigo e a suposição de monotonicidade podem ser relaxadas. Uma corrida de dados C++ viola
  `AGENTS.md` 5.2, inclusive em `verify`, que só compara depois. **Fecha quando:** a frente lê apenas bytes
  com publicação compatível ou drena antes desse acesso. Cubra QMD pendente nas duas políticas.
- **[B] C3-B2:** uma nota pode afirmar uma liberação em outro endereço de dispositivo. `OnBack` enfileira
  o endereço virtual, e `NoteReleaseForAcquires` traduz no momento da nota (`puller.cpp:85`, `:449`).
  `CounterReport` traduz de novo quando executa (`query_cache.h:290`). Se o VA da liberação passar de A para B
  nesse intervalo, um acquire feito por alias de A ainda acha a nota e `noted` retorna atendido. Esperar a
  posição da fila só confirma que o release para B foi executado. A sonda com `ReleaseNotes` e `Decide`
  confirmou o aceite nesse modelo de remap. **Fecha quando:** a nota só autoriza o acquire se a tradução usada
  pelo release for válida para ele, com teste de alias da página antiga após remap e controle sem remap.
- **[D] C3-D1:** o limite de 1 ms e os contadores continuam úteis para medir atraso e mudanças do valor em jogo
  após fechar a fronteira de memória. O padrão `drain` e o opt-in estão registrados.
- **Fora do diff:** o `command-list-harness` já consta quebrado no relato de 30.

**Rodou:** leitura dos quatro commits, chamadores e casos registrados. Uma sonda C++, com tradução simulada.
**Não rodou:** suítes e mutantes já relatados, MSVC, Vulkan e jogo. As rodadas de `verify` e `noted` aguardam os deltas.

### 29.13 Parecer dos terceiros deltas de E4 sobre `1b08f48a` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] abertos: PD2-E4-B2, B3 e B5.

- **[B] PD2-E4-B2:** o scatter agora alcança R fora da trava e o alarme acompanha o mutex. A regra ainda não
  cobre a sincronização do próprio buffer. Em precisão `Accurate`, `FindBuffer` chama `SynchronizeBufferWrites`
  para um buffer existente (`buffer_cache.h:2309`). A metade E usa esse caminho ao preparar segmentos de storage
  (`buffer_cache.h:1432`) sob `buffer_cache.mutex`. Se o tick ocupado chegar ao teto, `Scheduler::Wait` chama
  `ProgressCap → CatchUpRender`. Se R estiver no dreno de queries, ele precisa do mesmo mutex. O marcador registra
  a espera. A chamada continua até a espera bloqueante. **Fecha quando:** a sincronização de buffer em `Accurate` chega à espera sem o
  mutex ou o draw é emprestado antes de tomá-lo. Cubra buffer com escrita pendente e R no dreno de queries.
- **[B] PD2-E4-B3:** adiar a retirada sob pressão elimina o laço anterior. A regra nova ainda publica um teto
  cedo demais: `ProgressCap` toma `PostedPublished() == PlayingNumber()` como prova de empréstimo
  (`vk_rasterizer.cpp:1216`). A mesma igualdade vale no último draw postado. `PlayDraw` chama
  `PrepareCounter` antes do replay. Sob pressão, `PrepareCounter` chama `Finish`, que submete e chama `Wait`
  (`vk_query_cache.cpp:237`, `vk_scheduler.cpp:84`). `ProgressCap` pode publicar o tick aberto seguinte e `Wait`
  submetê-lo antes do replay. A sonda com `CappedTicks` liberou o tick antigo nessa ordem. **Fecha quando:**
  R só publica tendo concluído os comandos que usam todos os ticks cobertos. Distinga pacote emprestado do
  último postado e cubra `Finish` no último postado antes do replay.
- **[B] PD2-E4-B5:** a janela depois da segunda leitura pode ficar como **[D] PD2-E4-D3**, resíduo declarado da
  política opcional. O contador atual só observa remaps durante a checagem. Há um erro independente na checagem:
  `MapGeneration` começa em 1 e soma um na entrada e um na saída (`map_generation.h:35`, `:63`). `GuardStable`
  aceita somente pares (`render_pages.h:104`). Assim, uma geração estável ímpar drena a cada guarda, e um remap
  em andamento pode passar como estável. A sonda com os dois helpers reais confirmou as duas direções.
  **Fecha quando:** a guarda reconhece estado estável conforme o produtor da geração. Cubra valores lidos de
  `MapGeneration` antes, dentro e depois do remap. A evidência de B5 não se reduz à janela declarada.
- **[D] PD2-E4-D1, mantida:** medir a segunda busca de pipeline na rodada do lote.
- **Fora do diff:** nada com efeito independente no veredito.

**Rodou:** leitura dos dois deltas e seus chamadores. Duas sondas C++ em uma execução, com helpers reais e
submissão simulada. **Não rodou:** suítes e mutantes já registrados, build MSVC, Vulkan e jogo. A rodada
com `render_thread=on` aguarda os bloqueios.


<!-- moved from docs/draw-path-plan.md -->

### 29.14 Quartos deltas de PD2-E4-B5, B3 e B2 (planejador, 2026-11-18; `9b7257a4`, `7a23c4d1`, `a71c5dc7`; só testes dirigidos, a pedido do usuário)

- **B5 (`9b7257a4`):** `MapGeneration::Stable` fica junto do produtor (estável é ímpar); `GuardStable` o chama. A
  janela depois da segunda leitura é a deixa PD2-E4-D3.
- **B3 (`7a23c4d1`):** `RenderCap` guarda estado explícito: `LentBody` no corpo emprestado e `Played::Done` depois
  de o draw ser gravado; a render só publica teto num corpo emprestado ou no último postado já reproduzido. Um
  `Finish` antes do replay cai no alarme "waits that could not move the cap".
- **B2 (`a71c5dc7`):** motivo novo de empréstimo "accurate buffer sync": com fences em `Accurate` (a mesma
  configuração que `FindBuffer` lê), todo draw é emprestado, e `on` vira `lent` na prática, contado. Esperas
  alcançáveis na metade da trás sob trava, levantadas por leitura: fila de descritores (alcança antes), sync de
  buffer (emprestado), conversão de índice (emprestado), tabelas de handle em buffer (emprestado), retirada do
  multi-range (adiada), scatter (alcança antes). Espera nova só se pega pelo alarme.
- **Rodou:** só os casos novos (`[render-pages-b5]`, `[render-cap-b3]`, `[render-lend-b2]`) e os controles das
  tags tocadas; mutantes 4+3+1 mortos; msvc-check 0 achados nos arquivos tocados. **Não rodou:** as baterias
  inteiras de frame-stats e back-stats (dispensadas pelo usuário nesta rodada), build real, jogo.


<!-- moved from docs/draw-path-plan.md -->

### 29.15 Parecer dos quartos deltas de E4 sobre `3fe66cc2` (revisor, 2026-11-18)

**Veredito:** aprovado para validação no Windows. [B] abertos: nenhum.

- **PD2-E4-B2 fechado:** `TryPostDraw` classifica `Accurate` antes de configurar sob `buffer_cache.mutex`.
  `LendDraw` alcança R antes de emprestar e espera o retorno com E parada. O caso dirigido cobre a classificação
  e o motivo contado. O restante do caminho de scatter permanece coberto pela espera fora da trava.
- **PD2-E4-B3 fechado:** `ProgressCap` usa o estado explícito de `RenderCap`. `PrepareCounter` roda dentro de
  `Played` antes de `Done`, então `Finish` durante a preparação do último draw postado já não certifica o tick
  como concluído para o staging. `LentBody` só é instalado depois de E alcançar R. A submissão periódica continua
  depois dos comandos do pacote, sob `SubmitGate`. O teste dirigido cobre a diferença entre postado antes do
  replay, postado concluído e emprestado.
- **PD2-E4-B5 fechado:** `GuardStable` consulta `MapGeneration::Stable`, e o caso usa gerações reais antes, durante
  e depois da mudança. **[D] PD2-E4-D3 mantida:** o remap posterior à segunda leitura segue como resíduo declarado.
  O contador de tentativas refeitas cobre a janela entre leituras.
- **[D] PD2-E4-D1, mantida:** medir a segunda busca de pipeline na rodada do lote.
- **Fora do diff:** nada com efeito no veredito.

**Rodou:** leitura dos três deltas, integração e casos dirigidos relatados. **Não rodou:** casos e mutantes já
registrados, baterias inteiras dispensadas, build MSVC, Vulkan e jogo. A rodada com `render_thread=on` pode seguir
com os dois alarmes em zero. O modo continua opcional.


<!-- moved from docs/draw-path-plan.md -->

### 29.6 E4 entregue e deltas de PD2-E3-B1 e PD2-E1-D1 (planejador, 2026-11-18; `001ae46e`..`eecaf223`; `render_thread` padrão `off`; não compilou no MSVC nem rodou em jogo)

- **`render_thread=on` (relaxado, declarado em 29.4):** draws simples (indexado ou de array, pipeline pronto, corpo
  `split`, handles como elementos simples) são postados; a trás corre à frente. Implica `draw_sides=split` e
  `buffer_commands=staged`. Recusado com `draw_sides=parallel` e no driver proprietário da AMD (roda `off`, com log).
- **Trás:** `FlushCaching`, pipeline, motivos de empréstimo, captura das palavras de handle, lado dos buffers com os
  comandos destacados no pacote, atualização da visão. **Render:** lado das texturas, replay dos comandos, descritores,
  estado dinâmico, queries, gravação. A render lê uma segunda `Maxwell3D` por canal, alimentada pelos deltas da E3.
- **Emprestado, contado por motivo:** `DrawTexture`, indireto, índice inline, pipeline não pronto, mesh, texel
  buffer, tabelas de handle (arrays de uniforme de 16+ elementos, tabelas em buffer, registros: **os arrays grandes
  do FE ficam aqui**), condição, transform feedback, diagnóstico. Clears, queries, fences, dispatch e fim de quadro
  continuam alcançando a render antes (E5).
- **Deixas declaradas, com contador na linha `Render thread`:** leitura adiantada (imagem registrada sobre página
  escrita depois do pacote; log nas 8 primeiras); guarda de escrita do fluxo ("caught R up", "ahead of R");
  `PacketTicks` **não ligado**: a render segura o envio periódico enquanto a trás prepara ou está à frente ("R
  submissions held"; se for alto e o quadro piorar, é o primeiro suspeito). Dreno da frente espera tudo o que foi
  postado (conservador). `verify` só confere o caminho emprestado; draw postado não é comparado.
- **PD2-E3-B1 (`85b865db`):** enquanto um programa HLE roda, todo pacote anota de novo os campos dele; a chamada de
  firmware, o ponteiro de carga de macro e o ajuste AMD de `logic_op` anotam a palavra. Caso dirigido de dois draws
  HLE com bases diferentes; o mutante que tira a anotação falha no segundo. `verify` teria mostrado "words > 0".
- **PD2-E1-D1 (`e461f071`):** replay que lança descarta o pacote (contado) e a exceção segue; teste e mutante.
- **Rodou:** frame-stats 345 ×3 (TSan: marcas de página concorrentes, terceira thread drenando com 20 mil pacotes),
  back-stats 34 ×6, policy 93 ×6; mutantes 33+6+7+3+6 mortos; msvc-check 0 achados, também com `--all-lines` nas seis
  unidades. **Não rodou:** build real, jogo, 3 mutantes novos de política. **Riscos da primeira partida
  (hipótese):** ordem de travas numa escrita da trás com `texture_cache.mutex` tomado; invalidação da trás lendo a
  visão enquanto a render a atualiza; busca de pipeline em dobro no draw que acaba emprestado.



<!-- moved from docs/draw-path-plan.md -->

### 30.2 Deltas de C3-B1 e C3-B2 (planejador, 2026-11-18; `33602697`, `7a22b546`; só testes dirigidos, a pedido do usuário)

- **C3-B1 (`33602697`):** a frente não lê mais a palavra do semáforo antes do dreno, em `noted` nem em `verify`.
  Só uma liberação anotada na fila responde: valor que basta passa sem dreno; valor curto não atende; sem nota,
  drena (motivo novo "no queued release"). Converter os escritores para escrita atômica não coube: vários publicam
  por `memcpy` no cache de queries e a CPU do jogo também escreve essas palavras. Saíram a resposta "met from
  memory", os tipos `wrong`/`decreased` do verify e o contador de leituras com trabalho na fila. **O 30 acima fica
  corrigido nisto.** Efeito esperado (hipótese): ganho menor que o do 30; a linha `Acquire answer` diz quanto sobra
  ("met by a queued release" contra "no queued release").
- **C3-B2 (`7a22b546`):** cada nota leva o espaço de endereços e a geração de mapeamento usados pela liberação; o
  acquire só a aceita no mesmo espaço e com a geração igual e estável. Senão drena ("other space", "mapping moved").
- **Rodou:** `[acquire-answer]` 11 casos (`-O1` e TSan), o caso do back-stats, 28 mutantes das linhas tocadas
  mortos, msvc-check 0 achados nos arquivos tocados. **Não rodou:** baterias inteiras (dispensadas pelo usuário),
  command-list-harness (quebrado no `dev`), build real, jogo.

### 30.3 Parecer dos deltas do C-3 sobre `3fe66cc2` (revisor, 2026-11-18)

**Veredito:** `noted` bloqueado. [B] aberto: C3-B2. `verify` aprovado para a rodada de diagnóstico.

- **C3-B1 fechado:** `DecideWithoutDrain` consulta tradução, bits e notas nos acquires novos e nos polls. A leitura
  do semáforo ocorre no caminho drenado, também em `verify`. A nota curta continua usando a válvula e a ausência
  de uma nota drena, incluindo o caso QMD do teste dirigido.
- **[B] C3-B2:** o delta recusa um remap já visível quando a frente lê a geração. A nota pode continuar autorizando
  um acquire pela página antiga se o remap ocorrer depois dessa leitura e antes da tradução do release na trás.
  `DecideWithoutDrain` lê uma vez (`puller.cpp:137`) e `PassesWithoutDrain` aceita com os dados capturados (472).
  A chamada enfileirada leva o VA (439–444) e `CounterReport` o traduz quando executa (`query_cache.h:290`).
  Mesmo com a geração estável até o aceite, um remap posterior pode levar o release para B. A fila só garante que
  o release roda antes dos comandos que seguem. A sonda com `ReleaseNotes`, `MapGeneration` e `Decide` confirmou
  `MetByQueued` para A e `Unlanded` quando a publicação simulada cai em B. No controle com a decisão depois do remap,
  o delta drena. **Fecha quando:** aceitar a nota garante que o release pendente publica na palavra que autorizou
  o acquire, ou a frente espera e valida a publicação antes de liberar o canal. Cubra remap após a decisão e antes
  da tradução no back, com alias da página antiga e controle sem remap.
- **Fora do diff:** nada com efeito no veredito.

**Rodou:** leitura dos dois deltas e uma sonda C++ com os helpers reais e publicação simulada. **Não rodou:**
casos dirigidos já relatados, baterias inteiras dispensadas, MSVC, Vulkan e jogo. `verify` só compara após o dreno
nos dois pontos de entrada e pode medir `unlanded`. A rodada de velocidade em `noted` aguarda C3-B2.

### 30.4 Segundo delta de C3-B2 (planejador, 2026-11-18; `614f5bea`; só testes dirigidos)

- **Regra:** com notas e split ativos, a frente traduz o endereço da liberação uma vez, antes de enviá-la, e a trás
  publica nesse endereço de dispositivo (`RasterizerInterface::QueryAtDevice`, `QueryCacheBase::CounterReportAt`),
  sem traduzir de novo. A nota num endereço D passa a significar que a liberação pendente escreve em D; um remap
  depois da resposta não a desvia. É o ponto em que o caminho de uma thread já traduzia. Liberação sem nota
  (`drain`, split parado, endereço não traduzido) segue como antes. A conferência de geração de 30.2 fica como
  guarda extra.
- **Rodou:** `[acquire-answer]` 12 casos (`-O1`, TSan), 3 mutantes novos mortos (um reproduz a sonda do revisor),
  msvc-check 0 achados nas linhas mudadas. **Não rodou:** `CounterReportAt` e a ligação no puller não têm harness
  (só msvc-check); baterias inteiras, build real, jogo.


<!-- moved from docs/draw-path-plan.md -->

## 14. MD: leituras de memória de macro sem o dreno (planejador, 2026-11-15; desenho próprio, em rascunho; a versão anterior está no registro)

Direção do usuário (2026-11-15): desenho próprio, sem seguir os forks; eles e os logs servem de leitura. A referência
(Fritchii `v5.8.4`, `FrontDmaRead`) descreve o mesmo problema ("the front and the back took turns") e não é copiada:
lá a frente consulta caches com a trás rodando, o que aqui não se faz (`AGENTS.md` 4).

**Problema (verificado no código, medido em 7.5):** a macro nativa lê memória por FIFO DMA e a frente faz
`split.Drain` antes de **cada** leitura (`Maxwell3D::FrontRunMacro`, `memory_read`): ~1.250 por quadro no Ocarina. O
valor exato de uma leitura é o da memória do jogo depois de (a) tudo o que foi mandado antes ter rodado na trás e
(b) os caches terem descarregado o que guardam da faixa.

**Mecanismo (rascunho de desenho para o revisor; classe contrato: split e comandos).** Só a frente decide, com dados
dela e com dois números que a trás já publica sem trava (`consumed` do anel e a geração do mapeamento).
1. **Posição:** cada entrada mandada tem posição (`GpuSplit::CommandCapturePosition`).
2. **Escritas anotadas, com faixa em endereço de dispositivo:** palavra de upload de uniforme (com o valor) e report
   (16 bytes no endereço do report). **Escritor sem faixa:** qualquer outra entrada que a tabela de 14.2 classifique
   como escrevendo memória do jogo ou fazendo um cache descarregar nela (outros motores, upload inline, chamadas
   adiadas), mais dispatch de compute. Mudança de mapeamento (`MemoryManager::CommandMapGeneration` diferente da que
   a foto guardou) e espera de nível de host (`wait_for_idle`, entrada de lista com bit de sync) derrubam todas as
   fotos.
3. **Foto por página de dispositivo:** numa leitura que drena, a frente (com a trás parada, como hoje) descarrega as
   páginas inteiras lidas, buffers e reports pendentes, lê, e guarda a página com a posição e a geração do
   mapeamento. Tabela pequena de tamanho fixo; sem lugar, não guarda.
4. **Leitura seguinte, na ordem:** página sem foto, geração diferente, escritor sem faixa ou dispatch desde a foto,
   ou escrita anotada sobre as palavras lidas que não seja upload cobrindo todas: caminho de hoje (dreno, descarga,
   foto nova). Todas as palavras cobertas por uploads anotados desde a foto: o valor vem dos uploads. Nada disso: lê a
   memória do jogo direto (`ReadBlockUnsafe`), sem dreno.
5. **Draws não derrubam a foto.** Argumento: no hardware a macro lê quando o processador de comandos passa por ela,
   sem esperar o pipeline dos draws anteriores; o que um shader escreve só é garantido à macro depois de uma espera
   de nível de host, e essa derruba as fotos (item 2). O dreno de hoje entrega à macro dado mais novo do que o
   hardware garante. **É hipótese sobre o hardware**: fica dita aqui para o revisor e o usuário decidirem; a
   conferência do item 6 mede o caso em jogo.
6. **Política L4** `macro_memory_reads = drain | verify | snapshot`, experimento declarado com padrão `drain` (nada
   muda). `verify`: decide como `snapshot`, mas no acerto também drena, descarrega e relê, usa as palavras drenadas
   (o jogo se comporta como em `drain`) e conta quantos acertos teriam dado palavras diferentes, com linha de log
   limitada. `snapshot`: o mecanismo. Linha de estatística com leituras, acertos, encaminhadas e faltas por razão.

**Classes de entrada, fechadas com a tabela de 14.2 (planejador, 2026-11-15):**
- **Escrita anotada com faixa:** palavra de upload de uniforme (com o valor; encaminhável); report do 3D (16 bytes);
  semáforo do puller que escreve (`ProcessSemaphoreTriggerMethod` com `WriteLong` e `ProcessSemaphoreRelease`: 4 ou
  16 bytes no endereço do semáforo, que a frente tem nos registradores do puller).
- **Escritor sem faixa (derruba todas as fotos):** entrada para motor que não é o 3D nem o compute; `launch_dma` e
  `inline_data` do 3D; o `upload_state.FlushPartial` adiado do compute; mudança da geração do mapeamento; espera de
  nível de host (`wait_for_idle` do 3D e do puller, `NoteListCut`).
- **Dispatch (derruba todas as fotos, nesta etapa):** entrada para o motor de compute.
- **Não derruba:** draws (item 5) e as chamadas adiadas que só fazem cache descarregar (`FlushRegion`, fim de lista,
  fences: acquire, increment, `RefCnt`). Argumento: a foto descarregou as páginas inteiras; dado de GPU novo nelas só
  nasce de dispatch (derruba), de report (anotado byte a byte) ou de draw (item 5), e descarregar não cria dado novo.
- Só o motor 3D lê memória em macro (`KeplerCompute` não tem leitura); as fotos são do estado da frente do 3D.

**Donos, threads, lifetime, erro.** Todo o estado é da frente (posições, tabela de escritas, fotos), nasce e morre com
o estado da frente do motor 3D e é limpo quando o split para. A frente não consulta cache nem scheduler fora da
leitura que drena. Leitura fora de faixa mapeada: como hoje (falha da macro). W1 e P0 não são tocados.

**O que não muda:** o que uma leitura drenada devolve; as outras razões de dreno (acquire, fence, lista); os caches.

**Testes:** o núcleo de decisão é o cabeçalho puro de 14.1, estendido (mutações: ordem das razões, foto não refeita,
encaminhar com palavra descoberta, geração ignorada, espera de host ignorada); caso de sequência com oráculo "o que a
leitura sem dreno devolve é o que a drenada devolveria" num modelo de memória com uploads, reports e dispatch.

**Medida e aceite (Windows):** Ocarina na sacada com `verify`: zero palavras diferentes e a taxa de acerto; depois
`snapshot` contra `drain`: FPS, cauda, drenos de `macro memory` por segundo, imagem (oclusão por objeto: objetos que
somem ou piscam seriam o sintoma). Os outros três jogos com `verify`. **O que derrubaria:** diferença no `verify`;
objeto piscando com `snapshot`; taxa de acerto baixa.

**O que os logs guardados da referência mostram (medido por ela; `logs/2026-11-12-noite-23e3908/anexo-fritchii-v5.8.4-gpu-profile.txt.gz`,
Ocarina na vista da cabana, 41 a 42 FPS, ~1.780 draws por quadro):** 1,03 milhão de leituras de macro sem dreno contra
105 mil drenadas (91% sem dreno; faltas: 74 mil por compute ou cópia, 17 mil por escrita anotada, 13 mil sem faixa);
a frente dela espera a trás em leitura de macro 3,2 mil vezes/s (136 ms/s), contra 22,9 mil/s e 322 ms/s aqui. A
trás dela fica ~85 a 90% ocupada (846 ms/s de trabalho), isto é, o quadro de 24 ms é quase só a trás: frente e trás
trabalham juntas. Por draw, tudo somado, a trás dela gasta ~11,5 µs; a nossa, sem estatísticas, ~10 µs na sacada. **A
diferença contra a referência não é mais o custo por draw: é a sobreposição.** Se MD levar o quadro do Ocarina a
perto do trabalho da trás (~32 ms na sacada com `cut`), são ~30 FPS no lugar de 20 (teto, hipótese).

A especificação da simulação MD-0 está no registro, rótulo 14.1.

O relato da simulação MD-0, com a tabela de chamadas adiadas e a lista de métodos 3D classificados (primeira versão
de ED), está no registro, rótulo 14.2; a especificação dela, no rótulo 14.1.

### 14.4 Fotos sem a geração global, e `snapshot` como padrão (planejador, 2026-11-16; desenho fechado)

**Problema (medido, 15):** das ~2 mil leituras/s que ainda drenam no Ocarina, ~1,4 mil são "map generation". A geração
é um contador global: `MemoryManager::Map`, `MapSparse` e `Unmap` (só os três; `memory_manager.cpp`) sobem 2 por
mudança, chamados pelos ioctls de `nvhost_as_gpu.cpp` (levantamento de 2026-11-16, verificado). Qual ioctl dá ~700
mudanças/s é hipótese (`NativeRemap` por entrada).

**Fato que resolve (verificado em `macro_read_sim.h` `Tracker` e `macro_read_md.h` `AnswerRead`):** a foto é uma marca
de validade por página de **dispositivo** ("a memória do jogo desta página está em dia com a GPU até a posição P"), e
o acerto lê a memória na hora (`ReadUnsafe`). O mapeamento só entra na tradução do endereço da GPU para a página de
dispositivo, e as escritas anotadas já são guardadas por endereço de dispositivo. Mudar o mapa não muda o conteúdo de
página nenhuma.

**Mecanismo:** a foto deixa de guardar a geração e passa a guardar só o id do gerenciador (um canal continua sem
valer para outro). O memo de tradução de `Mechanism::DeviceAt` continua com a geração inteira, lida antes da
caminhada (o protocolo de `map_generation.h`): geração nova custa uma caminhada da tabela, não um dreno. Leitura cuja
página da GPU passou a apontar para outra página de dispositivo cai na foto dessa outra (ou em "no snapshot").

**O que fica relaxado (hipótese declarada):** escrita anotada pelo mapa de quando foi mandada e executada pela trás
depois de um remapeamento do mesmo endereço cairia noutra página sem a frente saber. A geração global cobria isso por
acaso. Não é exposição nova: a trás traduz na execução **tudo** o que desenha, então um jogo que remapeia sob comando
em voo já quebra vértice, textura e uniforme. **Derrubaria:** diferença no `verify`.

**Padrão:** `macro_memory_reads=snapshot` passa a ser o padrão no `dev` (evidência: `verify` com 0 palavra diferente
em 21 mil leituras/s no Ocarina, 15; decisão do usuário de 2026-11-16 em `plan.md`). `drain` e `verify` continuam
selecionáveis. Devido antes do `main`: `verify` nos outros três jogos e o A/B. **Voltaria a `drain`:** objeto
piscando ou sumindo, diferença no `verify` em qualquer jogo.

**Testes:** foto sobrevive a uma mudança de geração que não mexe na tradução (acerto); tradução mudada lê a foto da
página nova, nunca a da antiga; memo sem a geração (mutação) entrega tradução velha e o teste cai; o oráculo aleatório
de `macro_read_md.cpp` com remapeamentos continua sem diferença.


<!-- moved from docs/draw-path-plan.md -->

## 26. PD-1b: o lado das texturas numa thread auxiliar (planejador, 2026-11-16; desenho fechado; classe contrato; revisão em lote)

**Base:** levantamento por subagente do estado que o lado das texturas toca em `ConfigureSplitImpl` (sobre `4f481714`;
relato não guardado). Conferi no código os quatro pontos que mudam o desenho: (1) rascunhos `static thread_local` do
corpo `split` (`views`, `samplers`, `compact_*`, `sampler_memo`, `pre_steps`, `buffer_texture_bytes`) escritos no
pré-passo e lidos no lado das texturas: noutra thread seriam outra instância, e o `sampler_memo` sem `Reset` daria
sampler velho sem erro; (2) a trás pega `buffer_cache.mutex` e `texture_cache.mutex` juntos durante o draw inteiro
(`RasterizerVulkan`, antes de `Configure`); (3) o upload acelerado do cache de texturas lê a memória do jogo pelo
caminho seguro, que chama `FlushRegion` e pega `buffer_cache.mutex`: na auxiliar seria um impasse com a trás girando na
junta; (4) `Scheduler::EndRenderPass` mexe no cache de queries e no estado do scheduler. Além disso (relato, não
conferido linha a linha): o pool de staging, o `BlitImageHelper` e as passadas de compute (ASTC) são compartilhados e
só a trás pode usá-los. Medido em 25: o lado das texturas chama o scheduler 0,15 vez por draw parado (0,24 a 0,40 em
carga); ~94% dos draws não chamam nada que seja só da trás.

**Mecanismo:**
1. **Contexto por draw:** os rascunhos `thread_local` do corpo `split` viram um objeto da trás passado por referência ao
   lado das texturas (o legado e o compute ficam como estão).
2. **Auxiliar:** uma thread por thread de trás, criada no primeiro draw `parallel` e encerrada com o rasterizador. Uma
   vaga de trabalho só: a trás publica o draw (contador de sequência atômico), faz o lado dos buffers e gira na junta
   até a auxiliar marcar o fim. Entre draws a auxiliar gira por um tempo curto e depois dorme (`atomic::wait`);
   dormir por draw custaria mais que o ganho (acordar leva microssegundos). Ela ocupa um núcleo enquanto há draws.
3. **Portão "só da trás":** um `thread_local` diz que a thread é a auxiliar. Toda entrada que só a trás pode usar
   verifica e, na auxiliar, **pede à trás e espera**: `Scheduler` (todo `Record`, `RequestOutsideRenderPassOperationContext`,
   `RequestRenderpass`, `Flush`, `Finish`, `EndRenderPass`), `StagingBufferPool`, `BlitImageHelper`, as passadas de
   compute e o pool de descritores delas, e `RasterizerVulkan::FlushRegion` (e as outras entradas que a memória chama no
   caminho seguro). A trás, depois do lado dos buffers, atende os pedidos em ordem até a auxiliar terminar. O pedido roda
   na trás, sob as travas dela, com o **overlay de flags do lado das texturas** como o atual. Efeito: num draw que pede,
   o resto do lado das texturas espera o lado dos buffers acabar (fica em série, correto); nos outros, os lados correm
   juntos. O portão é um teste de `bool` por chamada no caminho comum.
4. **Cursor de descritores por lado:** o lado das texturas escreve a sua faixa por um escritor próprio (mesma forma das
   chamadas `Add*` que `PushImageDescriptors` usa), sem tocar o cursor da fila.
5. **Flags e exceção:** a auxiliar instala o overlay do lado das texturas como o seu atual; exceção na auxiliar é
   guardada e relançada na junta, depois do lado dos buffers (nunca aplica flags fora da junta).
6. **Estatísticas:** na auxiliar, `BackStats::Mark` e as sondas de lado não escrevem (o tempo do lado das texturas
   entra no do lado dos buffers, e a espera na junta ganha um marco próprio). Com as sondas de lado (`Draw sides`) ou a
   conferência de faixas ligadas, `parallel` roda em série como `split`, contado.
7. **Travas:** a trás continua pegando as duas travas para o draw inteiro; a auxiliar roda sob essa posse, sem pegar
   trava. Substitui a frase do contrato de 24 "cada lado só pega a própria trava".
8. **Ordem das gravações:** num draw que pede, o que o lado das texturas grava fica depois do que o lado dos buffers
   gravou (em `split` era antes). **Hipótese:** não é observável, porque os lados tocam recursos disjuntos e o estado
   ligado sobrevive ao fim de passada. Conferência: a imagem.

**Política:** `draw_sides = legacy | split | parallel`, padrão `split`. **Linha `Draw sides parallel`** (nível 1):
draws em paralelo, draws com pedido à trás e pedidos por tipo, draws em série por motivo, espera da trás na junta e
giro da auxiliar, em µs por draw.

**Testes:** a vaga e o portão num cabeçalho puro (`video_core/draw_side_worker.h`), com casos de duas threads (ordem
dos pedidos, valor de volta, exceção relançada na junta, encerramento com a auxiliar dormindo e girando) no
`frame-stats-harness` ou num novo, com mutações (pedido atendido fora de ordem, junta sem esperar, exceção perdida).
Política no `policy-harness`. `msvc-check` nos `vk_*`. O resto só compila no Windows.

**Portão (`performance-roadmap.md` 5, passo 1):** esperado −4 a −6 ms por quadro no nível 1 (hipótese). Menos de 2 ms,
travamento ou imagem diferente: fica opcional e o roteiro segue. **Derrubaria o desenho:** pedidos à trás em muito mais
que ~6% dos draws na sacada (então o lado das texturas não é independente na prática), ou a espera na junta perto do
tempo do lado dos buffers.

### 26.3 O perfil de CPU do Fritchii na sacada (planejador, 2026-11-16; `logs/2026-11-16-fritchii-perfil/`; um perfil)

- **Trás do Fritchii:** ocupada 87% de um núcleo (872 ms/s); a ~35 FPS (o usuário, de memória), ~24,9 ms por quadro, e
  ociosa ~3,7. Por função (inclusivo, ms por quadro): `RasterizerVulkan::Draw` ~13,3 (`ConfigureImpl` ~7,6);
  `Maxwell3D::CallMethod` ~16,5 (com os draws); o resto do laço da trás ~7,9.
- **Frente do Fritchii:** 94,5% de um núcleo; `Drain` 22% (~6 ms por quadro esperando a trás), macro JIT 14%.
- **Nós na sacada (`194041`, nível 1):** trás ocupada 31,8 ms e **ociosa 13,9 ms** por quadro; frente esperando a trás
  22 ms por quadro.
- **Leitura (medido de um lado, hipótese no outro):** a maior diferença é a trás parada (~10 ms por quadro a mais que a
  dele), não o custo do draw (ele ~13,3 ms por quadro de draw, nós ~15 a 17). Confirma 25.1: o caminho é o passo 4
  (o que faz a frente parar a trás: listas, acquire forçado, drenos). Para comparar função por função falta um perfil
  nosso **na sacada, no build atual**: o de 12/11 é na saída da cabana e de um build antigo.
- **Interferência declarada:** o Fritchii ainda pré-compilava shaders (4 threads `VkPrecompile`, ~1,4 núcleo); a
  máquina tinha 8,2 de 16 núcleos lógicos ocupados.



<!-- moved from docs/draw-path-plan.md -->

### 29.16 Parecer sobre `843d909a` e quintos deltas de E4 (revisor pelo usuário, planejador; 2026-11-18; `81ff3b9`..`2626d6b`; só testes dirigidos)

Parecer (revisor, levado pelo usuário; verificações dirigidas com trechos do código real, Vulkan simulado; efeito em
jogo não validado), conferido pelo planejador no código, e o que entrou:

- **PD2-E4-B6 [B], primeiro Clear com alvo antigo:** antes do primeiro `Lend`/`Post`, `OnLender()` era falso e
  `CatchUpRender` saía sem `SyncViewEngine`; o cache de texturas lê a engine de visão desde `AttachViewEngine`.
  **Delta:** `Channel::AdoptLender` no `BindChannel` do rasterizador (a thread que faz o bind é a que desenha:
  `Scheduler::BindChannel` adia o bind para a trás do split). Caso `[render-lender]`.
- **PD2-E4-B7 [B], último draw gravado e não enviado:** `MaybeSubmitAfterPlay` segurado (E entre o `Post` e
  `prepare.End()`, ou pacote posterior) não contava o draw; com `draw_counter` em 0, `FlushCommands` saía antes de
  `RecordedSinceSubmit`. **Delta:** o envio segurado conta o draw (R é dono do contador enquanto toca; E só o lê depois
  de alcançar R). Fiação no rasterizador, sem caso na nuvem.
- **PD2-E4-B8 [B], terceira thread no scheduler com R ociosa:** a conferência só contava com R tocando um pacote.
  **Delta:** em `on`, conta toda entrada de quem não é E nem R, desde que E seja conhecida; alarme na linha
  `Render thread` ("third thread"), com nome e entrada no log. A corrida em si (o `Composite` por ação de syncpoint)
  continua a do inventário 7.8 (`backlog.md`), também em `off`; medido antes: `Composite off-owner: 0` no FE e no
  Ocarina (`gpu-contract-inventory.md` 7.8). **Sai** do modo `on` com o contador acima de zero numa cena.
- **[D] PD2-E4-D4, `WaitListCut` sem a espera da render quando a trás já passou o corte: mantida.** Motivo (leitura,
  hipótese): o que a frente lê depois do corte é memória escrita pela CPU da trás (já rodou) ou pela GPU (exige uma
  espera de fence, que na trás alcança R pelo portão do scheduler); a gravação em R não escreve memória do jogo. Cai com
  divergência de palavras de command list (`cut`) em `on` atribuível ao corte.
- **[D] PD2-E4-D5, banco de queries concluído recusado sob o teto: corrigida.** Os bancos são carimbados por quem grava,
  no momento em que grava: `IsDead` usa `Scheduler::IsFreeOnDevice` (a resposta do dispositivo, sem teto). Igual a
  `IsFree` fora de `on`. Sem caso na nuvem.

**Rodou:** `[render-thread]` 21 casos e a bateria de frame-stats (374 casos) em O2, TSan e ASan; mutantes
`third-includes-lender`, `third-only-while-playing`, `third-without-lender`, `adopt-no-identity`,
`adopt-not-published`, `lend-not-published` mortos; msvc-check 0 achados (também com `--all-lines` em
`vk_rasterizer.cpp` e `vk_query_cache.cpp`). **Não rodou:** a fiação de B6, B7 e D5 (rasterizador, scheduler e cache de
queries não têm harness), build MSVC real, jogo.

### 29.17 Parecer dos quintos deltas e sexto delta de B6 a B8 (revisor pelo usuário, planejador; 2026-11-18; só testes dirigidos)

**Parecer sobre `1c5bc80` (revisor):** B6 a B8 continuam bloqueados. Quando a GPU passa os métodos à `GPUBack` sem
trocar de canal, `GPU::BindChannel` pula o bind: a thread nova fica sem a identidade de E até o primeiro draw. E, com o
bind forçado por outro canal, a thread antiga continua reconhecida como E (`thread_local` por thread). Os dois casos foram
confirmados em teste dirigido. Fecha quando E acompanhar a troca de thread, inclusive com o canal igual.

**Delta (planejador):** E é um token por canal (`Channel::AdoptLender` guarda o `Detail::ThreadToken` da thread, que
nunca se reusa): marcar uma thread desmarca a anterior. O split chama `RenderThread::TakeDrawThread` onde a thread dos
métodos muda: no início da `GPUBack` e na frente depois do `join` (fora do fim de sessão); o rasterizador instala o
gancho com a thread de render e o tira no destrutor. O bind continua marcando. A passagem é ordenada pela criação da
thread e pelo `join`, então o estado de E (`next_number`) vai junto. Caso novo `[render-lender]` com frente, trás e
volta no mesmo canal.

**Rodou:** frame-stats 375 casos em O2, TSan e ASan; a bateria inteira de mutantes do `render_thread.h` (o contrato do
header mudou), com os 9 das linhas tocadas mortos; um sobrevivente anterior a este delta (`capped-unstamped-not-free`,
também em `1c5bc80`: o caso só perguntava o tick 0 com o teto desarmado) morto com uma checagem a mais; back-stats; msvc-check 0 achados (`--all-lines` em `vk_rasterizer.cpp`
e `gpu_split.cpp`). **Não rodou:** a chamada no `gpu_split.cpp` e a instalação no rasterizador (sem harness), build MSVC
real, jogo.


<!-- moved from docs/draw-path-plan.md -->

### 3.4 Os princípios do texto aplicados aos itens de agora (planejador, 2026-11-15; pedido do usuário)

O emulador não escolhe a cena nem a ordem: o jogo manda os comandos. Cada princípio entra onde muda custo ou risco
medido, e a tabela diz também onde **não** entra.

| Princípio | Onde entra | O que fica de fora, e por quê |
| --- | --- | --- |
| Dados contíguos (DOD) | tabelas de tamanho fixo e mapeamento direto no que roda por draw ou por escrita: escritas anotadas e fotos de MD, espelho de E2a, palavras de descritor por array em DT, blocos importados de UM como (índice, offset) | um ECS geral: não há entidades para compor, o estado é o do hardware emulado |
| Alocadores próprios | **FA (item novo):** arena por quadro para os temporários por draw da trás (o perfil mostra ~2% da trás no alocador do sistema no Ocarina e ~1% zerando vetores no FE); pool por pipeline para os sets de DT | trocar o alocador global |
| Tarefas em paralelo | compilação de shaders e decodificação de texturas, que já são tarefas; preparar draws em paralelo só depois que o draw for um pacote imutável e a trás voltar a ser o limite | paralelizar a aplicação de comandos: a ordem é do hardware |
| Handles com geração | blocos importados de UM e sets guardados de DT referidos por índice e geração; os caches continuam donos (DP1 quando um consumidor precisar) | geração em todo slot agora: custa em todos os caminhos sem consumidor que a use |
| Fronteira imutável entre simulação e renderização | a frente é a simulação do processador de comandos, a trás é a renderização: o anel é o instantâneo. MD formaliza o que a frente pode ler (só o que é dela e o que a trás publica sem trava); a regra "a frente não consulta caches" é esse princípio | triple buffering de quadro: o jogo já controla o seu |
| Contratos conferíveis | os modos `verify` de E2a e de MD e as conferências de UM-2 rodam só quando pedidos; `ASSERT` de desenvolvimento nos invariantes novos | — |
| Grafo declarativo de leituras e escritas | **ED (item novo): toda entrada do anel declara o que escreve** (faixa conhecida, sem faixa, só cache, nada). A tabela de 14.2 é a primeira versão; MD decide dreno por ela, UM decide o que precisa de cópia por ela, e as barreiras do Vulkan passam a sair dela em vez de serem postas à mão por caminho | reordenar passes: a ordem dos comandos é exata (3.3) |
| Passo de tempo fixo | — | não se aplica: o tempo é do jogo; a apresentação já é desacoplada |
| Degradação com fallback | caminho de cópia de hoje quando o import de UM falha ou a faixa não é elegível; view nula tipada; draw recusado com contador | falha silenciosa: toda queda para o fallback é contada (`AGENTS.md` 5.1) |
| Orientado a dados | escolhas na L4 (`EDEN_POLICY`) e perfis por título como dado; classes de entrada de ED como tabela, não como `if` espalhado | — |
| Sistemas sem estado | núcleo puro com o estado entregue por parâmetro e testado sem backend (`macro_read_sim.h`, `held_write_answer.h`, `draw_path_stats.h`): é a forma de todo item novo | recarga de módulo em execução |
| RHI enxuta | o que é do Vulkan fica no adaptador (3.1, 3.2): handles, pools, import de memória; o núcleo fala em faixas e índices | um segundo backend novo |

## 20. Fila depois da rodada dos tetos (planejador, 2026-11-16)

O que 19 mudou: a ordem passa a ser guiada pelo piso de 27,8 ms e pelas esperas síncronas da placa, não pelo custo
do draw na trás. Os rótulos 16, 17 e 18 foram para o registro.

### 20.1 ID: invalidação quieta sem as travas (desenho fechado em 2026-11-16; classe contrato; revisão em lote)

**Problema (medido, 19):** 60 mil lotes/s de `FlushCaching` e 177 mil invalidações/s de upload inline pegam
`texture_cache.mutex` e `buffer_cache.mutex` e não mudam nada.

**Mecanismo:** um mapa de bits atômico, 1 bit por página de dispositivo, "invalidar esta página não faz nada".
`RasterizerVulkan::InnerInvalidation` e a invalidação de `AccelerateInlineToMemory` consultam o mapa antes das
travas; todas as páginas com o bit: voltam sem travar. Senão, o caminho de hoje, e no fim ligam o bit das páginas
que a classificação de ID-0 (já sob as travas) deu como quietas. **Todo ponto que arma uma página desliga o bit
antes de ler a memória do jogo para a cópia do cache:** registro de buffer, sincronização que limpa a marca de CPU,
marca de escrita da GPU, registro e rastreio de imagem, registro de shader, registro de query. Escrita do jogo só
deixa a página mais quieta.

**Ordem que garante (a conferir na revisão):** quem escreve a memória e depois lê o bit, contra quem desliga o bit
e depois lê a memória: pelo menos um vê o outro. **Conferência:** com estatísticas completas, o atalho também roda
a classificação sob as travas e conta divergência. **Risco:** ponto de armar esquecido é dado velho em silêncio; a
lista sai das quatro consultas de ID-0, e a conferência é o que a prova em jogo.

**Ganho esperado:** ~3,5 ms por quadro de CPU da trás e 240 mil aquisições de trava por segundo a menos, que as
threads do jogo também disputam. A trás ocupada é caminho crítico (21), então conta em quadro (hipótese até medir).

## 23. As esperas da placa e as escritas de registrador, por dentro (planejador, 2026-11-16; levantamento por subagente sobre `6ce84b5e` e os logs de 22; conferido por amostragem; tabelas completas no relato, não guardadas)

**Esperas (corrige 22):** das 13,4 ms por quadro de "outras threads esperando a placa", ~10,6 são a
`GPUFencingThread`, uma thread auxiliar; só parte disso segura alguém. O que **segura a frente com a trás parada**:

| Espera | Por quadro | O que entrega | Grau |
| --- | --- | --- | --- |
| `Scheduler::Finish` na leitura de lista escrita pela GPU (`DmaPusher::ProcessGpuWrittenEntry` → `RasterizerVulkan::ReadGpuWrittenList` → `DownloadBufferMemory`) | 8,1 vezes, 2,8 ms | ~58 bytes de argumentos de draw por espera; cada `Finish` submete e espera **tudo** o que foi gravado até ali | medido |
| acquire nativo forçado (`ForceFencesForAcquire`, `native_acquire_fences=force`) | ~4,6 vezes, 4 a 5 ms | 13 MB/s de downloads de buffer que o jogo lê e as queries; nunca satisfaz o próprio acquire | medido no nível completo; hipótese no nível 1 |

A soma "trás ocupada + esperas = quadro" de 21 e 22 fecha em parte por coincidência: a trás fica parada 14 ms por
quadro, dos quais ~7 a 8,5 são essas duas esperas e o resto é a frente trabalhando sozinha. A referência (Fritchii)
copia a página da lista logo depois do dispatch que a escreve e espera só o tick dessa cópia, não um `Finish`.

**Escritas de registrador (nível completo, que infla o custo por entrada):** 2,28 milhões de entradas/s de 3D fora
do que disparam, 63 ns cada, 8,4 ms por quadro. As maiores: report por draw (`report_semaphore.query`, 45 mil/s a
628 ns: monta um `std::function`, pega `cache_mutex`); palavras de uniforme (`const_buffer.buffer`, 319 mil/s a
~73 ns, cada uma com tradução de endereço e entrada no acumulador de invalidação); `render_enable.mode` (43 mil/s a
338 ns, chama `FlushCaching`); `draw.begin` (253 mil/s, 99% repetindo o valor); endereço e tamanho do uniforme (398
mil/s a ~34 ns, armazenamento puro). Toda escrita de macro passa por chamada virtual, shadow, três tabelas de
flags e dois `switch`, mesmo quando o método não executa nada; as escritas fora de macro já têm um caminho curto
(`method_sink`).

**Itens que saem daqui:**

| Item | Ideia | Teto por quadro (hipótese) |
| --- | --- | --- |
| RR1 | escritas de registrador 1: escrita de macro que não executa nada pelo caminho curto que a de fora de macro já usa; palavra de uniforme com a tradução guardada e sem acumular invalidação de página quieta; report sem alocação | ~3 ms |
| LW | leitura de lista sem `Finish`: a trás copia as páginas de lista conhecidas logo depois do dispatch que as escreve, a frente espera só esse tick (porte próprio do Fritchii; mexe no consumidor `cut` de `gpu-produced-data-plan.md`) | ~2,5 ms |
| AW | acquire forçado: saber o que os 13 MB/s de downloads são e se dá para esperar só o tick deles | até ~4 ms; sem desenho |

**Tamanho do problema:** sem draws e sem dispatches o quadro ainda tem 19,5 ms (22). Os cortes listados aqui e em
20 somam uns 8 a 10 ms de 45. Para passar muito de 30 FPS nesta cena o preparo de draw (17 ms) precisa da reescrita
em paralelo; 60 FPS aqui não sai de uma lista de cortes.

## 24. A reescrita: o draw em paralelo (planejador, 2026-11-16; decisão do usuário: "pode partir pra reescrita"; desenho de contrato, revisão em lote)

**Por quê (22, 23):** o quadro do Ocarina é a trás ocupada (31 ms) mais as esperas que param a frente (7 a 8 ms).
Na trás, 17 ms são preparo de draw e 10 ms são escritas de registrador, as duas numa thread só, sem ponto quente.
Lista de cortes não chega: sem draw e sem dispatch o quadro ainda tem 19,5 ms. O que muda a conta é a trás deixar
de ser uma fila de uma thread.

**Forma final (os princípios de 3.4):** a frente já é a dona dos registradores (`FrontState`) e roda as macros. O
que sai dela passa a ser **dado**, não chamada: blocos de estado e, por draw, um pacote imutável. A trás vira dois
trabalhos que não se tocam, cada um com o seu cache e a sua trava: o lado das **texturas** (handles, views, alvos,
descritores de imagem) e o lado dos **buffers** (storage, vértice, índice, uniformes). Eles só se encontram na
gravação, que continua em ordem.

**Etapas, cada uma mensurável sozinha e desligável por política:**

| # | Etapa | O que muda | Teto na trás (hipótese) |
| --- | --- | --- | --- |
| PD-0 | medida: o draw de hoje já se divide? | cada lado marca a thread com o lado em que está; toda entrada do outro cache, do scheduler e da fila de descritores conta por sítio. Só estatística | 0; decide PD-1 |
| PD-1 | os dois lados em paralelo dentro do draw | uma thread auxiliar faz o lado das texturas enquanto a trás faz o dos buffers; faixas de descritores pré-calculadas por pipeline; gravações de cada lado em lista própria, juntadas em ordem fixa antes do registro do draw; draw com dependência cruzada roda em série e conta o motivo | ~5 a 6 ms |
| ST-1 | estado como dado | a frente manda as escritas de registrador que não executam nada em blocos; a trás aplica num laço (valor, shadow, flags), sem chamada por escrita. RR1 item 1 é o primeiro degrau | ~4 a 6 ms |
| LW | lista da GPU sem `Finish` (23) | cópia logo depois do dispatch, espera só do tick dela | ~2,5 ms de espera |
| PD-2 | pacote de draw e segunda thread de recursos | o draw para de ler `maxwell3d->regs` na resolução: lê o pacote. Só depois de PD-1 e ST-1 medidos | a decidir |

**Contrato de PD-1 (o que não pode ser violado):**
- Cada lado só entra no próprio cache e só pega a própria trava. Os registradores são só leitura durante o draw
  (a trás não aplica entradas enquanto prepara).
- Nenhum lado grava no scheduler nem na fila de descritores compartilhada: grava na lista e na faixa dele. A junta
  é um ponto só, na trás, em ordem fixa (texturas, depois buffers), antes de `ConfigureDraw`.
- A thread auxiliar é da trás: nasce e morre com ela, não tem fila própria, só o draw corrente; a trás espera por
  ela girando. Nada de trava nova: o repasse é um par de atômicos.
- O que cruza os lados não é paralelizado: buffer de textura, barreira depois de cópia, laço de realimentação,
  mudança de reescala, qualquer coisa que PD-0 contar. Esses draws seguem pelo caminho de hoje, contados por motivo.
- Política `draw_sides = serial | parallel` (padrão `serial` até PD-0 dar zero cruzamento nos quatro jogos).

**O que derrubaria:** PD-0 mostrar cruzamento na maioria dos draws; o repasse custar mais do que o lado menor
(~2 µs por draw); a máquina sem núcleo livre (hoje 6,1 de 8 ocupados, um deles o jogo girando em espera).

**Expectativa, dita antes de medir:** trás de 31 para ~19 a 21 ms com PD-1 e ST-1; com LW, quadro perto de 28 a
30 ms no nível 1 (hipótese). É ~35 FPS, não 60. PD-2 é o que vem depois, se os números pedirem.

### 24.3 PD-1a: o draw reordenado em dois lados, ainda numa thread (planejador, 2026-11-16; desenho fechado; classe contrato)

O relato de PD-0 (24.2) achou, só lendo o código, os cruzamentos que impedem o paralelo hoje. PD-1a tira cada um
**sem criar thread**: o draw passa a ser pré-passo, lado das texturas inteiro, lado dos buffers inteiro e junta. A
imagem tem de ficar igual, e a linha `Draw sides` tem de passar a dar ~100% divisível. Só então PD-1b liga a thread.

| Cruzamento (24.2) | O que PD-1a faz |
| --- | --- |
| fila de descritores com um cursor, lados alternando por estágio | o pipeline calcula uma vez as faixas de cada lado por estágio; `Acquire` no pré-passo; cada lado escreve só nas suas faixas |
| download de tabela em buffer feito do lado das texturas (`prepare_buffer_table`, `single_record`) | vai para o pré-passo, antes dos dois lados |
| `maxwell3d->dirty.flags` escrito pelos dois lados (mesma palavra) | cada lado acumula as flags que quer ligar ou limpar numa máscara própria; a junta aplica |
| buffer de textura (view de um lado, binding do outro) | o draw com buffer de textura segue pelo caminho de hoje, contado |
| `PostCopyBarrier` e `any_buffer_uploaded` | vão para a junta |
| pool de staging e scheduler compartilhados | em PD-1a ficam como estão (uma thread); PD-1b dá lista e faixa de staging por lado |

Política `draw_sides = legacy | split` (padrão `legacy` até a imagem ser conferida no Windows; `split` é a ordem
nova numa thread). **Derrubaria:** imagem diferente com `split`; `Draw sides` abaixo de ~95% divisível com `split`.

### 30. C-3 relaxado: `acquire_answer`, o acquire respondido sem o dreno como no Lichii (planejador, 2026-11-18; `c161a331`..`afbfabb6`; porte próprio do xLichx `9c9a1dfa`; padrão `drain`; não rodou em jogo)

- **Modos:** `drain` (exato, padrão), `noted` (relaxado), `verify` (decide como `noted`, drena e compara: late,
  unlanded, wrong, decreased). A virada do padrão para `noted` está pronta no branch local `c3-flip` (`dfdc5a73`) e
  entra depois da partida de `verify`.
- **Regra (`engines/acquire_answer.h`, `Decide`):** só GEQUAL, com split ativo, macros na frente, releases que caem
  na hora, `gpu_written_lists=cut`, palavra traduzida e fora de página escrita pela GPU. A última liberação do
  puller anotada para a palavra (`ReleaseNotes`, 4.096 células, só a frente) decide enquanto está na fila: valor
  conhecido que basta responde e faz a próxima entrada de lista esperar por ela; valor curto, não atendido sem
  ler; desconhecido ou expulso, drena. Sem nada na fila, lê a palavra (carga atômica). Sondagem não atendida em
  turno ocupado espera sem drenar, com um dreno por 1 ms; em turno ocioso drena como hoje.
- **Diferenças da referência:** só liberações do puller são anotadas (lá também reports 3D, compute, DMA e QMD);
  sem o latch de espera nem o espelho de páginas; qualquer fence atrasada drena.
- **Deixas contadas:** palavra que só avança (verify `decreased`); escritas que a frente não anota, limitadas pela
  válvula (verify `late`/`wrong`); leitura atômica com trabalho na fila ("memory reads with work queued", mede a
  exposição); imagem sobre a palavra. **Não feito:** a previsão de liberação por QMD (pede uma cópia do escalonador
  de QMD na frente, ~650 linhas na referência); a parcela aparece em "from memory with compute queued".
- **Rodou:** frame-stats 364 ×3 (TSan), policy 94 ×6, back-stats 35 ×6; mutantes 35+5+3 mortos; msvc-check 0
  achados com `--all-lines`. **Não rodou:** `command-list-harness` (já quebrado no `dev`; `puller.cpp` só passou
  pelo msvc-check), build real, jogo.

### 30.5 Parecer do segundo delta de C3-B2 sobre `1c5bc80` (revisor pelo usuário, 2026-11-18)

**Veredito:** C3-B2 fechado, por leitura do código: a liberação usa o mesmo endereço que autorizou a espera
(`puller.cpp`, a resposta do acquire). [B] abertos: nenhum. Falta a validação em `verify` (decisão em `plan.md` 4).

### 29.18 Primeiras partidas com `render_thread=on` (planejador, 2026-11-18; `logs/2026-11-18-e4-on-62ffef9/`; Zelda na sacada, nível 1, uma partida)

- **Caminho até rodar:** três defeitos de arranque (banco de queries nunca usado sob o teto, a thread de fences
  despachando o chunk, teto armado antes do primeiro post), depois 1 FPS (cada draw emprestado esperava o teto mais
  novo: 3 a 5 ms na render), corrigido pelo histórico de tetos (`c5c6fb57`): o emprestado voltou a ~25 µs.
- **Medido (`204954`, `62ffef9a`):** imagem certa; **65,0 ms por quadro (15,4 FPS)**, contra 49 a 52 ms sem a
  política nos guardados do mesmo dia (`2026-11-18-e1-9ebcd7b/`). **Pior, não melhor.** Trás ocupada 54,7 ms por
  quadro (84%); render ocupada 31,5%; frente esperando a trás 39,8 ms por quadro.
- **Por quê (medido na linha `Render thread`):** postados 31 mil/s, emprestados 12,6 mil/s (tabelas de handle 11,5
  mil, mesh 1 mil) e **a trás alcança a render 23 mil vezes/s** (~1.500 por quadro: os ~830 empréstimos e ~660
  entradas que ainda alcançam antes, as da E5). A trás corre à frente uns 2 draws e para; as duas threads quase
  não se sobrepõem e o quadro paga o trabalho das duas mais o da maquinaria (guarda de escrita 75 mil/s, visão).
- **Alarmes e deixas:** espera sob trava 0, teto sem progresso 0, leitura adiantada 0, pools 0, `two threads at
  once` 0. O contador de terceira thread (1,9 milhão) conta a frente depois de dreno completo com a render parada
  ("front caught R up at an entry" 0/s): não é corrida; a conferência precisa deixar de contar esse caso.
- **O que derrubaria a conclusão:** uma partida com os draws de tabela postados e as entradas da E5 postadas que
  ainda não ganhe. Até lá o padrão fica `off` e o modo não é ganho.


## 33. Conserto do `command-list-harness` no `dev` (CLH-FIX) (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** `tools/command-list-harness` é o único harness na nuvem que compila e integra `dma_pusher.cpp`, `gpu_split.cpp` e o `puller.cpp` extraído; está quebrado no `dev` desde `84c9e69c` (`speed-round.md` V1.3, `validation-log.md` 750 e 769) porque os fakes em `tools/command-list-harness/fakes/` ficaram para trás.
- **Escopo (classe localizada, só `tools/command-list-harness/`):** atualizar os fakes, `extract.py` e `integration.cpp` para o `dev` atual (incluindo `FrontState`, `acquire_answer`, `front_publish`, `Kind::MacroEnd` e `RenderThread::EnterFrontDrain/LeaveFrontDrain`) até `run.sh` passar em `o2`, `asan` e `tsan` (com `CMD_DIAG_CATCH_DIR`/`CMD_DIAG_INCLUDES` da nuvem) e `mutants.py` matar todos os mutantes. Não alterar `src/`; se achar defeito real em `src/`, parar e devolver ao planejador.


<!-- moved from docs/draw-path-plan.md -->

### 29.19 Parecer do sexto delta de E4 sobre `cbf345b1` (revisor, 2026-11-18)

**Veredito:** bloqueado. [B] aberto: PD2-E4-B8.

- **B6 e B7 fechados.** O início da `GPUBack` e a volta à `GPU` após dreno e join transferem o dono mesmo com
  o canal igual. O envio segurado conta o draw para o flush de ociosidade.
- **[B] PD2-E4-B8.** O alarme de terceira thread ainda conta a `GPU` quando ela usa o scheduler após um dreno
  completo. `CanResumeNativeAcquire` drena antes de liberar fences. Com as filas da trás e de render já
  vazias, `GateOnEngine` ainda chama `CheckThirdThread`, que só reconhece E e R. A sonda confirmou o alarme
  com E parada e R em dia. A partida de 29.18 registrou 1,9 milhão desses avisos.
  Fecha quando o alarme aceita a frente no intervalo protegido por dreno completo e continua acusando
  uma terceira thread fora desse intervalo. Cubra os dois casos no mesmo teste.
- **Fora do diff:** o `validation-log.md` tem marcadores de conflito publicados em `cbf345b1`.

**Rodou:** leitura da fiação e uma sonda C++ com `Channel` real e dreno da trás simulado.
**Não rodou:** Vulkan, MSVC e jogo nesta revisão.


<!-- moved from docs/draw-path-plan.md -->

### 29.20 Sétimo delta de E4: PD2-E4-B8 (planejador, 2026-11-19; `2ad9858`, sobre `a492f83`)

- **Correção (`render_thread.h`, `gpu_split.{h,cpp}`, `vk_rasterizer.cpp`):** `EnterFrontDrain()`/`LeaveFrontDrain()`/`OnFrontDrained()` em `thread_local` por thread (`front_thread && front_drained`). `GpuSplit::Drain` entra no intervalo depois de esperar E e `RenderThread::WaitForRenderAtDrain`; `GpuSplit::Commit`, `PublishFor`, `MaybeStart` e `Stop` saem dele (`WaitUntil` e `WaitListCut` não entram). Em `Channel::CheckThirdThread`, a frente dentro do intervalo só é aceita se `played >= posted_published` (lido nessa ordem, `acquire`) e `playing == 0`; qualquer outra thread (inclusive se chamar `EnterFrontDrain`) e a frente fora do intervalo ou com R atrasada continuam contadas. `~RasterizerVulkan` também limpa `SetOwnerCheck` quando `render_thread_on`.
- **Teste e mutantes (`tests/video_core/render_thread.cpp`, `render-thread-mutants.py`):** caso `[render-thread][owner-check][front-drain]` cobre frente antes do dreno, dentro do dreno (aceita), terceira thread concorrente (com e sem `EnterFrontDrain`), frente com R tocando pacote 2 e após `WaitForAllPosted`, e frente após `LeaveFrontDrain` (`owner_third == 5`); corrigido também `CHECK` concorrente no caso pré-existente do dreno da frente. 5 mutantes novos (`front-drain-*`).
- **Fora do diff de 29.19:** marcadores de conflito em `history/validation-log.md` removidos em `b2e68ba`.
- **Rodou:** `frame-stats-harness` 385 casos / 654.505 asserções em O2, ASan+UBSan e TSan; todos os 60 mutantes de `render-thread-mutants.py` mortos por asserção (controle 0/26; `gate-prepare-ignores-submit` sobreviveu numa rodada probabilística e morreu na reexecução); `msvc-check` 0 achados (3 verificados, 2 `not checked`: `gpu_split.cpp` e `vk_rasterizer.cpp`, sem Boost na nuvem).
- **Não rodou:** fiação em `gpu_split.cpp` e `vk_rasterizer.cpp` (sem harness na nuvem), build MSVC real, jogo.


<!-- moved from docs/draw-path-plan.md -->

### 31.1 Relato: tabelas de handle capturadas por E e consumidas por R (codador, 2026-11-19; `c1d0e40..d96f89e`)

```text
Item: PD2-E4e. Commits: `c1d0e40..d96f89e` (2 commits). Relato: `draw-path-plan.md` 31.1.
Harnesses: frame-stats: 386 casos / 654.559 asserções, O2, TSan e ASan+UBSan.
Mutações: 58 de 58 de `render-view-mutants.py` derrubadas por asserção (23 novas; bateria inteira, o header mudou); controle 0 de 21.
msvc-check: 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); `--all-lines` nos dois `vk_*`: 0.
Não compilou na nuvem: `vk_graphics_pipeline.cpp`, `vk_rasterizer.cpp` (só o msvc-check; sem harness).
Só o Windows confirma: Zelda na sacada, `verify` com `handle misses` e `handle words differing` em 0; `on` com `handle tables` perto de 0, o valor de `handle table GPU-modified` e imagem certa.
Custo esperado: em `on`, E copia por draw o bloco do array (FE: até ~8 KiB) e o span da tabela, resolve o registro e toma o mutex do buffer cache por tabela ou registro; R deixa de ler esses bytes. `off`/`lent`: nada. Medida no Zelda, a fazer.
Lacunas locais decididas: chave `DescriptorKey(stage, índice do descritor de textura)`; vetores reaproveitados no `PostedSlot`; o mutex do buffer cache só na consulta de cada faixa, com `CacheLockMark`; `HandleTables` vence `HandleTableGpuModified` no mesmo draw.
Parei por: fim da entrega.
```

- **Desvio:** em `Read`, tabela ou registro sem captura lança `Shader::RuntimeError` (miss contado, draw não desenhado, logado) em vez de baixar em R; array sem captura conta miss e lê a memória, como a palavra solta.
- **Lacuna decidida:** o que o caminho antigo lança ou afirma (raiz inválida ou não mapeada, faixa fora de ordem, exclusão inválida, `buffer_source` sem elementos, banco não ligado) empresta com `HandleTables`.
- **Hipótese (leitura):** pular `DownloadMemory` sobre faixa limpa não muda a imagem; o download só copia o que `gpu_modified_ranges` cruza, mas também limpa as marcas do `memory_tracker` na faixa, o que deixa de ocorrer em `on`.
- **Surpresa:** em `verify`, o draw com tabela passa a ser conferido; as palavras do programa de índice entram na captura (senão dariam miss). O corpo legado (`ConfigureImpl`) só confere palavras.


<!-- moved from docs/draw-path-plan.md -->

### 32.1 Relato: catch-ups por entrada, clears e relatórios de amostras postados (codador, 2026-11-19; `981d9a1..4b7f6e4`)

```text
Item: PD2-E5. Commits: `981d9a1..4b7f6e4` (3 commits: 4a; 4b `Clear`; 4b `Query`). Relato: `draw-path-plan.md` 32.1.
Harnesses: frame-stats: 387 casos / 654.582 asserções, O2, TSan e ASan+UBSan.
Mutações: 67 de 67 de `render-view-mutants.py` derrubadas por asserção (9 novas; bateria inteira, o header mudou); controle 0 de 22.
msvc-check: 4 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s); `--all-lines` em `vk_rasterizer.cpp` e `render_view.h`: 0.
Não compilou na nuvem: `vk_rasterizer.cpp` (só o msvc-check; sem harness).
Só o Windows confirma: Zelda na sacada, `render_thread=on`: a parte "E caught R up by entry" da linha `Render thread` (que entradas ainda param E), "clears posted" e "counter reports posted" acima de 0, alarmes em 0, imagem certa (clears, oclusão) e FPS contra `off` no mesmo build.
Custo esperado: `off`/`lent`/`verify`: um teste de `render_thread_on` em `Clear`, `Query` e `QueryAtDevice`; em `on`, um slot do anel e um `ViewUpdate` por clear ou relatório no lugar do alcance. Medida no Zelda, a fazer.
Lacunas locais decididas: sites `MemoryFlush` e `Submit` além da lista do desenho; `Done()` no início do pacote fora de draw (sem comandos de E a repor, uma espera nele pode mover o teto); `Clear` dividido em entrada e `ClearOn(engine)`.
Parei por: fim da entrega; dois dos quatro chamadores têm dependência oculta e ficaram síncronos (abaixo).
```

- **Síncronos, com o site contado (o "Pare se" do desenho):** `WaitForIdle`: `query_cache.NotifyWFI` → `SyncWrites` → `QueryCacheRuntime::SyncValues` toma `buffer_cache.mutex` (`vk_query_cache.cpp:1614`) quando há sincronização pendente, e só R sabe se há. `SignalFenceCoalesced*`: o único chamador de E é o QMD add (`kepler_compute.cpp:174`), cujo callback escreve pelo `memory_manager.Write` (invalida no buffer cache) e publica a palavra pelo escopo `thread_local` de E na tabela de escritor único (30.6). Em R chegam só pelo `Query` postado.
- **`Query` só para `ZPassPixelCount64`** (`render_view.h` `PostsQuery`): o `Payload` publica palavras do `acquire_answer` dentro do escopo de E; os streamers de transform feedback tocam o buffer cache. Com fences atrasadas, o relatório com fence fica síncrono (`SignalFence` faz o commit no buffer cache). Verificado por leitura: o de amostras nunca publica dentro do escopo (`query_cache.h`, `FinishCounterReport` adiado). `ResetCounter` não foi postado.
- **Desvio:** sem caso novo em `render_thread.cpp` para a fila mista: o `Channel` é genérico (função e argumento) e a ordem FIFO já é coberta; um caso novo passaria sem o código novo (`AGENTS.md` 5.3). O despacho por tipo está em `PlayPosted`, sem harness.
- **Movido:** 29.16 e 29.17 foram ao registro para caber este relato (substituídas por 29.19 e 29.20).


<!-- moved from docs/draw-path-plan.md -->

### 30.9 Fechamento do delta `C3-B3` (planejador, 2026-11-19; sobre `ce576695`)

- **Leitura:** o revisor tem razão (verificado em `engines/puller.cpp:175-186` e `engines/acquire_answer.h:388-423`): `DecideWithoutDrain` lê `CommandMapGeneration()` só antes de `GpuToCpuAddress` e `Decide` só testa `MapGeneration::Stable` no ramo `queued`, deixando `published` aceitar uma tradução lida durante ou atravessando `MemoryManager::Map`.
- **Fechamento (delta único):**
  1. Em `engines/acquire_answer.h`: adicionar `std::uint64_t translation_after{1};` (ou campo equivalente) em `Inputs`; em `Decide` (antes de `queued` **e** de `published`), exigir `MapGeneration::Stable(in.translation.generation) && in.translation_after == in.translation.generation`, retornando `Drain(Reason::MappingMoved)` em caso contrário.
  2. Em `engines/puller.cpp` (`DecideWithoutDrain`): após `GpuToCpuAddress` e `OverlapsSyncpointShim`, emitir `std::atomic_thread_fence(std::memory_order_acquire)` e ler `in.translation_after = dma_pusher.memory_manager.CommandMapGeneration()`.
  3. **Testes e mutantes (`tests/video_core/acquire_answer.cpp` e mutantes de `acquire_answer`):** cobrir `published` (e `queued`) com geração par (alteração aberta → `Drain`/`MappingMoved`), geração alterada entre antes e depois (`translation_after != translation.generation` → `Drain`/`MappingMoved`) e tradução estável (`MetByPublished`); matar mutantes que removam qualquer das duas checagens.
- **Deixas de 30.8:** `C3-D2` (atribuição de produtor em colisão: só estatística), `C3-D3` (escrita desalinhada: coberta por `verify`, sem caso em jogo) e `C3-D4` (teste de estresse de `front_publish`) ficam como deixas declaradas.

### 30.10 Relato: delta C3-B3, tradução estável em volta da consulta (codador, 2026-11-19; `19e4854..8ac2857`)

```text
Item: C3-B3. Commits: `19e4854..8ac2857` (2: o conserto do harness e o delta). Relato: `draw-path-plan.md` 30.10.
Harnesses: frame-stats: 388 casos (16 de `[acquire-answer]`), O2, TSan e ASan+UBSan; command-list-harness (compila o `puller.cpp`): 20 + 13 casos e os 2 de `idle`, três builds, três ordens.
Mutações: 70 de 70 de `acquire-answer-mutants.py` derrubadas por asserção (3 novas, 2 reapontadas); controle 0 de 16.
msvc-check: 3 checked, 0 finding(s).
Não compilou na nuvem: nenhum dos arquivos tocados.
Só o Windows confirma: `acquire_answer=verify` com `wrong`/`unlanded` em 0; `mapping moved` sem salto sem remapeamento.
Custo esperado: uma barreira acquire e uma carga atômica por acquire GEQUAL decidido sem dreno.
Lacunas locais decididas: a checagem fica no topo do `Decide`, antes da nota e da tabela; o `Stable` antigo do ramo da nota saiu (redundante).
Parei por: fim da entrega.
```

- **Surpresa:** o `command-list-harness` não ligava desde GPU-AFFINITY (`86f8346`): o `gpu_split.cpp` chama `PinCurrentThread`; agora o harness compila `gpu_thread_placement.cpp` (`1d242e2`).
- **Ambiente:** o harness só compila na nuvem com o `fmt` 12 (`CMD_DIAG_INCLUDES` apontando para os cabeçalhos que o `msvc-check` baixa); o `fmt` 9 do sistema não serve.


<!-- moved from docs/draw-path-plan.md -->

### 32.2 Parecer do diff de PD2-E5 sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] abertos: PD2-E5-B1 e PD2-E5-B2.

- **[B] PD2-E5-B1** — Um relatório postado pode ser registrado depois de uma escrita subsequente
  de E na mesma palavra. `PlayOutsideDraw` só registra a query em `CounterReportAt` quando R joga o slot.
  Antes disso, E pode escrever via `ProcessCBMultiData` e aplicar `FlushCaching`. `GuardStreamWrite`
  consulta imagens, pools e shaders, e `InnerInvalidation` apenas invalida queries já registradas.
  Em uma página fora da guarda, a invalidação passa antes do registro e o callback do relatório
  pode escrever por cima do valor mais novo. Fecha quando uma escrita sobreposta puder invalidar também
  o relatório postado, ou esperar seu registro antes da invalidação. Cubra relatório, escrita e entrega
  nessa ordem, com R atrasada e página sem imagem, pool ou shader.
- **[B] PD2-E5-B2** — A guarda de postagem só olha o tipo e o modo de fence. Em R, `ClearOn` chama
  `PrepareCounter` e `CounterReportAt` chama `WriteCounter`. Ambos podem chegar ao `Drain` do
  `SamplesCounter` (`vk_query_cache.cpp`: 213, 302, 535), que chama `SignalFence` e espera publicação.
  `FenceManager::SignalFence` consulta e confirma flushes de buffer sob `buffer_cache.mutex`,
  mesmo sem fence atrasada ou `IsAFence`. Isso viola a fronteira de E5 e pode incluir trabalho
  posterior de E na fence do pacote. Fecha quando o caminho de pressão tiver dono e ordem definidos,
  com teste de fila cheia para clear e relatório. Até lá, vale manter síncrona a entrada que alcança o dreno.
- **[D] PD2-E5-D1** — A parte de contagem por entrada pode ser aproveitada independentemente dos pacotes.
  A medida de custo e imagem de 32.1 continua pendente. `WaitForIdle` e as fences coalescidas seguem
  síncronos pelos motivos de 32.1.
- **Fora do diff:** nenhum bloqueante independente encontrado.

**Rodou:** leitura da fiação, da invalidação de queries e dos caminhos de pressão até o fence manager.
**Não rodou:** baterias de 32.1 já relatadas, reprodução em Vulkan, MSVC real e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 29.21 Parecer do delta PD2-E4-B8 sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. PD2-E4-B8 fechado em `2ad9858`.

- `GpuSplit::Drain` só abre o intervalo depois de E consumir o anel e de R jogar os pacotes já postados.
  `Commit` e `PublishFor` fecham o intervalo antes de E poder observar trabalho novo. `WaitUntil` e
  `WaitListCutSlow` não o abrem. `Channel::CheckThirdThread` exige a identidade da frente, o intervalo
  local à thread e R em dia. O mesmo teste cobre a frente e uma terceira thread durante o dreno. O destrutor
  retira o callback do scheduler nos modos que o instalaram.
- **Fora do diff:** os marcadores do registro de validação foram retirados em `b2e68ba`.

**Rodou:** leitura da fiação, incluindo o início/fim do split e as esperas parciais. **Não rodou:** as
baterias de 29.20, já relatadas, a fiação Vulkan em execução, MSVC real e jogo. No Windows, o alarme
`owner_third` deve deixar de contar a frente que acabou de drenar.


<!-- moved from docs/draw-path-plan.md -->

### 31.2 Parecer do diff de PD2-E4e sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] aberto: PD2-E4e-B1.

- **[B] PD2-E4e-B1** — A faixa provada limpa pode ser diferente da faixa capturada.
  `GraphicsPipeline::CaptureHandles` traduz, consulta `IsRegionGpuModified` sob o mutex do cache e
  depois relê por endereço virtual em `ReadBlockUnsafe` ou em `ResolveSingleRecord`. `MemoryManager::Map`
  pode trocar a tradução entre a consulta e a leitura. Um remap de A limpa para B modificada permite postar
  os bytes de B sem o download que o caminho emprestado faria. O mutex protege o cache e o remap é feito
  na tabela de páginas. Fecha quando o teste de limpeza e a captura usam a mesma tradução estável, com
  empréstimo em caso de mudança. Cubra tabela e registro com A limpa e B GPU-modified.
- **[D] PD2-E4e-D1** — Para um registro reconhecidamente modificado, o callback de preparo ainda retorna
  sucesso e `ResolveSingleRecord` chega a ler os bytes antes de o chamador descartar o resultado. A tabela
  inteira já pula a leitura nesse caso. É possível evitar esse trabalho recusando o preparo do registro.
- **[D] PD2-E4e-D2** — O custo das cópias e da consulta ao cache por draw continua hipótese. Veja a
  sacada do Zelda para a queda dos empréstimos e o FE para o custo de copiar arrays grandes no mesmo build.
  A validação de `verify` compara os caminhos capturados que usam `ConfigureSplitImpl`.
- **Fora do diff:** nenhum bloqueante independente encontrado.

**Rodou:** leitura das três capturas, do reuso dos slots, da comparação e da fiação Vulkan.
**Não rodou:** baterias de 31.1 já relatadas, reprodução do remap em Vulkan, MSVC real e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 31.3 Fechamento do delta `PD2-E4e-B1` (+ `PD2-E4e-D1`) (planejador, 2026-11-19; sobre `ce576695`)

- **Leitura:** o revisor tem razão (verificado em `vk_graphics_pipeline.cpp:545-558, 617-630, 687-701`): `CaptureHandles` consulta `IsRegionGpuModified` e depois lê por endereço virtual em `ReadBlockUnsafe` / `ResolveSingleRecord` sem confirmar que a tabela de páginas não mudou no meio; além disso (`PD2-E4e-D1`), o preparo do registro retornava `true` mesmo com `modified == true`, lendo bytes descartados.
- **Fechamento (delta único):**
  1. Em `src/video_core/render_view.h` (puro): adicionar um helper puro do protocolo estável de captura limpa (ex.: `TryCaptureCleanRange(read_gen, check_clean, read_bytes)` usando `MapGeneration::Stable`): lê `gen_before`; se `!Stable(gen_before)` → `HandleTables`; chama `check_clean` → se unmapped/inválido → `HandleTables`, se `gpu_modified` → `HandleTableGpuModified` **sem chamar `read_bytes`** (fecha `PD2-E4e-D1`); chama `read_bytes`; emite barreira `acquire` e lê `gen_after`; se `gen_after != gen_before` → `HandleTables`; senão `None`.
  2. Em `src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp` (`CaptureHandles`): usar esse protocolo tanto para `Kind::Table` (envolvendo `IsFullyMappedRange` + `gpu_modified` + `ReadBlockUnsafe`) quanto para `Kind::Record` (envolvendo `ResolveSingleRecord`, com o callback de preparo retornando `false` quando `modified` é `true` para não ler bytes; se `gen_before` instável ou `gen_after != gen_before`, `refuse()`).
  3. **Testes e mutantes (`tests/video_core/render_view.cpp` e mutantes de `render_view.h`):** cobrir tabela e registro com página `A` limpa remapeada para `B` GPU-modified entre a checagem e a leitura (empresta com `HandleTables`), geração par aberta (empresta), e registro GPU-modified sem chamar o callback de leitura; matar mutantes correspondentes.
- **Deixas de 31.2:** `PD2-E4e-D1` entra neste delta; `PD2-E4e-D2` fica para a medida no Windows (Zelda + FE).


<!-- moved from docs/draw-path-plan.md -->

### 32.3 Fechamento do delta `PD2-E5-B1` e `PD2-E5-B2` (planejador, 2026-11-19; sobre `ce576695`)

- **Leitura:** o revisor tem razão nos dois bloqueantes (verificados em `vk_rasterizer.cpp:1321-1365, 1638-1686, 2116`, `vk_query_cache.cpp:213-239, 302-320, 535-539` e `fence_manager.h:125-164`):
  - **`PD2-E5-B1`:** `GuardStreamWrite` só checa `AnyImage`, `AnyPool` e `pipeline_cache.AnyEntryOnPages`; uma escrita de E na página de um relatório postado ainda não jogado por R invalida antes do registro e o relatório atrasado sobrescreve a escrita mais nova.
  - **`PD2-E5-B2`:** `ClearOn` (`PrepareCounter`) e `CounterReportAt` (`WriteCounter`) em R podem atingir `SamplesCounter::Drain()`, que chama `rasterizer->SignalFence([] {})` → `FenceManager::SignalFence`, tocando `buffer_cache.mutex` e estado de E no `FenceManager` (violando fronteira de E5 e podendo incluir trabalho posterior de E).
- **Fechamento (2 commits pequenos):**
  1. **Commit 1 (`PD2-E5-B1`):** em `src/video_core/render_pages.h`, adicionar `MarkQuery(address, size)` / `AnyQuery(address, size)` em `RenderPages::Marks` (bitset sticky `query_words`, igual a `image_words`/`pool_words`). Em `vk_rasterizer.cpp`, `TryPostQuery` marca `[device_addr, ReportWidth(has_timestamp))` antes de `EndPostedPacket`, e `GuardStreamWrite` inclui `posted.marks.AnyQuery(device_address, length)` no teste que alcança R antes da escrita/invalidação. **Teste e mutantes:** cobrir relatório postado → escrita de E na mesma página (sem imagem, pool nem shader) com R atrasada → guarda alcança R antes da invalidação.
  2. **Commit 2 (`PD2-E5-B2` + `ResetCounter` postado):** dono do `SamplesCounter::Drain()` e do `FenceManager::SignalFence` continua sendo **E com R parada**. Em `src/video_core/render_view.h`, adicionar modelo puro `SamplesPostBudget` (rastreando conservadoramente `in_flight` contra `MaxPackets`, `tail_slices` contra `MaxSlices` e `bank_slots_safe` antes de banco ocupado) com `Refresh(snapshot)`, `TryReserveClear()`, `TryReserveQuery()`, `TryReserveReset()` e `OnDrawPosted()` (exigindo folga estrita para que nenhum pacote postado possa alcançar `Drain()`, retornando `false` quando não couber — o chamador cai no caminho síncrono `CatchUpRender`). Em `vk_query_cache.cpp`, expor o snapshot (lido em E com R alcançada em `CatchUpRender` / `WaitForRenderAtDrain` / `LendDraw`) e contar/logar um alarme em `CheckCounters` se `SamplesCounter::Drain()` ainda for chamado em R (nada falha em silêncio). **Incluir `PacketKind::ResetCounter` para `ZPassPixelCount64`:** medido na rodada `19e4854` no Zelda (base `23,16 FPS` / `43,2 ms`; `custom` com `render_thread=on` caiu para `19,27 FPS` porque `handle_tables` zerou e `counter reports posted` chegou a `50.440/s`, mas `ResetCounter` em `vk_rasterizer.cpp:2445` disparou `50.800/s` de `CatchUpSite::Query`, deixando R `70,7%` ociosa); `SamplesCounter::ResetCounter` não toca `buffer_cache` nem memória do guest, e `TryReserveReset()` protege contra `Drain()` se o tail atingir `MaxSlices`. **Testes e mutantes (`render_view.cpp` + `render-view-mutants.py`):** cobrir fila cheia (`MaxPackets` / `MaxPackets - 1` com selo), bancos esgotados (`bank_slots_safe == 0`) e recarga após `Refresh`, para `Clear`, `Query` e `ResetCounter`.
- **Deixas de 32.2:** `PD2-E5-D1` (medida de custo/imagem no Windows) fica pendente para a bateria Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.4 Relato: deltas PD2-E5-B1 e B2 e `ResetCounter` postado (codador, 2026-11-19; `bae907e..54dbcfe`)

```text
Item: PD2-E5-B1, PD2-E5-B2 e ResetCounter. Commits: `bae907e..54dbcfe` (2: B1; B2 com o reset). Relato: `draw-path-plan.md` 32.4.
Harnesses: frame-stats: 391 casos / 654.660 asserções, O2, TSan e ASan+UBSan; command-list-harness: 20 + 13 casos e os 2 de `idle`, três builds, três ordens.
Mutações: 83 de 83 de `render-view-mutants.py` (12 novas) e 17 + 2 de `render-pages-mutants.py` (5 novas), por asserção; controles 0 de 25 e 0 de 24.
msvc-check: 7 checked (base `bae907e`), 0 finding(s).
Não compilou na nuvem: nenhum dos arquivos tocados.
Só o Windows confirma: Zelda com `on`: `CatchUpSite::Query` perto de 0 com `counter resets posted` ~50 mil/s; `samples drains in a posted packet` em 0; `run on E for samples room` baixo; oclusão e imagem certas; FPS contra `off`.
Custo esperado: uma marca de página por relatório postado; a guarda passa a alcançar R numa escrita em página de relatório postado; uma foto de 4 números do contador de amostras por alcance.
Lacunas locais decididas: `RenderPages::Marks::AnyPostedUse` (imagem, pool ou relatório) na guarda; largura marcada 16 bytes com timestamp e 4 sem; a foto conta só o próximo banco, e só já livre; o alarme vale para qualquer pacote postado (draws também).
Parei por: fim da entrega.
```

- **Dono do dreno:** continua E com R parada; com a folga estrita, clear, relatório e reset postados não chegam ao `Drain`; um draw postado não é recusado (E4) e só gasta folga. O alarme conta o dreno dentro de qualquer pacote postado.
- **Não coberto por teste:** a fiação (`TryPost*`, `PlayOutsideDraw`, `Pressure()`, o alarme no `Drain`) está em `vk_rasterizer.cpp` e `vk_query_cache.cpp`, sem harness.


<!-- moved from docs/draw-path-plan.md -->

### 32.5 Parecer do delta de PD2-E5-B1, B2 e `ResetCounter` sobre `54dbcfed` (revisor, 2026-11-19)

**Veredito:** bloqueado. B1 aprovado; B2 incompleto. [B] abertos: PD2-E5-B3 e PD2-E5-B4.

- **B1 fechado (`7d4d7360`):** `TryPostQuery` marca `[addr, 16)` com timestamp e `[addr, 4)` sem, antes de `EndPostedPacket`; `GuardStreamWrite` usa `AnyPostedUse`, então a escrita de E na página (sem imagem, pool nem shader) alcança R antes da invalidação. A largura 16 cobre valor de 64 bits mais timestamp em `+8` (`query_cache.h` `CounterReportAt`), mais larga que `ReportWidth` (8), a certa para o que o guest vê. Marca sticky: toda escrita futura naquela página alcança R; é custo, igual ao de imagem e pool.
- **[B] PD2-E5-B3** — `TryReserveClear` não olha `packets`. `Samples::Prepare` drena sempre que `InFlight() == MaxPackets`, mesmo com `Slices() < MaxSlices` (`sample_segments.h:420-422`), e `ClearOn` chama `PrepareCounter` em R. Com o anel cheio no snapshot (`SamplesPressure::packets == 0`) o clear é postado (só `slices` e `bank_slots` contam, `render_view.h` `TryReserveClear`) e o dreno, com `SignalFence` e `buffer_cache.mutex`, roda em R com E rodando: o caso exato que B2 devia fechar. Fecha quando: `TryReserveClear` exige `packets > Margin` e leva em conta o selo possível (`Slices() == MaxSlices` consome um pacote), com caso de teste de anel cheio (`packets == 0`/`Margin`) para `Clear` e mutante que tire a checagem.
- **[B] PD2-E5-B4** — relatório e reset postados não reservam o passo e o slot que o próximo draw abre. `PauseCounter` encerra a fatia no relatório; o draw postado seguinte começa outra em R por `StartCounter` → `Ledger::Begin`, que lança com `slices == MaxSlices` (`sample_segments.h:107`) e `StartCounter` lança com banco fechado e o próximo não livre (`vk_query_cache.cpp` `StartCounter`). Draw postado não chama `PrepareCounter` (os três chamadores são o draw legado, `Clear` e `DrawTexture`; nada em `PlayDraw`), e `OnDrawPosted` só desconta e nunca recusa. `TryReserveQuery` testa só `packets` e `reports`: com a cauda em 255 passos, relatório, draw, relatório, draw leva R a `Begin` com 256 (exceção em R, sem relato). Antes de E5 isso não ocorria: clear, relatório e reset ficavam em E, com `PrepareCounter` no caminho. Fecha quando: `TryReserveQuery` exige também `slices > Margin` e `bank_slots > Margin` (e os desconta), ou o modelo diz por que não é preciso; com caso de teste de relatório e draw alternados com `slices == Margin` e mutante.
- **[D] E5-D2:** o alarme `samples drains in a posted packet` não vê a exceção de `Begin`/`StartCounter` em R, só o dreno. Alternativa: contar também a falha do `StartCounter` postado.
- **[D] E5-D3:** `playing_packet` é `thread_local` (`render_pages.h:135`), então o alarme só vale na thread R; correto, mas vale dizer no relato.
- **Fora do diff:** nada além de B3 e B4, que o diff expõe.

**Rodou:** só leitura (diff, `Prepare`, `PrepareReport`, `ResetTail`, `Begin`, `StartCounter`, chamadores de `PrepareCounter`, fiação de `TryPost*`). **Não rodou:** frame-stats 391 casos e 83/83 e 17+2 mutantes já relatados em 32.4, command-list-harness, MSVC, jogo. B3 e B4 são verificados por leitura, sem reprodução (o modelo puro não vê a exceção).


<!-- moved from docs/draw-path-plan.md -->

### 30.8 Parecer da tabela publicada, front_publish e POL-FLIP sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] aberto: C3-B3. `front_publish`, `quiet`, `MacroEnd` e CLH-FIX aprovados
para `dev`. C3-B3 bloqueia a promoção de `noted` como padrão.

- **[B] C3-B3** — A resposta da tabela pode liberar um acquire de outra página durante um remapeamento.
  `DecideWithoutDrain` (`engines/puller.cpp`) lê a geração antes de traduzir e segue sem confirmar a
  tradução. `Decide` (`engines/acquire_answer.h`) só consulta a geração no ramo dos releases anotados.
  Enquanto `MemoryManager::Map` troca A por B, a frente pode traduzir para A, usar o valor publicado de A
  e prosseguir mesmo que B nunca tenha recebido aquele release. A sonda com os tipos de produção retornou
  `MetByPublished` com a geração em alteração e `Drain` ao consultar a página nova. Fecha quando a
  decisão rápida exige uma tradução estável e o teste cobre tanto alteração já aberta quanto troca
  entre a tradução e a aceitação. `drain` é a opção exata enquanto o delta está aberto.
- **[D] C3-D2** — Em `PublishedWords`, a carga com acquire garante a posição da publicação observada ou
  de uma posterior na mesma célula. A segunda continua sendo um limite seguro para esperar, mas o produtor
  pode vir de uma colisão posterior e distorcer a atribuição dos contadores. Se a atribuição passar a
  decidir política, capture produtor e valor juntos ou descarte amostras inconsistentes.
- **[D] C3-D3** — O descarte de publicação desalinhada preserva entradas anteriores que o write sobrepõe.
  A sonda manteve `0xffffffff` na tabela depois da chamada de publicação de zero em `A+1`. A escrita usa
  `memcpy` do endereço de relatório em `QueryCacheBase::FinishCounterReport`. É um caso da hipótese de
  palavra monotônica de 30.6, sem ocorrência em jogo demonstrada. Alternativa: esquecer cada palavra
  sobreposta quando não se conhece seu novo valor.
- **[D] C3-D4** — O teste concorrente de `front_publish` exige ao menos uma publicação por ociosidade sem
  ordenar o início de E e da frente. A falha intermitente registrada na rodada de E4e pode ser essa asserção
  (hipótese). Sincronizar o ponto ocioso num caso dirigido permitiria validar a dica independentemente do estresse.
- **Fora do diff:** em `MacroEnd` o ponteiro guardado já é de `EngineInterface` e a execução retorna as duas
  palavras reservadas. Em CLH-FIX, a extração e os fakes acompanham as novas entradas e o protocolo do split.
  Para `main`, seguem as rodadas de 30.7, incluindo FE em `verify`, imagem com `quiet`, e A/B assentado.

**Rodou:** uma sonda C++20/O2 com a tabela e a decisão de produção, cobrindo três estados da tradução
e uma sobreposição desalinhada. Leitura dos produtores, do protocolo de publicação, da virada e dos dois
itens mecânicos. **Não rodou:** baterias e mutantes já relatados, MSVC real e jogo.

### 31.4 Relato: delta PD2-E4e-B1 e D1, prova de limpeza e cópia na mesma tradução (codador, 2026-11-19; `1729dab..fe63162`)

```text
Item: PD2-E4e-B1 (+ D1). Commits: `1729dab..fe63162` (1). Relato: `draw-path-plan.md` 31.4.
Harnesses: frame-stats: 389 casos / 654.612 asserções, O2, TSan e ASan+UBSan.
Mutações: 71 de 71 de `render-view-mutants.py` derrubadas por asserção (4 novas; bateria inteira, o header mudou); controle 0 de 23.
msvc-check: 2 checked, 0 finding(s) (`vk_graphics_pipeline.cpp` incluso).
Não compilou na nuvem: nenhum dos arquivos tocados.
Só o Windows confirma: `render_thread=verify` com `handle misses`/`handle words differing` em 0 e `on` sem salto de `handle tables`.
Custo esperado: duas leituras atômicas da geração e uma barreira por tabela ou registro capturado (só `on`/`verify`).
Lacunas locais decididas: protocolo `RenderView::CaptureCleanRange` (geração antes, prova, leitura, barreira, geração depois), devolvendo `LendReason`; a janela cobre também a leitura da raiz; as palavras do programa de índice do registro ficam fora (leitura por palavra, como as soltas).
Parei por: fim da entrega.
```

- **Sob TSan:** `atomic_thread_fence` é erro com `-Werror` no GCC; um RMW `seq_cst` ocupa o lugar, como em `quiet_pages.h`.
- **Não coberto por teste:** o preparo do registro que recusa com `modified` (D1) está na fiação do `vk_graphics_pipeline.cpp`, sem harness; o protocolo puro cobre o "não lê" do ramo GPU-modified.

### 32.6 Contra-revisão do parecer 32.5 (revisor, 2026-11-19; sobre `12133f4`)

**Veredito:** B1 e B3 confirmados; B4 retirado como escrito e substituído por B4'. [B] abertos: PD2-E5-B3 e PD2-E5-B4'.

- **Retirada de PD2-E5-B4 (mecanismo):** 32.5 afirma que draw postado não chama `PrepareCounter` e que `Ledger::Begin` lança em R com `slices == MaxSlices`. Falso: `PlayDraw` chama `query_cache.PrepareCounter(ZPassPixelCount64)` antes de tudo (`vk_rasterizer.cpp:1759`). `Prepare` sela a cauda com `Slices() == MaxSlices` e o ramo de bancos de `PrepareCounter` trata banco fechado com o próximo ocupado (`sample_segments.h:420-427`, `vk_query_cache.cpp:233-259`). `Begin` e `StartCounter` não lançam por esse caminho. Grau: verificado por leitura.
- **[B] PD2-E5-B3 (confirmado, com escopo corrigido):** o clear postado com `packets == 0` no snapshot drena em R (`Prepare`, `sample_segments.h:420-422`; `ClearOn`, `vk_rasterizer.cpp:2158`), como diz 32.5. Mas `PlayDraw` drena sob a mesma condição, e `TryPostDraw` não consulta o contador (nenhuma referência a amostras nem a `samples_budget` fora de `OnDrawPosted`, `vk_rasterizer.cpp` 1384-1535). Fechar só o clear deixa o alarme `samples drains in a posted packet` alcançável por draw. Fecha quando: `TryReserveClear` exige `packets > Margin` (e leva em conta o selo possível), com caso de teste de anel cheio e mutante; **e** o planejador diz, com motivo, se draw postado passa a ser limitado pela mesma folga (então o alarme vale 0 por contrato) ou se o dreno por draw fica declarado como exceção de E4 (então o alarme conta só clear, relatório e reset: o contador deve distinguir o tipo do pacote).
- **[B] PD2-E5-B4' (substitui B4):** a reserva de `packets` por relatório e reset não é consumida por draw: `OnDrawPosted` desconta só `slices` e `bank_slots`, mas o `PrepareCounter` do draw em R sela (um pacote) quando a cauda chega a `MaxSlices`. A folga estrita de `TryReserveQuery` pode ser gasta por draws depois dela, e o dreno cai em R. É o mesmo ponto de B3 visto do lado do relatório; fecha junto com ele (`OnDrawPosted` desconta `packets` quando `slices` zera, ou a decisão de B3 aceita o dreno por draw). Teste: relatório, N draws com `slices` no limite, relatório; mutante que tire o desconto. Grau: hipótese sobre o consumo (verificado: `Prepare` sela e `OnDrawPosted` não toca `packets`).
- **[D] E5-D2, E5-D3:** mantidos.
- **[D] E5-D4:** a retirada de B4 mostra que a leitura de 32.5 partiu de `PlayDraw` sem tê-lo lido; vale o codador conferir B4' contra `PlayDraw` e `PlayOutsideDraw` antes de codar.
- **Fora do diff:** nada.

**Rodou:** só leitura (`PlayDraw` 1731-1760, `TryPostDraw`, `Prepare`, `PrepareCounter`, `Begin`). **Não rodou:** harnesses, mutantes, MSVC e jogo, pelos mesmos motivos de 32.5.

### 32.7 Fechamento do delta `PD2-E5-B3` e `PD2-E5-B4'` (planejador, 2026-11-19; sobre `2f86d883`)

- **Leitura:** o revisor tem razão em B3 e B4' (verificados em `render_view.h:908-936`, `vk_rasterizer.cpp:1529, 1759`, `sample_segments.h:420-427`): tanto `ClearOn` quanto `PlayDraw` chamam `PrepareCounter` em R, que drena com `packets == 0` ou sela um pacote com `slices == 0`; como `TryPostDraw` não recusa e `TryReserveClear` não checa `packets`, ambos podem acionar `Drain` em R ou consumir `packets` reservados para `TryReserveQuery`.
- **Decisão (fecha B3 e B4' juntos, sem exceção de E4):** **draws postados passam a respeitar a mesma folga estrita (`TryReserveDraw`)** — portanto o alarme `samples drains in a posted packet` vale `0` por contrato para **todos** os pacotes postados (draw, clear, relatório e reset). Motivo: o orçamento só cai em empréstimo quando `slices`, `bank_slots` ou `packets` se aproximam do limite (uma vez a cada ~255 draws ou com o anel já cheio, onde o dreno ocorreria de qualquer forma), então o custo em FPS é desprezível e fecha o contrato sem exceção nem corrida com `buffer_cache.mutex`.
- **Mudança exata (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):**
  1. `SamplesPostBudget::TryReserveClear()` e novo `TryReserveDraw()` exigem `valid && room.packets > Margin && room.slices > Margin && room.bank_slots > Margin`, descontando `--room.slices; --room.bank_slots;`. Como `room.slices` nunca chega a `0` em pacote postado, `PrepareCounter` nunca sela um pacote por `Slices() == MaxSlices`, logo nenhum draw nem clear consome `packets` (fecha B4' por invariante).
  2. `TryReserveReset()` exige `valid && room.packets > Margin && room.slices > Margin`, descontando `--room.slices;`.
  3. Remover `OnDrawPosted()` sem guarda: em `TryPostDraw` (`vk_rasterizer.cpp`), checar `samples_budget.TryReserveDraw()` antes de postar (antes de `BeginPostedPacket`, ou se `BeginPostedPacket` falhar não descontar); se recusar, incrementar `samples_budget_refused` e retornar `false` (cai no empréstimo normal, que faz `CatchUpRender` + `Refresh`).
  4. `src/tests/video_core/render_view.cpp` + `tools/frame-stats-harness/render-view-mutants.py`: casos de teste para anel cheio (`packets == 0`/`Margin`) em `TryReserveClear`, `TryReserveDraw` e `TryReserveReset`; sequência `TryReserveQuery` + N `TryReserveDraw` até `slices == Margin` recusando antes de zerar `slices` (sem tocar `packets`); mutantes que removam cada checagem de `packets` e `slices` (0 sobreviventes).
- **Deixas:** `E5-D2` e `E5-D3` mantidas; `CC-D1/D2/D3` (`measurement.md` 5.1) mantidas como deixas.

### 32.8 Relato: delta PD2-E5-B3 e B4' (codador, 2026-11-19; `df3e993..eec58a2`)

```text
Item: PD2-E5-B3 + PD2-E5-B4'. Commits: `df3e993..eec58a2` (1). Relato: `draw-path-plan.md` 32.8.
Harnesses: frame-stats: 391 casos / 654.686 asserções, O2, TSan e ASan+UBSan.
Mutações: 92 de 92 de `render-view-mutants.py` (19 de `budget-*`, 0 sobreviventes; 2 sobreviveram na 1ª rodada e ganharam caso: `bank_slots == Margin` e decremento de `packets` pelo relatório); controle 0 de 25.
msvc-check: 2 checked, 1 not checked (`vk_rasterizer.cpp`: sem `libavcodec`), 0 finding(s); base `origin/dev`.
Não compilou na nuvem: `vk_rasterizer.cpp` (só Windows).
Só o Windows confirma: Zelda com `render_thread=on`: `samples drains in a posted packet` em 0; `run on E for samples room` e empréstimos por recusa de draw baixos; FPS contra `off`.
Custo esperado: um empréstimo de draw quando `slices`, `bank_slots` ou `packets` chegam à margem (~1 a cada 255 draws, por 32.7).
Lacunas locais decididas: `TryReserveClear` e `TryReserveDraw` dividem o auxiliar `TryReserveStep`; a reserva do draw fica em `TryPostDraw` depois do último `CatchUpRender` (que dá `Refresh`) e antes de qualquer escrita no slot, então a recusa não desfaz nada.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 30.11 Parecer do delta de C3-B3 sobre `8ac28570` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum.

- **Fechado:** `DecideWithoutDrain` (`puller.cpp:174-181`) lê a geração antes de `GpuToCpuAddress` e de novo depois dela e do teste do shim; `Decide` (`acquire_answer.h:391-397`) exige geração estável e igual nas duas leituras antes de `queued` **e** de `published`. A remap A→B atravessando a consulta, ou em andamento (geração par), cai em `MappingMoved`. Os ramos anteriores (`ReasonBeforeNotes`) só drenam, então não precisam da checagem. Não sobra ramo de resposta sem ela. Há um só chamador de `Decide` (`puller.cpp:165`).
- **[D] C3-D5:** a ordem de atribuição mudou: um acquire de outro espaço, com geração instável, agora conta `MappingMoved` em vez de `OtherSpace`. Só estatística; nada a fazer.
- **[D] C3-D6:** o `ChangeScope` só dá `release` na entrada (`map_generation.h` `Bump`); escritas da tabela depois da entrada podem subir sobre ela em CPU fraca. Herdado e declarado no cabeçalho (7.9-D22); x86 não é afetado. Alternativa: `fence(seq_cst)` na entrada, se houver porte ARM do host.
- **Fora do diff:** nada.

**Rodou:** só leitura (diff, `map_generation.h`, chamadores). **Não rodou:** frame-stats 388 casos, 70/70 mutantes e command-list-harness já relatados em 30.10 (a nuvem não tem `catch2`); Windows.

### 31.5 Parecer do delta de PD2-E4e-B1 (+D1) sobre `fe631626` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum.

- **Fechado:** `RenderView::CaptureCleanRange` (`render_view.h`) lê a geração (acquire), recusa geração aberta, roda prova e cópia na mesma janela e relê a geração depois da cópia; qualquer troca vira `HandleTables`. `CaptureHandles` usa o protocolo na tabela (raiz, `IsFullyMappedRange`, `gpu_modified`, `ReadBlockUnsafe`) e no registro (raiz e `ResolveSingleRecord`). Não há janela A limpa → B GPU-modified com bytes de B postados.
- **D1 (verificado):** o preparo do registro devolve `false` com `modified`, e `ResolveSingleRecord` sai em `RecordUnmapped` antes de ler palavra (`buffer_texture_record.h:165-166`); a tabela GPU-modified não chama a cópia. Os dois voltam como `HandleTableGpuModified`, sem leitura do jogo.
- **Reuso do slot:** a cópia que termina em `HandleTables` passa por `refuse()`, que faz `capture.Clear()`; o bloco já adicionado não sobra. Registro só é gravado depois de `Posted`.
- **[D] E4e-D3:** o preparo do registro que recusa com `modified` (D1) está na fiação de `vk_graphics_pipeline.cpp` e não tem harness (o relato 31.4 já diz). Só `render_thread=verify` no Windows (`handle misses`/`diffs` em 0) o cobre. Alternativa: extrair o lambda para função pura testável.
- **[D] E4e-D4:** as palavras do programa de índice do registro ficam fora da janela (leitura por palavra, como as soltas). Declarado em 31.4; sem caso em jogo.
- **Fora do diff:** nada.

**Rodou:** só leitura (diff, helper, `ResolveSingleRecord`, `refuse`). **Não rodou:** frame-stats 389 casos, 71/71 mutantes e msvc-check de 31.4 (sem `catch2` na nuvem); Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.12 Parecer do desenho `32.11` (`PD2-E5-T1`, `A1`, `A2`) sobre `63ed37a1` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] abertos: `PD2-E5-T1-B1`. `A1` e `A2` aprovados.

- **[B] PD2-E5-T1-B1:** 32.11 item 1.3 dá a `DeleteImage` a assinatura `(ImageId, bool flush_deferred_clear = true)`, mas
  o segundo parâmetro já existe e é outro: `DeleteImage(ImageId, bool immediate_delete = false)` (`texture_cache_base.h:505`),
  usado pelo coletor com valor (`texture_cache.h:204`). Lido ao pé da letra, o `bool` do coletor passa a significar
  "flush" (compila sem aviso): as imagens do coletor deixam de ser apagadas na hora e a remoção de framebuffer do
  coletor, em E, vira adiada. Fecha quando: o desenho põe a escolha num tipo próprio (por exemplo
  `enum class FramebufferRemoval { Flush, Defer }`) depois de `immediate_delete`, ou num caminho só do `UnmapMemory`, e
  diz que a chamada de `texture_cache.h:204` não muda.
- **[D] T1-D1:** a 32.10 atribui o `CPUCore_3` a `OnCPUWrite`; o único caminho de CPU até `RemoveFramebuffers` é
  `UnmapMemory` (`OnCPUWrite` → `WriteMemory` não apaga imagem; os outros `DeleteImage` estão em draw, coletor e
  `TickFrame`). O desenho está certo; o texto da 32.10 não. Se `third thread` não for a 0 no Windows, a fonte é outra.
- **[D] T1-D2:** o efeito é maior que o alarme e vale também para a base: `deferred_clear` guarda `const Framebuffer*`
  (`vk_scheduler.h:501`), e a 3ª thread hoje move o objeto do slot enquanto E ou R podem ter o ponteiro de
  `GetFramebuffer`. Manter o objeto no slot até o dreno fecha isso também. Por mudar a base, entra no A/B da base.
- **[D] T1-D3:** o `PendingRemovalPlan` não pertence a `render_view.h` (é estado do texture cache); um cabeçalho em
  `texture_cache/`. Fora do diff: `RemoveFramebuffers` move o objeto mas nunca apaga o slot (`texture_cache.h:3280`),
  preexistente; o dreno herda isso.
- **[D] A1-D1:** "custo zero com stats desligado" é uma leitura de `BackStats::Enabled()` por ACR (26k/s); diga assim
  (`AGENTS.md` 5.10). O texto conta 6 contadores e lista 7.
- **[D] A2-D1 (verificado):** `hcr_is_set` só liga em `CompareValueImpl`/`CompareBCImpl` (`vk_query_cache.cpp:1426, 1456`),
  e todo `false` de `CompareValue(s)` sai por `EndHostConditionalRendering` ou por extensão ausente; logo `false` ⇒ HCR
  desligado. O inverso não vale: há `return true` depois de `End` (Intel sem GPU alta e o fim de `CompareValues`), então
  `hcr_may_be_active` fica `true` sem HCR e o próximo não-condicional posta um `End` à toa (seguro). O modo
  desconhecido sai por `default: return false` sem `End` (`query_cache.h:542`): o `|| is_unknown_mode` é necessário. O
  teste de `ClassifyAcr` deve cobrir "ativo sem HCR".
- **[D] A2-D2:** o ACR também roda na thread do front quando ela retoma os métodos; o dono de `hcr_may_be_active` é quem
  executa os métodos (passagem ordenada pelo `AdoptLender`), não "E". O `BeginPostedPacket` nulo fora de E já cai no
  `SlowCatchUp`, que reescreve o campo.
- **[D] A2-D3:** pular `FlushCaching` nos modos não condicionais não muda nada visível: `ProcessQueryCondition` não lê
  memória nesses modos, e o draw faz o próprio `FlushCaching` (`vk_rasterizer.cpp:963, 1439`).

Conferido: `UnmapMemory` sob `texture_cache.mutex` (`vk_rasterizer.cpp:3081`); `GetFramebuffer` em E e R sob o mesmo
mutex (`vk_rasterizer.cpp:2097, 2166`; `PlayDraw`); `TickFrame` com `CatchUpRender` antes do texture cache
(`vk_rasterizer.cpp` `TickFrame`), então o dreno no início dele roda com R parado; `End` postado na ordem do fluxo.
**Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).


<!-- moved from docs/draw-path-plan.md -->

### 32.9 Parecer do delta de PD2-E5-B3 e B4' sobre `eec58a2` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. Fecha o lote de PD2-E5.

- **B3 e B4' fechados:** `TryReserveClear`/`TryReserveDraw` (via `TryReserveStep`) exigem `packets`, `slices` e `bank_slots` acima de `Margin` (`render_view.h`); com isso o `PrepareCounter` de R em `PlayDraw` (`vk_rasterizer.cpp:1759`) e em `ClearOn` (2158) nunca vê `InFlight() == MaxPackets` nem `Slices() == MaxSlices` (`sample_segments.h:420-427`) nem banco fechado com o próximo ocupado (`vk_query_cache.cpp:247-259`). Draw não gasta o pacote que um relatório reservou, porque não sela. A reserva fica em `TryPostDraw` depois do último `CatchUpRender` e antes de escrever no slot (`vk_rasterizer.cpp:1470`), e a recusa devolve o empréstimo, cuja entrada refresca o orçamento mesmo com R alcançada (`CatchUpRender`, 1192-1193). `OnDrawPosted` saiu sem restar chamador (grep). Os casos de `render_view.cpp:875-923` cobrem anel, passo, relatórios e banco para os quatro tipos.
- **[D] E5-D5:** o foto é tirada no começo do `CatchUpRender`, antes da operação que E roda em seguida (empréstimo de draw, clear, relatório ou reset em E, cada uma com `PrepareCounter`/`WriteCounter` e talvez selo). O que ela gasta no contador não está no orçamento até o próximo alcance; `Margin = 1` absorve um passo, um banco ou um pacote, não dois (relatório em E com `ReportsFull` e `TailCrosses` sela duas vezes, `PrepareReport`). Hipótese, sem caso em jogo; o alarme `samples drains in a posted packet` a pegaria. Alternativa: renovar a foto depois da operação em E, ou `Margin = 2`.
- **[D] E5-D6:** `TryReserveReset` exige `packets > Margin`, que o reset em R não usa (`ResetTail` não sela com `slices > Margin`; `Discard` e `Zeroed` não selam). Custo: recusa a mais com o anel quase cheio; o teste `render_view.cpp:910` fixa isso. Alternativa: tirar a checagem, ou deixá-la como folga declarada.
- **[D] E5-D7:** `SamplesPostBudget::Invalidate` não tem chamador (o arranque é coberto por `valid = false`). Apagar ou chamar na troca de canal.
- **[D] E5-D8 (medida):** o custo em FPS de "~1 empréstimo a cada 255 draws" é do relato 32.7, não medido; a bateria Windows de 32.8 diz `run on E for samples room` baixo e é onde isso se confere (um passo e um slot por draw postado, mesmo sem abrir fatia, é pessimista).
- **Fora do diff:** nada. O erro de 32.5 (B4 sobre `PlayDraw`) já está retirado em 32.6.

**Rodou:** só leitura (diff `eec58a2`, `TryPostDraw`, `CatchUpRender`, `PlayDraw`, `Prepare`, `PrepareCounter`, casos de `render_view.cpp`). **Não rodou:** frame-stats 391, 92/92 mutantes e `msvc-check` (relato 32.8; `vk_rasterizer.cpp` fica sem compilar na nuvem), MSVC e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 34.5 Parecer do diff de GPU-AFFINITY e JIT-CLOCK sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. Os dois modos seguem opt-in.

- **[D] AFF-D1** — As máscaras são planejadas para o grupo 0 e reservam um núcleo para GPUBack mesmo
  quando o split não inicia. A aplicação por thread pode falhar conforme as restrições do processo
  ou do grupo. `PinCurrentThread` loga a máscara aplicada ou o erro. Confira as linhas por papel e a
  cauda no Windows com e sem pin antes de considerar promoção.
- **[D] JCLK-D1** — `CoreTiming::Advance` executa `NoteGuestCounterScale` também em `plain` e
  `fenced`. A atualização lê `cpu_clock`, consulta `sync_core_speed` quando a escala é normal
  e grava o atômico a cada passagem. É custo fora do draw, sem medida. A configuração da escala entre
  dois `Advance` continua sendo o limite declarado em 34.4.
- **[D] JCLK-D2** — A sonda descartável do JIT em 34.4 verificou o emissor real, incluindo a mutação
  sem `div`. A suíte versionada cobre o modelo puro. Guardar a sonda permitiria repetir a verificação
  da ABI e do fallback numa mudança futura do emissor.
- **Fora do diff:** nenhum bloqueante independente encontrado.

**Rodou:** leitura da topologia e aplicação Win32, da seleção da ABI e escala, do `mul/div` e do
thunk de fallback de CNTPCT. **Não rodou:** baterias, mutações e sonda já relatadas em 34.3/34.4,
MSVC real, afinidade no Windows e A/B em jogo.


<!-- moved from docs/draw-path-plan.md -->

### 34.6 Decisão das deixas de 34.5 (planejador, 2026-11-19)

- `AFF-D1` fica para conferência do log e da cauda no Windows; `JCLK-D1` (`NoteGuestCounterScale` em `Advance` fora do draw) fica como deixa até A/B indicar custo; `JCLK-D2` (versionar a sonda do emissor JIT) fica como deixa opcional sem travar a fila de FPS.


<!-- moved from docs/draw-path-plan.md -->

### 34.3 Relato: `gpu_thread_placement=off|pin` (codador, 2026-11-19; `746d747..86f8346`)

```text
Item: GPU-AFFINITY. Commits: `746d747..86f8346` (2). Relato: `draw-path-plan.md` 34.3.
Harnesses: policy-harness: 100 casos, O2 e ASan+UBSan, mais os processos de `scenarios.py`.
Mutações: 12 de 12 novas derrubadas por asserção (registro e plano); bateria inteira parada em 8 de 287 (~3 h, acima do teto).
msvc-check: 9 checked, 0 finding(s). O ramo `_WIN32` só foi conferido com MinGW (`-fsyntax-only`).
Não compilou na nuvem: `gpu_thread_placement.cpp` no MSVC.
Só o Windows confirma: com `pin`, a linha `[Policy] gpu_thread_placement=pin` com as máscaras e uma linha por thread fixada; FPS e cauda contra `off`.
Custo esperado: nenhum caminho por draw; uma chamada por início de thread.
Lacunas locais decididas: núcleos do jogo no complemento (usuário, 2026-11-19); núcleo da render só com `render_thread` ligado; mínimo de 2 núcleos para o jogo.
Parei por: fim da entrega.
```

- **Desvio (usuário):** `pin` também tira os 6 núcleos do jogo dos núcleos da GPU, como a referência.
- **Diferença da referência:** o jogo fica com o complemento inteiro, eficiência incluída; sem a escolha por L3 (X3D).


<!-- moved from docs/draw-path-plan.md -->

### 34.4 Relato: `guest_counter_read=inline`, o `CNTPCT` no bloco do JIT x86-64 (codador, 2026-11-19; `bdee3a1..59b8855`)

```text
Item: JIT-CLOCK. Commits: `bdee3a1..59b8855` (2). Relato: `draw-path-plan.md` 34.4.
Harnesses: policy-harness: 102 casos / 2.066 asserções, O2 e ASan+UBSan, mais `scenarios.py`; JIT real: programa descartável (não versionado) sobre `libdynarmic.a` compilada na nuvem, 6 de 6 rodadas.
Mutações: 15 de 15 derrubadas por asserção (política e modelo); no emissor, 1 mutação à mão (sem o `div`) derrubada pelo programa do JIT.
msvc-check: 6 checked, 3 not checked (includes do Dynarmic), 0 finding(s); os 3 compilados à parte com clang `-fsyntax-only`, sem erro.
Não compilou na nuvem: o projeto inteiro no MSVC.
Só o Windows confirma: com `EDEN_POLICY=guest_counter_read=inline`, a linha `[Policy] guest_counter_read=inline` e `counter reads` do núcleo 0 perto de 0 em `Guest callbacks by core`; jogo e tempo normais; FPS contra `plain`.
Custo esperado: com `inline`, `rdtsc`, uma carga e duas ou três multiplicações (e um `div` na ABI nativa) por leitura no lugar do callback; com `plain`/`fenced`, nada; uma carga de `Settings` por `Advance`.
Lacunas locais decididas: palavra atômica no `CoreTiming` em vez de ler a escala no JIT; `sync_core_speed` recusa na criação do JIT; caminho lento por `call` a um trecho (alinhamento dos fallbacks de memória); só A64 (A32 fica `plain`).
Parei por: fim da entrega.
```

- **Exato, verificado:** com escala 1, o `plain` é `high64(tsc · F)` e, na ABI nativa, `(t / C) · f + (t % C) · f / C`, que é `floor(t · f / C)`; o bloco faz `mul` de 128 bits e `div` (teste contra o `plain` em 5 frequências e nas duas ABIs; JIT real dentro da janela de `rdtsc`).
- **Deixa declarada:** mudar o multiplicador de clock com o jogo rodando chega às leituras inline no próximo `Advance` do `CoreTiming`.
- **Diagnóstico (leitura, sem mudar `page_table`):** com `use_reactive_flushing`, a página que o buffer cache marca como cacheada perde a permissão de leitura no fastmem (`core/memory.cpp` `RasterizerMarkRegionCached`) e o ponteiro na tabela (`MarkRasterizerCached`); toda leitura do jogo ali vira `MemoryRead` (`arm_dynarmic_64.cpp`, `GuestReadScope`) → `GetPointerImpl` → `HandleRasterizerDownload` → `OnCPURead`, mesmo sem nada escrito pela GPU. Os 6–7 milhões/s do núcleo 0 são o laço de espera lendo uma palavra numa página assim (hipótese sobre qual palavra; o RF do quadro já mediu que desligar `use_reactive_flushing` piora e quebra a imagem).


<!-- moved from docs/draw-path-plan.md -->

### 32.13 Fechamento do delta `PD2-E5-T1-B1` (planejador, 2026-11-19; sobre `f87dbb58`)

- **`PD2-E5-T1-B1` (fechado):** conferido `texture_cache_base.h:505` (`DeleteImage(ImageId image, bool immediate_delete = false)`) e `texture_cache.h:204` (coletor). A escolha de remoção de framebuffer usa um tipo próprio **`enum class FramebufferRemoval : std::uint8_t { Flush, Defer };`** como **terceiro** parâmetro de `DeleteImage`:
  - `void DeleteImage(ImageId image, bool immediate_delete = false, FramebufferRemoval fb_removal = FramebufferRemoval::Flush);`
  - `void RemoveFramebuffers(std::span<const ImageViewId> removed_views, FramebufferRemoval fb_removal = FramebufferRemoval::Flush);`
  - A chamada do coletor em `texture_cache.h:204` (`DeleteImage(image_id, image.scale_tick > frame_tick + 5)`) **não muda**. Somente `TextureCache::UnmapMemory` (`texture_cache.h:1073`) chama `DeleteImage(id, false, FramebufferRemoval::Defer)`.
- **Deixas adotadas no mesmo pacote:**
  - `T1-D3`: `FramebufferRemoval` e o modelo puro `PendingRemovalPlan` moram em cabeçalho próprio `src/video_core/texture_cache/pending_framebuffer_removals.h` (registrado em `docs/code-index.md`), não em `render_view.h`.
  - `A1-D1`: são **7** contadores (`acr_override`, `acr_true`, `acr_false`, `acr_conditional`, `acr_compare_values`, `acr_fast_posted`, `acr_fast_skipped`), com custo de 1 leitura de `BackStats::Enabled()` por ACR (~26k/s) quando stats está desligado (`AGENTS.md` 5.10).
  - `A2-D1`: teste de `ClassifyAcr` cobre também "ativo sem HCR" (retornando `FastPostEnd`, seguro) além de modo desconhecido (`SlowCatchUp`).
  - `T1-D1`, `T1-D2`, `A2-D2` e `A2-D3` registrados (`T1` entra também no A/B da base no Windows).


<!-- moved from docs/draw-path-plan.md -->

### 32.14 Parecer do delta `PD2-E5-T1-B1` sobre `a0158216` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. O desenho 32.11 com o fechamento 32.13 (T1, A1, A2) pode ir ao codador.

- **[D] T1-D4:** 32.11 item 1.3 ainda descreve `RemoveFramebuffers` e `DeleteImage` com `bool flush_deferred_clear`;
  vale a assinatura de 32.13. Alternativa: uma linha em 32.11 apontando para 32.13, para o codador não ler as duas.
- **Fora do diff:** nada.

Conferido: `immediate_delete` continua o segundo parâmetro e o coletor (`texture_cache.h:204`) é o único chamador de
`DeleteImage` com dois argumentos, então não muda; `FramebufferRemoval` e `pending_framebuffer_removals.h` não colidem com
nada em `src/`; só `UnmapMemory` passa `Defer`. **Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check`
(sem diff).


<!-- moved from docs/draw-path-plan.md -->

### 32.15 Relato: `PD2-E5-T1`, `A1` e `A2` (codador, 2026-11-19; `cf64b4a..10e9c77`)

```text
Itens: PD2-E5-T1, PD2-E5-A1, PD2-E5-A2. Commits: `cf64b4a..10e9c77` (3, um por item). Relato: `draw-path-plan.md` 32.15.
Harnesses: frame-stats: 418 casos / 654.890 asserções, O2, TSan e ASan+UBSan (novos: `pending-fb` 8; `render-view` +6).
Mutações: `pending-fb-mutants.py` 12 de 12; `render-view-mutants.py` 119 de 119 (27 novas de A1/A2; 3 sobreviventes na 1ª rodada viraram caso ou mutante válido); controles 0.
msvc-check: base `origin/dev`: 0 finding(s); `vk_rasterizer.cpp` não compila na nuvem; `texture_cache.h` entra só como template (não instanciado).
Só o Windows confirma: compilação; `third thread` = 0 (linha de `FlushDeferredClear`) em jogo e no shutdown; `conditional rendering asked: ...` na linha `Render thread` (A/B sem stats C-00 e com stats); `Query` em `E caught R up by entry` caindo com `fast end posted`/`fast skipped` > 0; imagem do Zelda com oclusão/HCR igual; `UnmapMemory` sem framebuffer em dobro ou ausente (jogo com descarga de memória).
Custo esperado: T1: um `empty()` por `GetFramebufferId` e por `TickFrame`; A1: uma leitura de `BackStats::Enabled()` por ACR (~26k/s) com stats desligado; A2: tira o `CatchUpRender` dos modos não condicionais, e nenhum custo novo nos condicionais.
Lacunas locais decididas: `ClassifyAcrKind` (modo de registro cru -> `AcrKind`) em `render_view.h` para A1 e A2 compartilharem e testarem a classificação; `HcrMayBeActiveAfterSlow` puro (resposta ou modo desconhecido); `FormatAcr` anexa o segmento dentro do bloco `Render thread` existente, então com `render_thread=off` e sem `refused_parallel` a linha não sai (contadores ficam no processo); o modo desconhecido não tem contador próprio (só os 7 pedidos).
Não coberto por teste: a ordem das chamadas em `texture_cache.h` (`GetFramebufferId`, `TickFrame`, `RemoveFramebuffers`; o modelo do teste a repete, os mutantes cobrem o plano) e a fiação do rasterizador (`PlayOutsideDraw`, `BeginPostedPacket`).
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.11 Desenho: `PD2-E5-T1` (`FlushDeferredClear` 3ª thread), `PD2-E5-A1` (contador ACR por modo) e `PD2-E5-A2` (caminho rápido ACR não-condicional) (planejador, 2026-11-19; classe: contrato)

Três itens independentes (1 commit compilável por item; desenho vai ao revisor antes de codar).

#### 1. `PD2-E5-T1` — Eliminar `FlushDeferredClear` por 3ª thread (`owner_third` = 0 por contrato)
- **Problema (verificado em `db6007d`, `vk_rasterizer.cpp:3077`, `texture_cache.h:1061, 3191, 3270`):** `RasterizerVulkan::UnmapMemory` roda em `CPUCore_*` (durante carga) e `EmuControlThread` (no shutdown); chama `texture_cache.UnmapMemory` → `DeleteImage` → `RemoveFramebuffers` → `runtime.FlushDeferredClear()` → `scheduler.FlushDeferredClear()` concorrentemente com E/R (violação real de dono único do `Scheduler`, `third thread = 18` em jogo + >1.024 no shutdown).
- **Contrato e invariante (`src/video_core/texture_cache/texture_cache_base.h`, `texture_cache.h`):**
  1. `TextureCache<P>` ganha `std::vector<FramebufferId> pending_framebuffer_removals;` (protegido por `texture_cache.mutex`, já segurado por todo chamador) e `void DrainPendingFramebufferRemovals()`: se vazio retorna em 1 check sem tocar no scheduler; senão chama `runtime.FlushDeferredClear()`, move cada `slot_framebuffers[fb_id]` para `sentenced_framebuffers` e limpa o vetor.
  2. `DrainPendingFramebufferRemovals()` é chamado (sempre sob `texture_cache.mutex`, na thread dona do scheduler): no início de `GetFramebufferId` (antes de `slot_framebuffers.insert`), no início de `TickFrame()` (**antes** de `sentenced_images.Tick()`, `sentenced_framebuffers.Tick()` e `sentenced_image_view.Tick()`), e em `RemoveFramebuffers(..., /*flush_deferred_clear=*/true)`.
  3. `RemoveFramebuffers(std::span<const ImageViewId> removed_views, bool flush_deferred_clear = true)` e `DeleteImage(ImageId, bool flush_deferred_clear = true)`:
     - `flush_deferred_clear == true` (E/R): drena pendentes + `runtime.FlushDeferredClear()` + move para `sentenced_framebuffers`, como hoje.
     - `flush_deferred_clear == false` (chamado **somente** por `TextureCache::UnmapMemory`): **não** chama `runtime.FlushDeferredClear()`, apaga a entrada do mapa `framebuffers` (`framebuffers.erase(it)` e limpa `last_framebuffer_id`), e empurra `framebuffer_id` em `pending_framebuffer_removals` deixando o objeto `Framebuffer` vivo no seu slot em `slot_framebuffers`.
  4. **Segurança provada:** `UnmapMemory` nunca chama `slot_framebuffers.insert(...)` (não realoca `SlotVector::values`); `Framebuffer` (`vk_texture_cache.h:254-340`) guarda apenas handles Vulkan (`vk::Framebuffer`, `VkRenderPass`, `std::array<VkImage, 9>`) e `runtime_ptr` (nenhum ponteiro `Image*`/`ImageView*`); `sentenced_images`/`sentenced_image_view` mantêm os `VkImage`/`VkImageView` e `resolve_shadows` vivos até `TickFrame()`, que drena `pending_framebuffer_removals` (chamando `FlushDeferredClear()`) **antes** de `sentenced_*.Tick()`. No shutdown (`~TextureCache`), `pending_framebuffer_removals` é descartado sem tocar no scheduler.
  5. **Modelo puro + teste:** extrair o plano de remoção (`PendingRemovalPlan` em `render_view.h` ou pequeno cabeçalho puro) + testes em `frame-stats-harness` cobrindo remoção por 3ª thread sem flush, dreno antes do `Tick` de sentenciados, e ausência de duplicata se `GetFramebufferId` drenar antes de `TickFrame`.

#### 2. `PD2-E5-A1` — Contador barato de `AccelerateConditionalRendering` por modo
- **Problema:** `db6007d` mostrou 26.006/s `CatchUpSite::Query` (ACR 9,21% de `GPUBack`), sem saber quanto é `True`/`False`/override vs `Conditional`/`IfEqual`/`IfNotEqual`.
- **Mecanismo (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/back_thread_stats.cpp`):**
  - Em `RenderView::CheckCounters`, 6 contadores `std::atomic<u64>` para ACR: `acr_override`, `acr_true`, `acr_false`, `acr_conditional`, `acr_compare_values`, `acr_fast_posted` (e `acr_fast_skipped` quando `!hcr_may_be_active`), incrementados **somente quando `BackStats::Enabled()`** (zero custo com stats desligado).
  - Impressos na linha `Render thread` (nível `basic`, junto de `E caught R up by entry`, apenas quando `render_thread_on` ou soma > 0).

#### 3. `PD2-E5-A2` — Caminho rápido de `AccelerateConditionalRendering` nos modos não-condicionais (`render_thread=on`)
- **Base verificada (`query_cache.h:508-525`, `maxwell_3d.cpp:787-810`, `vk_query_cache.cpp:1371-1388`):**
  - Quando `render_enable_override != UseRenderEnable` ou `render_enable.mode` é `True`/`False`: `AccelerateHostConditionalRendering` não consulta `cached_queries`, não chama `NotifyWFI()`, não lê memória do jogo (nem `ProcessQueryCondition` lê após receber `false`): apenas chama `EndHostConditionalRendering()` (que grava `vkCmdEndConditionalRenderingEXT` se `hcr_is_set && is_hcr_running` e zera `impl->hcr_*`) e retorna `false`.
  - Os únicos lugares que ligam `hcr_is_set = true` no repositório são `HostConditionalRenderingCompareValueImpl` e `HostConditionalRenderingCompareBCImpl` (`vk_query_cache.cpp:1426, 1456`), ambos alcançados exclusivamente pelo ramo condicional de `AccelerateHostConditionalRendering`.
- **Contrato (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.{h,cpp}`):**
  1. Novo `PacketKind::EndConditionalRendering` em `render_view.h`. Em `PlayOutsideDraw`: `case RV::PacketKind::EndConditionalRendering: query_cache_runtime.EndHostConditionalRendering(); break;`. Não toca em `SamplesStreamer` nem em `buffer_cache.mutex` (não consome `samples_budget`).
  2. Novo `bool hcr_may_be_active{false};` em `RasterizerVulkan` (dono exclusivo: E). Função pura `ClassifyAcr(override_mode, render_mode, hcr_may_be_active)` em `render_view.h` devolve `{SlowCatchUp, FastSkipNoOp, FastPostEnd}`:
     - Modo condicional (`Conditional`/`IfEqual`/`IfNotEqual`) ou modo desconhecido: `SlowCatchUp`.
     - Modo não-condicional (`override != UseRenderEnable`, `True` ou `False`): se `!hcr_may_be_active` → `FastSkipNoOp`; se `hcr_may_be_active` → `FastPostEnd`.
  3. Em `RasterizerVulkan::AccelerateConditionalRendering()`:
     - Sob `render_thread_on`:
       - `FastSkipNoOp`: retorna `false` direto (sem `CatchUpRender`, sem `FlushCaching`, sem pacote).
       - `FastPostEnd`: se `PostedSlot* slot = BeginPostedPacket()` for não-nulo, grava `slot->kind = PacketKind::EndConditionalRendering`, chama `EndPostedPacket(*slot)`, faz `hcr_may_be_active = false`, e retorna `false` (sem `CatchUpRender` nem `FlushCaching`). Se `BeginPostedPacket()` retornar `nullptr` (fora de E ou sem canal), cai no `SlowCatchUp`.
     - `SlowCatchUp` (ou `!render_thread_on`): executa `CatchUpRender(CatchUpSite::Query)`, `gpu_memory->FlushCaching()`, `const bool active = query_cache.AccelerateHostConditionalRendering();`, atualiza `hcr_may_be_active = active || is_unknown_mode` (conservador para modo desconhecido) e retorna `active`.
  4. **Verificação na nuvem:** testes em `src/tests/video_core/render_view.cpp` (O2, ASan+UBSan, TSan) e mutantes em `tools/frame-stats-harness/render-view-mutants.py` cobrindo todas as combinações de `ClassifyAcr` (inclusive modo desconhecido → `SlowCatchUp`) e `PendingRemovalPlan` (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; Windows A/B sem stats (C-00) e com stats (confirmando `third thread = 0` e distribuição de ACR por modo).


<!-- moved from docs/draw-path-plan.md -->

### 32.16 Desenho: `PD2-E5-S1` (stream buffer sem lock para E) e `PD2-E5-H1` (`HandleCapture` sem zero-init + zero cópia dupla em R) (planejador, 2026-11-19; classe: contrato)

Baseado no perfil `db6007dc4f-Ocarina.json` (32.10, itens 4 e 5 da ordem): dois commits compiláveis, independentes, sem chave nem política nova, sem `if` por jogo. **Não** inclui mudança de nível de sonda em `NoteHandleTableBytes` (fica para higiene separada se preciso).

#### 1. `PD2-E5-S1` — Stream buffer sem `guard.Lock()` para E sob `render_thread=on`

- **Problema (medido):** `StagingBufferPool::Request` (`vk_staging_buffer_pool.cpp:106-114`) toma `guard.Lock()` em toda chamada quando `staging_pool.Share()` foi chamado (`vk_rasterizer.cpp:642`), inclusive no caminho quente de UBOs de E (`vk_buffer_cache.h:184`, `vk_buffer_cache.cpp:636`). No perfil `db6007d`, `_Mtx_unlock` / `RtlReleaseSRWLockExclusive` desse lock custa **5,58% de `GPUBack`**.
- **Invariante de propriedade (verificado em `vk_staging_buffer_pool.cpp`):** os 7 campos do stream buffer (`stream_buffer`, `stream_buffer_address`, `stream_pointer`, `iterator`, `used_iterator`, `free_iterator`, `sync_ticks`) são **disjuntos** das 3 caches (`device_local_cache`, `upload_cache`, `download_cache`, `current_delete_level`, `unique_ids`). Nenhum outro método (`FreeDeferred`, `TickFrame`, `ReleaseIdleBuffers`, `GetStagingBuffer`, `TryGetReservedBuffer`, `CreateStagingBuffer`, `ReleaseCache`) toca no stream buffer; `StreamBuf()` (`vk_staging_buffer_pool.h:61`, usado em `vk_buffer_cache.cpp:918`) lê `*stream_buffer`, imutável após o construtor.
- **Contrato de thread (dono único do stream buffer):**
  - Sob `render_thread=off|lent|verify` (`!guard.Shared()`): comportamento idêntico ao atual (zero lock).
  - Sob `render_thread=on` (`guard.Shared()`): o stream buffer tem **dono único: a thread E corrente**, identificada por `Channel::OnLender()` (`lender.load(acquire) == Detail::ThreadToken()`, leitura de `thread_local` + linha read-mostly, sem lock nem RMW).
  - **Por que `OnLender()` e não `!OnRender()`:** R nunca é `OnLender()` (mesmo em pacote emprestado, `LentIdentity` não transfere `ThreadToken`, `render_thread.h:206`); uma 3ª thread inesperada (ou E antes do primeiro `AdoptLender()`) também não é `OnLender()` e cai com segurança no caminho travado. Trocas de thread de E (`TakeDrawThread` / início do back) já ordenam o hand-over via `AdoptLender()` (`release` → `acquire`, `render_thread.h:277`).
  - `AreRegionsActive` (`vk_staging_buffer_pool.cpp:249`) lê `sync_ticks` (só E) e `scheduler.IsFree` (atômico via `capped_ticks` / `master_semaphore`); `scheduler.CurrentTick()` nunca dependeu de `guard`.
- **Forma exata:**
  1. Em `src/video_core/render_thread.h`:
     - `enum class StagingRoute : std::uint8_t { StreamNoLock, CacheLocked };`
     - `[[nodiscard]] constexpr StagingRoute RouteStagingRequest(bool shared, bool on_stream_owner, bool deferred, bool is_upload, std::size_t size, std::size_t region_size) noexcept`: retorna `StreamNoLock` sse `!deferred && is_upload && size <= region_size && (!shared || on_stream_owner)`; senão `CacheLocked`.
     - Em `SharedGuard`: manter `Share()` (conservador: `is_stream_owner = nullptr`, trata todo chamador como não-dono) e adicionar `Share(bool (*on_owner)(const void*) noexcept, const void* context) noexcept` e `[[nodiscard]] bool OnStreamOwner() const noexcept` (`!shared || (is_stream_owner != nullptr && is_stream_owner(owner_context))`).
  2. Em `src/video_core/renderer_vulkan/vk_staging_buffer_pool.{h,cpp}`:
     - `Share(bool (*on_owner)(const void*) noexcept = nullptr, const void* context = nullptr) noexcept` repassa para `guard.Share(...)`.
     - Trocar `GetStreamBuffer(size_t size)` por `std::optional<StagingBufferRef> TryGetStreamBuffer(size_t size)`: nos dois pontos em que `AreRegionsActive` é verdadeiro (`:215` e `:232`), retorna `std::nullopt` (preservando exatamente a atualização de iteradores/wrap-around) em vez de chamar `GetStagingBuffer` lá dentro.
     - Em `Request(size, usage, deferred)`: chama `DRAW_SIDE_BACK_ONLY` e `DrawSides::PoolUse()`; se `RouteStagingRequest(guard.Shared(), guard.OnStreamOwner(), deferred, usage == MemoryUsage::Upload, size, region_size) == StagingRoute::StreamNoLock` e `TryGetStreamBuffer(size)` retornar valor, retorna **sem pegar `guard.Lock()`**. Caso contrário (R, 3ª thread, fallback de `TryGetStreamBuffer`, `deferred`, `size > region_size` ou `usage != Upload`), toma `const auto shared_lock = guard.Lock();` em um único ponto e retorna `GetStagingBuffer(size, usage, deferred)`.
     - `FreeDeferred`, `TickFrame` e `ReleaseIdleBuffers` mantêm `guard.Lock()` incondicionalmente.
  3. Em `src/video_core/renderer_vulkan/vk_rasterizer.cpp:642`: passar o predicado `OnLender()` de `render_thread.get()` para `staging_pool.Share(...)`.
- **Testes e mutantes (`src/tests/video_core/render_thread.cpp`, `tools/frame-stats-harness`):**
  - Casos puros cobrindo as 6 entradas de `RouteStagingRequest` e `SharedGuard::OnStreamOwner()` (inclusive `Share()` sem predicado = conservador).
  - Teste concorrente sob **TSan**: `Channel<>` real com `AdoptLender()`, E martelando `StreamNoLock` (escrevendo estado plano do stream) + fallback periódico em `CacheLocked` sob `guard.Lock()`, concorrentemente com R e uma 3ª thread martelando `CacheLocked` sob `guard.Lock()`. Mutantes no novo trecho de `render_thread.h`.

#### 2. `PD2-E5-H1` — `HandleCapture` em arena sem zero-init (E) + zero cópia dupla (R)

- **Problema (medido):** no perfil `db6007d`, `GraphicsPipeline::CaptureHandles` custa **4,5% de `GPUBack`** (com `std::vector::resize` / `memset` em **1,25%**, porque `AddBlock` chama `block.bytes.clear()` em `render_view.h:639` e `CaptureHandles` chama `block.bytes.resize(span)` em `vk_graphics_pipeline.cpp:678, 720` imediatamente antes de sobrescrever todos os bytes). Em R, `buffer_texture_bytes.assign(captured->bytes.begin(), captured->bytes.end())` (`vk_graphics_pipeline.cpp:2029`) custa **1,28% de `GPURender`** (mesma cópia em `cbuf_handles`, `:2368`).
- **Por que não pular `ReadBlockUnsafe` via `map_generation`:** escritas da CPU do guest em páginas limpas (não GPU-modified) não avançam `CommandMapGeneration()` nem tocam o `buffer_cache`; pular `ReadBlockUnsafe` sem rastreio de escrita da CPU perderia atualizações de handles feitas pela CPU. Este item corta os custos medidos sem relaxar coerência.
- **Forma exata:**
  1. Em `src/video_core/render_view.h`:
     - `BlockCapture` troca `std::vector<std::uint8_t> bytes` por `std::size_t offset{}; std::size_t size{};`.
     - `HandleCapture` (não-copiável, movível; verificado que nenhum chamador o copia) mantém `std::unique_ptr<std::uint8_t[]> arena;` + `std::size_t arena_capacity{};` + `std::size_t arena_used{};`.
     - `Clear()` zera `arena_used = 0` (mantém `arena` e `arena_capacity`: zero alocação e zero `memset` em regime).
     - `AllocateBlockBytes(BlockCapture& block, std::size_t size) -> std::span<std::uint8_t>`: se `size == 0`, grava `{arena_used, 0}` e retorna `{}`. Se `arena_used + size > arena_capacity`, cresce geometricamente (`std::max(arena_used + size, arena_capacity * 2)`, checando overflow) com `std::make_unique_for_overwrite<std::uint8_t[]>(new_cap)` (C++20, sem zero-init) e preserva `[0, arena_used)` com `std::memcpy` quando `arena_used > 0` (para não perder blocos anteriores do mesmo draw). Grava `block.offset = arena_used; block.size = size; arena_used += size;` e retorna o span gravável. **Contrato (`H1-D1`):** o span devolvido é invalidado pela próxima chamada a `AllocateBlockBytes` (a arena pode crescer e realocar); o chamador deve preencher o bloco antes de alocar o próximo e nunca guardar spans entre chamadas.
     - `BlockBytes(const BlockCapture& block) const noexcept -> std::span<const std::uint8_t>`: retorna `{arena.get() + block.offset, block.size}` (ou `{}` se `block.size == 0`).
     - `CompareBlock` recebe `const HandleCapture& capture, const BlockCapture* captured, std::uint64_t base, std::uint64_t past_bound_bytes, std::span<const std::uint8_t> bytes` (compara `capture.BlockBytes(*captured)` com `bytes`).
  2. Em `src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`:
     - **Em `CaptureHandles` (`:677-688`, `:718-722`):** usa `capture.AllocateBlockBytes(block, ...)` e escreve direto no span devolvido. Verificado: `CbufArrayRead::ReadBlock` (`cbuf_array_read.h:37-44`) zera explicitamente a cauda past-bound (`std::memset`), e `memory.ReadBlockUnsafe(base, dst.data(), span)` preenche todos os `span` bytes — nenhum byte não-inicializado é lido. `CaptureCleanRange` (`PD2-E4e-B1`) permanece intacto; falha chama `refuse()` → `capture.Clear()`.
     - **Em `ConfigureSplitImpl` (`:1899-1912`, `:2020-2144`):** introduzir `std::span<const u8> buffer_texture_view{}`. Quando `reading_capture`: `buffer_texture_view = active.capture->BlockBytes(*captured);` (elimina `buffer_texture_bytes.assign(...)`). Quando `!reading_capture`: lê em `buffer_texture_bytes` e aponta `buffer_texture_view = buffer_texture_bytes`. `read_buffer_texture_word`, `NoteHandleTableBytes`, a checagem de hit (`std::ranges::equal(cached->bytes, buffer_texture_view)`), `decoded.cacheable` e o miss (`decoded.bytes.assign(buffer_texture_view.begin(), buffer_texture_view.end())`) leem de `buffer_texture_view`.
     - **Em `cbuf_handles` (`:2360-2455`):** mesma troca por `std::span<const u8> cbuf_words_view{}` (elimina `cbuf_words.assign(...)` quando `reading_capture && captured != nullptr`).
     - **Tempo de vida:** `active.capture` pertence exclusivamente a R durante todo `ConfigureSplitImpl` (até avançar `played`); `buffer_texture_view` e `cbuf_words_view` nunca escapam da função (no miss de `BufferTextureHandles`, os bytes são copiados para `decoded.bytes`).
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`, `tools/frame-stats-harness`):**
  - Cobrir `HandleCapture` com: múltiplos blocos no mesmo draw forçando crescimento da arena no 2º bloco (verificando que os bytes do 1º bloco ficam intactos!), bloco de tamanho 0, `Clear()` + reuso sem realocar (mesmo ponteiro `arena.get()` quando cabe), `CompareBlock` (miss, hit, bytes diferentes, tamanho diferente, base/past_bound diferentes), e `Seal()`/`FindBlock()`. Rodar O2, ASan+UBSan, TSan + mutantes em `render-view-mutants.py`.


<!-- moved from docs/draw-path-plan.md -->

### 32.17 Parecer do diff de `PD2-E5-T1/A1/A2` (`10e9c77`) e do desenho `32.16` (`S1`, `H1`) sobre `1629a8f8` (revisor, 2026-11-19)

**Veredito:** aprovado nas duas partes. [B] abertos: nenhum. `S1` e `H1` podem ir ao codador.

- **[D] T1-D5:** `GetFramebufferId` drena também quando acha a chave no mapa; com remoção pendente, isso realiza um
  clear adiado que o draw seguinte poderia ter juntado ao seu render pass. Só depois de um `UnmapMemory` com framebuffer
  atingido; custo de imagem nenhum. Alternativa: drenar só no ramo `is_new`, antes do `insert` (o que 32.11 pedia).
- **[D] T1-D6 (conferido, sem defeito):** no encerramento o scheduler pode guardar `deferred_clear` apontando para um
  framebuffer adiado; o `scheduler.Finish()` do destrutor do rasterizador o realiza com o texture cache ainda vivo
  (`vk_rasterizer.cpp` `~RasterizerVulkan`), e o scheduler não grava mais nada depois. Se essa ordem mudar, o dreno tem de
  entrar antes do `Finish`.
- **[D] S1-D1:** o desenho muda o caminho de R sem dizer: hoje os uploads pequenos de textura de R
  (`TextureCacheRuntime::UploadStagingBuffer`, `vk_texture_cache.cpp:1034`, chamado em `RefreshContents` no `ClearOn` de R)
  usam o stream buffer; com `RouteStagingRequest`, R vai sempre a `GetStagingBuffer` (buffers dedicados por nível).
  É correto, mas R está no caminho crítico (32.10). Alternativa: o relato conta os pedidos de R que caem no cache por
  janela, e a rodada do Windows mede R busy contra `10e9c77`.
- **[D] S1-D2:** o perfil não separa contenção de custo fixo do `std::mutex` do `msvcp140`; o ganho dos 5,58% vale
  nos dois casos para E, mas R passa a pegar o lock em todo upload. Medir, não presumir.
- **[D] H1-D1:** o span de `AllocateBlockBytes` não sobrevive à próxima chamada (a arena pode crescer e mudar de
  endereço). O desenho deve dizer isso no contrato e o teste de crescimento deve mostrar que `CaptureHandles` não guarda
  span de um bloco anterior (hoje cada bloco é escrito antes de alocar o próximo: conferir no diff).
- **Fora do diff:** nada.

Conferido (parte 1): só `UnmapMemory` passa `Defer`; `TickFrame` drena antes do coletor e dos anéis; `RemoveFramebuffers`
com `Flush` drena antes do próprio flush; `ClassifyAcr`/`HcrMayBeActiveAfterSlow` seguem 32.11 e 32.12 A2-D1; o pacote
`EndConditionalRendering` não toca `samples_budget`. Conferido (parte 2): os campos do stream são disjuntos das três caches
em `vk_staging_buffer_pool.cpp`; `IsFree` sem lock passa por `capped_ticks`, já compartilhado por E e R; o caminho de
fallback de `GetStreamBuffer` vira `nullopt` sem mudar a atualização dos iteradores. **Rodou:** leitura do diff e do
desenho. **Não rodou:** harness, mutantes e `msvc-check` (relatados em 32.15 com contagem, sem divergência com o diff);
Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.18 Entrega de `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`) (codador, 2026-11-19)

- **Estado:** entregue no `dev`, pronto para revisão do diff (`inbox/reviewer.md`) e validação Windows.
- **Implementado:**
  - `PD2-E5-S1` (`66cbd7a`): `StagingRoute`, `RouteStagingRequest` e `SharedGuard::Share(on_owner, context)` + `OnStreamOwner()` em `src/video_core/render_thread.h`; `TryGetStreamBuffer` sem chamar `GetStagingBuffer` e `guard.Lock()` único fora de `StreamNoLock` em `vk_staging_buffer_pool.{h,cpp}`; `staging_pool.Share` passando `OnLender()` em `vk_rasterizer.cpp:643`; 2 casos novos (puro + TSan com `Channel<>` real: E em `StreamNoLock` + fallback vs R e 3ª thread) em `tests/video_core/render_thread.cpp` e 7 mutantes `s1-*` em `render-thread-mutants.py`.
  - `PD2-E5-H1` (`127f916`): `BlockCapture` com `offset`/`size`, `HandleCapture` move-only com arena `std::unique_ptr<std::uint8_t[]>` via `std::make_unique_for_overwrite`, `AllocateBlockBytes` (com contrato `H1-D1` documentado: span invalidado na próxima alocação), `BlockBytes` e `CompareBlock(capture, ...)` em `src/video_core/render_view.h`; `CaptureHandles` escrevendo direto no span e `ConfigureSplitImpl` (`prepare_buffer_table`, `buffer_handles`, `cbuf_handles`) lendo via `std::span<const u8>` sem `assign()` em `vk_graphics_pipeline.cpp`; testes de crescimento preservando bloco anterior, bloco 0, reuso de arena após `Clear()`, `CompareBlock` e `Seal`/`FindBlock` em `tests/video_core/render_view.cpp` e 5 mutantes `h1-*` em `render-view-mutants.py`.
- **Verificação na nuvem:**
  - `frame-stats-harness` O2 e ASan+UBSan: **420 casos / 654.925 asserções** (654.914 após S1); TSan (`setarch x86_64 -R`, `g++` com `-Wno-maybe-uninitialized` pelo falso positivo pré-existente do GCC 12 em `render_view.cpp:880`): `[render-thread]` **28 casos / 80.276 asserções** e `[render-view]` **30 casos / 13.533 asserções**.
  - Mutantes: `render-thread-mutants.sh s1-*` **7/7** mortos (controle `0/28`); `render-view-mutants.py h1-*` (`CXX=clang++` pelo mesmo `-O1` em `render_view.cpp:880`) **5/5** mortos (controle `0/30`).
  - `msvc-check` sobre `origin/dev`: **4 verificados, 4 `not checked`** (`vk_graphics_pipeline.cpp`, `vk_rasterizer.cpp`, `vk_staging_buffer_pool.{h,cpp}` por `boost` ausente na nuvem), **0 achados**.
- **Não rodou na nuvem:** compilação MSVC/Vulkan dos 4 arquivos acima, partida no Windows e medição de `R busy`/FPS vs `10e9c77` (`S1-D1`/`S1-D2`).


<!-- moved from docs/draw-path-plan.md -->

### 32.19 Parecer do diff de `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`) sobre `5401baf4` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum.

- **[D] S1-D3:** o relato não traz a contagem pedida em S1-D1 (uploads de R que caem no cache travado); sem ela, a
  rodada do Windows só vê o efeito somado em `R busy`. Alternativa: um contador barato atrás de `BackStats::Enabled()`
  no ramo travado de `Request`, por thread (E ou não).
- **[D] S1-D4:** `SharedGuard` guarda um ponteiro cru para o `Channel`; `Request` depois do `Stop`/destruição do canal
  leria memória solta. Hoje nenhum destrutor pede staging depois disso; se algum passar a pedir, o `Share` precisa ser
  desfeito antes do `render_thread.reset()`.
- **[D] H1-D2:** a arena de cada um dos 64 slots só cresce (até o maior draw visto) e nunca encolhe; aceitável, mas a
  memória fica fora do relatório de VRAM/RAM.
- **Fora do diff:** nada.

Conferido: o caminho sem lock só serve quem é `OnLender()`, e o fallback de `TryGetStreamBuffer` volta `nullopt` depois
de atualizar os iteradores, como antes, e cai no `GetStagingBuffer` travado; `Share()` sem predicado continua
conservador. Nos dois pontos de `CaptureHandles` o span da arena é preenchido antes da alocação seguinte (contrato
H1-D1); `buffer_texture_view` e `cbuf_words_view` não saem de `ConfigureSplitImpl`, e o miss ainda copia para
`decoded.bytes`; os slots de `PostedDraws` (`std::array`) só são reescritos depois do `WaitPlayed`, como antes.
**Rodou:** leitura do diff. **Não rodou:** harness, mutantes e `msvc-check` (relatados em 32.18 com contagem, sem
divergência); compilação MSVC dos `vk_*`; Windows.


<!-- moved from docs/draw-path-plan.md -->

### 30.6 A trás publica as palavras de semáforo que suas liberações escrevem (planejador, 2026-11-19; três commits `acquire answer from the words the back published`..`puller: acquire_answer answers from the words the back published`; padrão `drain`; revisão devida; só testes dirigidos)

- **Por que:** medido no Zelda (log `205341`, `62ffef9a`): acquires custam 441 ms/s de espera da frente, e os
  acquires prontos depois do dreno foram liberados por QMD 280/s, QMD add 635/s, report 3D 119/s, sem origem 412/s;
  **puller 0/s**. O `noted` de 30 só anotava o puller: respondia 0/s neste jogo.
- **Regra (`engines/acquire_answer.h`, `PublishedWords`, `Decide`):** a trás publica, numa tabela de escritor único
  com atômicos, o valor e a posição de cada palavra de semáforo que uma liberação sua escreve (payload do cache de
  queries: puller, report 3D, QMD release, DMA; e o QMD add), pela chave do endereço de dispositivo escrito. A
  frente responde o acquire GEQUAL por esse valor publicado, sem ler memória do jogo, e faz a próxima lista esperar
  a posição publicada. Liberação anotada na fila continua decidindo antes.
- **Não segue o `FrontQmdView` do xLichx:** o nosso escalonador lê o descritor quando o QMD roda (o SDK o corrige
  enquanto espera); prever na frente pediria ler descritores adiantados. **Não respondido:** QMD ainda na fila,
  contado em "no queued release while compute was queued".
- **Deixa declarada:** a tabela não vê escrita da CPU do jogo nem escritores que não publicam; palavra que só
  avança. `verify` conta `wrong` e `decreased` e loga as primeiras.
- **"Sem origem" da estatística:** tabela de 1.024 células por endereço virtual, só dos produtores que anotam; cai
  ali o report sem liberação, alias da página, colisão e a CPU do jogo (hipótese: a maior parte).
- **Rodou:** `[acquire-answer]` 15 casos (`-O1`, TSan), caso do back-stats, 47 mutantes mortos, msvc-check 0
  achados. **Não rodou:** ganchos do `query_cache.h` e laço da trás sem harness; baterias; build real; jogo.


<!-- moved from docs/draw-path-plan.md -->

### 30.7 Rodada das políticas em `71204fc` e virada de padrões no `dev` (planejador, 2026-11-19; `logs/2026-11-19-politicas-71204fc/`)

Cinco partidas no mesmo build (`71204fc`, Zelda na sacada, `EDEN_BACK_THREAD_STATS=1`, `Aggressive`, `Bc3`, `gpu_accuracy=Low`, `render_thread=off`; medido por `perf_report.py`):

- **Base (`223703`, 78..98 s, sd 1,4%):** 19,30 FPS, **51,8 / 51,5 / 59,0 ms**, 2.816 draws/q, frente 26,8 ms/q (3.300 drenos/s), trás 14,54 µs/draw, cauda 787/min >50 ms, `1% low` 6,6 FPS.
- **`acquire_answer=verify` (`224021`, conferência, não mede velocidade):** **0 erros na sessão inteira** (`late=0`, `unlanded=0`, `wrong=0`, `decreased=0`); ~875/s respondidos por publicação (`QMD` 469/s + `QMD add` 406/s; `3D report` 0/s).
- **`acquire_answer=noted` (`224356`, 76..96 s, sd 0,7%):** 20,52 FPS, **48,7 / 48,5 / 54,0 ms (−3,1 ms / −6,0%)**, 2.963 draws/q (+5,2%), frente 23,9 ms/q (**2.550 drenos/s, −23%**), trás 12,96 µs/draw, `1% low` 7,6 FPS. Sobras medidas: `not gequal` 1.498/s (515 novos + 983 polls), `not met` 1.065/s; `no queued release while compute was queued` 0–3/s (**retirada:** previsão de QMD na frente não se constrói).
- **`native_acquire_fences=quiet` (`224554`, 58..78 s, sd 7,6%):** 20,09 FPS, **49,8 / 47,8 / 60,4 ms (−2,0 ms média / −3,7 ms med)**; últimos 12 s (70..82 s) estáveis em 20,7 FPS e 60,9k draws/s (`1% low` 11,6 FPS).
- **`front_publish=back-idle` (`224731`, 50..70 s, sd 9,8%):** 21,28 FPS, **47,0 / 45,8 / 54,7 ms (−4,8 ms média / −5,7 ms med)**; `back_idle` agiu 16k–18k/s, cortando a pausa média da trás ociosa de 27,5 → 10,8 µs (sono 4% → 1%). Ressalva: janela automática ainda assentava (−19%, 678 quadros); 58..74 s fechou 22,2 FPS (`1% low` 11,4 FPS, 65,4k draws/s).
- **Decisão (Parte 1 em `inbox/coder.md`, classe mecânica):** virar os 3 padrões no `dev` (`front_publish=back-idle`, `acquire_answer=noted`, `native_acquire_fences=quiet`), mantendo `batch`, `drain` e `force` selecionáveis; atualizar `docs/env-switches.md` e `policy-harness` (`scenarios.py`). Antes do `main` permanecem devidos: revisão de `acquire_answer` (30.6), `acquire_answer=verify` no FE, conferência de imagem/FE/DK para `quiet` e A/B assentado de `back-idle`.
- **Estado (POL-FLIP, codador, 2026-11-19):** virados em `policy_registry.h` (`native_acquire_fences` 1→2, `acquire_answer` 0→1, `front_publish` 0→1); `force`, `drain` e `batch` continuam selecionáveis e o log diz a origem `default`. Testes e mutantes de `policy-harness` ajustados; `scenarios.py` não nomeia essas políticas e não mudou. Nenhuma lógica de política mudou.


<!-- moved from docs/draw-path-plan.md -->

### 32.21 Parecer do desenho `32.20` (Lote 1) sobre `32dd3f5f` (revisor, 2026-11-20)

**Veredito:** bloqueado. [B] abertos: `C3-E1-B1`, `PD2-E5-M1-B1`. `C3-E2`, `PD2-E5-B5` e `PD2-E5-D1` aprovados.

- **[B] C3-E1-B1:** `Meets(op, in.published.value, in.value)` com `AcquireEqual` responde pelo valor publicado, mas
  `PublishedWords` não vê escrita da CPU do jogo (`acquire_answer.h:166-168`) e só a suposição de que o valor sobe
  protege o `GEQUAL`. Para o `EQUAL` ela não protege: palavra publicada 1, CPU volta a 0, novo acquire `== 1` resume
  pelo 1 velho. Semáforo de igualdade é justamente o que costuma ser zerado pela CPU. Fecha quando: com
  `AcquireEqual`, só `QueuedKind::Known` responde (`MetByQueued`, ordenado pelo back como o hardware); um publicado que
  satisfaz vira `NotMet` (no fresco drena e lê; no poll cai na válvula), e o teste cobre "publicado igual, mas CPU
  escreveu depois" sem resumir.
- **[B] PD2-E5-M1-B1:** `NoteRenderTargets` roda em todo `TryPostDraw`/`TryPostClear` com `render_thread=on`, sem olhar
  a política, e traduz o RT página a página de 4 KiB (`kPageBits = 12`): um RT de cor de 1440p tem ~3.600 páginas, e o
  zeta outro tanto, a cada `rt_dirty`. Com `macro_query_reads=exact` (o padrão) é custo puro no caminho por draw. Fecha
  quando: a marcação só roda com `stale` ativo, e traduz por faixa contígua (por exemplo, por página grande do
  `MemoryManager`, ou pelo intervalo devolvido por uma tradução que garanta contiguidade), com a contagem de traduções
  por quadro no diagnóstico.
- **[D] C3-E1-D1:** os polls não são cadenciados por timer: há um poll por lote que o front processa com canal
  suspenso (`scheduler.cpp:53`) e outro no ocioso, que também drena (`OnPoll`, `DrainCause::Idle`), seguido de
  `sleep_for(1 ms)` (`gpu_thread.cpp:66`). "Cortar os ~985/s" é hipótese: parte vira drain de ocioso ou de válvula. O
  log precisa separar `poll_valve`, `poll_idle` e `poll_waits` para o `EQUAL`.
- **[D] C3-E2-D1:** um QMD inline anotado cujo dispatch depois falha (`native_execution_failed`) ou é adiado pelo
  `NativeQmdScheduler` resume o acquire sem que o release aterrisse. Sem a nota, o canal ficaria suspenso; com ela, o
  `verify` precisa contar como `Unlanded`, e o relato deve dizer quantos houve.
- **[D] C3-E2-D2:** o `KnownAdd` sobre o publicado vale sob a mesma suposição de valor que só sobe que já se aceita
  para o `GEQUAL` (um release absoluto não anotado, de QMD não-inline, que zere a palavra antes do add quebra a soma). Declarar
  isso na política, como o `GEQUAL` declara.
- **[D] M1-D2:** a marca de RT é pegajosa (página que teve RT sempre exige R); bom para exatidão, mas o contador de
  leituras de macro respondidas sem R vai mostrar se as páginas de report nunca coincidem com RT antigo.
- **Fora do diff:** `sleep_for(1 ms)` no ocioso com canal suspenso (`gpu_thread.cpp:66`) dorme o que o timer do Windows
  der (1 ms só com resolução ajustada); o log já tem `sleeping on suspended channels` (~0,3 ms/s hoje), então não é o
  teto agora. [D].

Conferido: os releases de QMD saem só de `scheduler.Signal` no back (`kepler_compute.cpp:155-189`), e o caminho `0x107`
grava os 256 bytes e sinaliza a ação 3 (`:124-141`), coerente com a extração no front; `ReasonBeforeNotes` mantém
`ReleasesLate` antes das notas, então QMD com release atrasado continua drenando; `FragmentBarrier` só chama
`RequestOutsideRenderPassOperationContext` e `TiledCacheBarrier` tem corpo vazio; a guarda do M1 cobre os três caches e
o laço de oclusão medido (18,3k leituras de macro/s, 17,4k esperas). **Rodou:** só leitura. **Não rodou:** harness,
mutantes, `msvc-check` (sem diff).


<!-- moved from docs/draw-path-plan.md -->

### 32.23 Parecer do delta `C3-E1-B1` e `PD2-E5-M1-B1` sobre `5bbd9bdc` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Com o circuit breaker abaixo: `C3-E1`, `C3-E2` e `PD2-E5-D1` vão ao
codador; recomendo reter `PD2-E5-M1` e `PD2-E5-B5` até a medida do front.

- **Circuit breaker (`docs/roles/reviewer.md`, anti-visão de túnel):** o E⇄R já teve seis entregas sem mover o FPS
  (E4e, E5, T1, A1/A2, S1, H1), e base e combo batem no mesmo teto de ~22–23 FPS. A causa comum medida está no lado
  oposto: ~2,8k drains/s do front, ~46% do tempo dele (`ConversaDefinitiva.md`, Rodada 4). `M1` e `B5` são mais duas
  peças no E⇄R, cujo ganho previsto (~1 FPS) só aparece com o front destravado. Recomendo um build só com `C3-E1`,
  `C3-E2` e `D1`, medido na base e no combo; `M1`/`B5` continuam aprovados e entram no build seguinte se o front mover a
  métrica. A decisão é do usuário.
- **[D] Premissa não provada do `C3-E2`:** o desenho supõe que os ~1.120/s `fresh not met (then drained)` esperam
  releases de QMD **inline**. O que está medido é outra coisa: ~90% das chamadas de `ProcessNativeMethod` vêm do
  `0x107`, e há 283/s de releases QMD e 461/s de `QMD add`. Nada liga o acquire drenado ao produtor do release que ele
  espera. Se a maior parte for `QMD add` com `AcquireEqual`, ou release de QMD não-inline, o `C3-E2` não corta.
  Alternativa barata no `D1`: por acquire drenado, contar o `producer` da última nota ou publicação na palavra (puller,
  QMD inline, QMD add, QMD não-inline, nenhum).
- **[D] M1 (para quando entrar):** `GetSubmappedRange` percorre por página grande e corta onde o endereço de
  dispositivo não continua (`memory_manager.cpp:908-960`), com vetor local (o problema citado em `:287-290` era o
  rascunho compartilhado do `Unmap`); concorrência com o `Unmap` coberta pelo `GuardStable`.

Conferido: `C3-E1-B1` fecha como pedido (no `AcquireEqual` só a nota `Known` responde; publicado vira `NotMet`, com
teste do poll pela válvula); `M1-B1` fecha (portão pela política, um `GpuToCpuAddress` por segmento, contagem de
segmentos). **Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).


<!-- moved from docs/draw-path-plan.md -->

### 32.10 Rodada Windows `db6007d` (planejador, 2026-11-19; Zelda sacada, 2 partidas, `perf_report.py`)

- **Base** (`20261119-182243_Main_base_db6007d.txt`, janela 58..78 s, 446 quadros, 2923 draws/q): **22,34 FPS** (média 44,8 ms, mediana 44,5 ms, p95 49,8 ms, sd 1,3%), back busy 77,7% (34,8 ms/q), front esperando back 46,5%.
- **Combo `render_thread=on + gpu_thread_placement=pin + guest_counter_read=inline`** (`20261119-182426_Main_custom_db6007d.txt`, janela 54..78 s, 492 quadros): **20,53 FPS** (média 48,7 ms, mediana 48,1 ms, p95 52,8 ms, `>100 ms: 0/min` na janela), subindo +1,26 FPS vs `19e4854` (19,27 FPS).
- **Verificado no log:**
  1. `ResetCounter` postado funcionou: `counter resets posted 53031/s`, `counter reports posted 53783/s`, `draws posted 58149/s`, `run on E for samples room 1108/s`.
  2. **Alarmes de contrato zerados:** `samples drains in a posted packet = 0` (`E5-D5` não disparou), `on E 0`, `on R 0`, `draws off R 0`, `cache lock 0`, `cap 0`, `handle misses 0`, `read ahead 0`; `counter reads 0/s` em todos os cores (`inline` ok).
  3. **Próximo gargalo de `render_thread=on`:** ainda há **`E caught R up by entry: query 26006/s`** (R fica 67,1% ociosa) — os únicos chamadores restantes de `CatchUpSite::Query` são `AccelerateConditionalRendering()` (`vk_rasterizer.cpp:3258`) e `Query` não-samples.
  4. **Alarme real capturado (`third thread = 18` em jogo + shutdown):** `FlushDeferredClear` chamado por `CPUCore_3` (em `OnCPUWrite` durante carga) e `EmuControlThread` (no shutdown) fora de E/R (`texture_cache.h:885, 3270`).
- **Perfil de CPU `db6007dc4f-Ocarina.json` (15,46 s, `on+pin+inline`, `EDEN_BACK_THREAD_STATS=1`; `GPUBack` = 81,2% de 1 núcleo, `GPURender` = 67,5% sendo 48,4% spin em `Loop`):**
  - E descarregou ~30% de trabalho para R, mas devolveu **~32,7% de `GPUBack`** em overhead próprio de `render_thread=on`:
    1. **`Channel<64>::Park` = 22,53% da `GPUBack`:** `AccelerateConditionalRendering` **9,21%** (`Park` 8,23%), `LendDraw` (mesh) **3,74%** (`Park` 3,35%), `ResetCounter` (estouro de `samples_budget`) **3,08%** (`Park` 3,03%), `TryPostQuery` → `BeginPostedPacket` → `WaitPlayed` (anel de 64 cheio) **3,10%** (`Park` 2,99%), `FragmentBarrier` **2,56%** (`Park` 2,48%), `AccelerateInlineToMemory` **2,97%**.
    2. **Empacotamento/cópia por pacote = ~10,2% da `GPUBack`:** `RenderViewState::Fill` + `RenderView::Pack<3584>` (**~5,7%**, rodando até em `EndPostedPacket` de `ResetCounter` e `Query`, 106k/s, e em `CatchUpRender` de `Inline`) + `CaptureHandles` (**4,50%**, incluindo `vector::resize` 1,25%).
  - **Fora de `render_thread=on`:** `BackLoopImpl` self 10,66%, `RtlReleaseSRWLockExclusive` 6,07%, lado buffers em E 22,4%, `FrontRunMacro` alocando heap (`malloc`/`free` ~6,1% da `GPU`), e `CPUCore_0` (94,2%) com 15,2% em `slow reads` de páginas cached não GPU-modified (6,6–9,5M/s).
- **Releitura do perfil e do log (planejador, 2026-11-19; sobre `a131843`):**
  - **Retirada:** "anel `Channel<64>` cheio, subir para 256 zera"; o log dá `full 0/s` e high-water 63–64: a espera é a do slot de payload (`BeginPostedPacket`, `WaitPlayed(number - slots.size())`), e cada slot tem ≥18 KB (`ViewUpdate::words`). Vira experimento medido (128/256), não ganho certo.
  - **Retirada:** "`RtlReleaseSRWLockExclusive` 6,07% é `buffer_cache.mutex`, vale para a base"; 5,58 vêm de `StagingBufferPool::Request` → `_Mtx_unlock`, e o `SharedGuard` só trava com `render_thread=on` (`render_thread.h` `SharedGuard::Lock`): overhead do modo, total ~38% de `GPUBack`.
  - **Retirada:** "`BackLoopImpl` self é custo"; é o E girando à espera do front (`gpu_split.cpp`, 8192 spins; log `back idle 20%`). Com o `Park` 22,5%, ~1/3 da CPU do E é espera.
  - **Retirada:** "`Fill` em Reset/Query é desperdício puro"; `Fill` é delta (`PackAtDraw` limpa `written`): pular só adia os pares; e `PlayOutsideDraw` aplica a view antes do report. "`FragmentBarrier` grava um barrier": chama `RequestOutsideRenderPassOperationContext` (fecha o render pass).
  - **Retirada:** projeção 28–32 FPS; cortar 25% do E inteiro no caminho crítico dá ~25,6 FPS. As esperas não somam: ACR ~2,7 µs por catch-up, `FragmentBarrier` ~15 µs, budget ~22 µs, mesh ~21 µs; com 31,6k catch-ups/s em 165k pacotes/s, tirar um ponto move a espera para o próximo (hipótese). Os 2.604 drains/s do front também expõem o atraso de R.
  - **Fora da conta (medido no perfil):** R está no caminho crítico (~16 ms/quadro): decodificar tabelas 3,3%, `CompactTextureTable::Build` 2,6%, `PushImageDescriptors` 4,8%, cópia dos bytes capturados 1,28% (dupla com `CaptureHandles`), `CounterReportAt` com heap ~1,3%. Sonda: `NoteHandleTableBytes` 1,85% de R só com stats. ACR (`query_cache.h` `AccelerateHostConditionalRendering`) só precisa do cache nos modos condicionais; `True`/`False` ou override ≠ `UseRenderEnable` dispensam catch-up (falta contador por modo). O combo mistura três chaves: os −1,8 FPS não são só do `render_thread`.


<!-- moved from docs/draw-path-plan.md -->

## 31. PD-2 E4e: tabelas de handle postadas em `render_thread=on` — desenho fechado (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** em `vk_graphics_pipeline.cpp`, `GraphicsPipeline::CaptureHandles` recusa `desc.buffer_source.enabled || desc.index_program != ~0U || desc.count >= 16`. Na partida de 29.18, isso causou **11.500 empréstimos/s** (`handle_tables`, >90% dos empréstimos), reduzindo o avanço de E sobre R para ~2 draws.
- **Mecanismo:**
  1. Em `src/video_core/render_view.h` (puro): estender `HandleCapture` (ou tipo irmão no mesmo header) para guardar, além das palavras soltas, capturas de **blocos de tabela** (para `Kind::CbufArray` e `Kind::Table`, indexados por `(stage, desc_index)` ou chave determinística de ordem no `for_each_stage`: `bytes`, `base`, `past_bound_bytes`, `valid`) e **registros únicos** (para `Kind::Record`: `outcome`, `tic`, `tsc`, `unbound`, `unbound_bank`, `unbound_source`, `index`, `base`, `size`). Adicionar novo `LendReason::HandleTableGpuModified` (antes de `HandleTables` ou no lugar quando o motivo é página modificada pela GPU) e seu nome em `LendReasonName`.
  2. Em `vk_graphics_pipeline.cpp` (`CaptureHandles`) e `vk_rasterizer.cpp` (`TryPostDraw`, em E **sem segurar mutex de cache** e antes de `BeginPrepare`):
     - `Kind::CbufArray` (`!buffer_source.enabled && count >= 16`): E valida limites/wrap e `!OverlapsSyncpointShim` (mesmas regras de `cbuf_handles`), lê o bloco com `CbufArrayRead::ReadBlock` para `slot.capture` e segue. Se não couber/overlaps shim, retorna `HandleTables` (empresta).
     - `Kind::Table` (`buffer_source.enabled && count > 0`): E valida `table_base` (`base`, `size`, `IsFullyMappedRange`); consulta sob `buffer_cache.mutex` (somente leitura, sem `DownloadMemory` nem `scheduler`) se algum subsegmento de `[base, base+source.size)` é `IsRegionGpuModified`. **Se limpo:** copia `span` bytes de `gpu_memory` para `slot.capture` e posta. **Se GPU-modified:** retorna `HandleTableGpuModified` (empresta pelo caminho seguro já existente — zero `DownloadMemory` em `TryPostDraw`, zero risco de `PD2-E4-B2`).
     - `Kind::Record` (`index_program != ~0U`): E avalia `index_program` pelos cbufs, lê `base`/`size` da raiz e resolve o registro único sem download; se a faixa do registro está mapeada e **não é GPU-modified** (`IsRegionGpuModified` sob `buffer_cache.mutex`), captura o resultado em `slot.capture` e posta; se for GPU-modified, empresta com `HandleTableGpuModified`.
  3. Em `ConfigureSplitImpl` (`RHalf`, em R): quando `RenderView::active_capture.capture` tem a entrada capturada para `Kind::CbufArray`, `Kind::Table` ou `Kind::Record`:
     - Em `CaptureUse::Read` (`render_thread=on`): R **não chama `download_table` nem lê `gpu_memory`**; consome os bytes/registro direto da captura, alimentando `buffer_texture_handles` e `single_record_handles` normalmente (exclusivos de R) e preservando todos os logs/contadores de elemento excluído/nulo.
     - Em `CaptureUse::Compare` (`render_thread=verify`): R compara os bytes/registro capturados contra a memória/resolução normal e conta qualquer diferença em `handle_diffs` ou ausência em `handle_misses` (ambos têm de ser 0).
- **Dono, thread e lifetime:** `slot.capture` vive em `PostedSlot` (reusado só após `WaitPlayed`); E escreve antes de `Post`, R só lê durante `PlayDraw`. `buffer_texture_handles` e `single_record_handles` do `GraphicsPipeline` são tocados só por R (tanto em `PlayDraw` quanto em `LendDraw`). `buffer_cache.mutex` é tomado em E **antes** de `BeginPrepare` e nunca em R.
- **Não muda:** caminho `render_thread=off` e `lent`; `DownloadMemory` de tabelas modificadas pela GPU (fica no caminho emprestado); invariantes `PD2-E4-B1..B8`.
- **Testes:** novos casos em `src/tests/video_core/render_view.cpp` (captura/leitura/comparação de `CbufArray`, `Table` e `Record`, hit/miss/diff, `HandleTableGpuModified` em `ClassifyKind`/`LendReasonName`) + mutantes correspondentes no script de mutantes de `render_view.h`; `frame-stats-harness` em O2/ASan/TSan; `msvc-check`.
- **Medidas e validação:** Windows Zelda sacada (`render_thread=verify`: `handle_misses == 0`, `handle_diffs == 0`; depois `render_thread=on`: `handle_tables` cai de ~11.500/s para perto de 0, e `HandleTableGpuModified` mostra se há tabelas dinâmicas na GPU).
- **Deixas do revisor:** nenhuma específica; preserva todas as guardas de E4.
- **Pare se:** algum caminho de `ConfigureSplitImpl` para tabela/record precisar de `buffer_cache` em R, ou se `IsRegionGpuModified` em `TryPostDraw` puder disparar `CatchUpRender` sob trava (`PD2-E4-B2`).


<!-- moved from docs/draw-path-plan.md -->

### 32.22 Fechamento dos deltas `C3-E1-B1` e `PD2-E5-M1-B1` (planejador, 2026-11-19; sobre `13a7230b`)

Só os dois `[B]` de 32.21 (vale este texto sobre os pontos correspondentes de 32.20 itens 1 e 3):

1. **`C3-E1-B1` (fechado):** em `AcquireAnswer::Decide` (`src/video_core/engines/acquire_answer.h`):
   - `QueuedKind::Known`: continua usando `Meets(in.op, in.queued.payload, in.value)` para `AcquireGequal` e `AcquireEqual` (`MetByQueued`, ordenado pelo Back na fila como o hardware).
   - `in.published.found` (sem nota em fila): **somente `OpAcquireGequal`** pode retornar `Answer::MetByPublished`. Para **`OpAcquireEqual`**, qualquer `in.published.found` (inclusive quando `in.published.value == in.value`, onde a CPU do guest pode ter zerado a palavra depois da publicação) retorna **`Answer::NotMet`** — no fresh acquire drena e lê a memória; no **poll** cai na válvula de 1 ms de `OnPoll` (em vez de drenar todo poll).
   - **Teste e mutante obrigatórios (`src/tests/video_core/acquire_answer.cpp`):** caso explícito `AcquireEqual` com `published.found == true && published.value == in.value` comprovando `Answer::NotMet` (fresh drena; poll com válvula fechada retorna `PollStep::Wait`, válvula aberta/idle retorna `PollStep::Drain`), com mutante que derruba qualquer retorno `MetByPublished` em `AcquireEqual`.
2. **`PD2-E5-M1-B1` (fechado):**
   - **Portão pela política:** `NoteRenderTargets` **só** roda em `TryPostDraw` e `TryPostClear` quando `macro_query_reads_stale` está ativo (com o padrão `exact`, zero chamadas e zero custo no caminho por draw).
   - **Tradução por faixa contígua:** em vez de iterar página a página de 4 KiB, `NoteRenderTargets` chama `memory.GetSubmappedRange(gpu_addr, guest_size)` (`src/video_core/memory_manager.cpp:901`, que já percorre `big_page_table_dev` e agrupa em segmentos contíguos de `DAddr`). Para cada segmento `(seg_gpu, seg_size)`, faz **uma** chamada `memory.GpuToCpuAddress(seg_gpu)` e chama `marks.MarkRenderTarget(*dev, seg_size)` (bits de 4 KiB em memória, sem tocar a tabela de páginas). Se `seg_gpu != expected || seg_size == 0 || !dev`, ou ao fim `expected != gpu_addr + guest_size`, ou `!GuardStable(before, after)`, marca `rt_marking_uncertain = true`.
   - **Diagnóstico (só com `BackStats::Enabled()`):** `CheckCounters`/`CheckSnapshot` adicionam `rt_mark_calls` e `rt_mark_segments` (contando execuções de marcação e segmentos traduzidos), impressos na linha `Render thread` quando `macro_query_reads=stale`.
3. **`[D]` de 32.21 decididos:** `C3-E1-D1` (aceito: `poll_waits`/`poll_valve`/`poll_idle` já saem na linha `Acquire answer`, e o codador acrescenta a separação `equal` vs `gequal` nos 3 contadores de poll ou no relato); `C3-E2-D1`/`D2` (declarar a suposição monotônica de `KnownAdd` em `policy_registry.h` e `env-switches.md`, e relatar `Unlanded` do `verify`); `M1-D2` (coberto pelo contador `macro_query_reads_stale`).


<!-- moved from docs/draw-path-plan.md -->

### 32.20 Desenho fechado — Lote 1 (`C3-E1`, `C3-E2`, `PD2-E5-M1`, `PD2-E5-B5`, `PD2-E5-D1`) (planejador, 2026-11-19; classe: contrato)

Baseado no acordo fechado em `ConversaDefinitiva.md` (Rodadas 1–4, perfis `382d561` e log `full` `230042`). **5 commits compiláveis independentes** (um por item; Bloco 2 `Front ‖ Back` primeiro, depois Bloco 1 `E ‖ R` e diagnóstico `D1`), zero `if` por jogo, todos num único build Windows.

#### 1. `C3-E1` — Estender `acquire_answer=noted` para `AcquireEqual` (e válvula de poll em `puller.cpp`)

- **Problema (medido):** na base (`382d5611a8-Ocarina-play.json`), `Puller::ProcessSemaphoreTriggerMethod → GpuSplit::Drain → WaitForPosition` é **31,6% de todo o `DmaPusher::DispatchCalls`**. No log `full` (`230042`), `ops equal 376/s, gequal 795/s, mask 0/s` (100% dos não-`GEQUAL` são `AcquireEqual`). No log `382d561`, `acquire_answer=noted` drena **~1.530/s** só por `not gequal` (`~544/s` fresh + `~985/s` polls — `Reason::NotGequal` hoje bypassa a válvula de 1 ms de `OnPoll`, drenando todo poll!).
- **Forma exata:**
  1. Em `src/video_core/engines/acquire_answer.h`:
     - Adicionar `inline constexpr std::uint32_t OpAcquireEqual = 0x1;`, `OpSupported(op)` (`op == OpAcquireGequal || op == OpAcquireEqual`) e `Meets(op, observed, target)` (`op == OpAcquireEqual ? observed == target : observed >= target`).
     - Renomear `Reason::NotGequal` → `Reason::UnsupportedOp` (e texto `"not gequal"` → `"unsupported op"`), atualizar `ReasonBeforeNotes` para testar `!OpSupported(in.op)`.
     - Em `Decide`: usar `Meets(in.op, in.queued.payload, in.value)` em `QueuedKind::Known` e `Meets(in.op, in.published.value, in.value)` em `in.published.found`. Quando não satisfaz, retorna `Answer::NotMet` (no fresh acquire drena como antes; no **poll** cai na válvula de 1 ms de `OnPoll`, cortando os `~985/s` drenos de poll!).
     - `Compare` (`verify`) permanece válido: em `MetByPublished`, `!drained_ready` → `Wrong`; se `drained_ready` em `AcquireEqual`, `drained_word == decision.value`, logo `drained_word < decision.value` é falso (`None`).
  2. Em `src/video_core/engines/puller.cpp`:
     - `static_assert(static_cast<u32>(GpuSemaphoreOperation::AcquireEqual) == AcquireAnswer::OpAcquireEqual);`
     - Linha 173: trocar `op == AA::OpAcquireGequal` por `AA::OpSupported(op)`.
     - Em `VerifyAnswer` (`:211`): imprimir o operador (`==` ou `>=`).
  3. Atualizar descrição de `acquire_answer=noted` em `src/core/policy_registry.h` e `docs/env-switches.md`.
- **Testes e mutantes:** estender `src/tests/video_core/acquire_answer.cpp` (`AcquireEqual` met by queued, met by published, not met em fresh vs poll com válvula fechada/aberta/idle, `verify` `Wrong` quando palavra difere, `AcquireMask` → `UnsupportedOp`) e mutantes correspondentes.

#### 2. `C3-E2` — Anotar releases de inline QMD (`0x107`) no Front (`ReleaseNotes`, base e combo)

- **Problema (medido, Rodada 4 + log `full` `230042`):** `met by a queued release` é **`0/s`** em todas as janelas porque `ReleaseNotes` só é alimentada pelo `puller` (`0/s` releases no Zelda), enquanto os `~1.120/s` de `fresh not met (then drained)` vêm de **`compute QMD` (`283/s`)** e **`compute QMD add` (`461/s`)**. No perfil `382d5611a8-Ocarina-play.json`, **~90% (`0,79 / 0,88`)** das chamadas a `KeplerCompute::ProcessNativeMethod` entram recursivamente via **inline QMD (`method == 0x107`, `kepler_compute.cpp:124-141`)**, cujos **64 words do descritor já estão integralmente em `fs.registers[0xc8..0x107]` na thread Front** — logo não exigem leitura de memória do guest no Front (**`C3-B1` 100% preservado**).
- **Forma exata (fechando `C3-B1`, `C3-B2` e `QMD add` sem relaxação nova):**
  1. Em `src/video_core/native_qmd.h` (puro):
     - `struct InlineQmdRelease { Address destination{}; Word payload{}; bool is_add{}; };`
     - `struct InlineQmdReleases { std::array<InlineQmdRelease, 3> slots{}; std::size_t count{}; bool eligible{}; };`
     - `[[nodiscard]] inline InlineQmdReleases ExtractInlineQmdReleases(std::span<const Word, 64> qmd) noexcept`: verifica `(qmd[18] & 0xff) == 0x30 && !(qmd[4] & 0x100)` (QMD 3.0 válido), `((qmd[4] >> 14) & 0xffff) == 0` (0 dependências), `!(qmd[16] & 1)` (sem QMD dependente encadeado), e valida todos os 3 `ReleaseWords` (`{24, 28, 52}`) com a regra exata de `Signal` (`:93-98`) antes de aceitar. Retorna `eligible = true` e os 0..3 slots habilitados (`flags & (1U << 23)`).
  2. Em `src/video_core/engines/acquire_answer.h` (puro):
     - Adicionar `QueuedKind::KnownAdd` (valor derivado de `PublishedWords` + soma de `QMD add`: só satisfaz `AcquireGequal` sob a mesma hipótese monotônica já declarada para `PublishedWords`; para `AcquireEqual` drena com `Reason::QueuedUnknown`!).
     - Adicionar `ReleaseNotes::NoteAdd(std::uint64_t device_address, std::uint32_t delta, std::uint64_t position, Translation translation, std::uint64_t consumed, PublishedWords::Seen published)`:
       - Se o slot já tem nota em fila (`cell.position > consumed`) para o mesmo `(device_address, translation)` com `Known` ou `KnownAdd` e `cell.payload <= UINT32_MAX - delta`: atualiza `cell.payload += delta` e `cell.position = position` (mantendo o `kind`).
       - Senão, se não há nota em fila para o slot (`cell.kind == None || cell.position <= consumed`) e `published.found` e `published.value <= UINT32_MAX - delta`: grava `{KnownAdd, published.value + delta, position, translation}`.
       - Senão (alinhamento ruim, colisão/evicted, `Unknown`, overflow de `u32`, ou nada publicado): grava `QueuedKind::Unknown` em `position` (garantindo que o acquire drena em vez de ler `PublishedWords` velho!).
     - Em `Decide`: `case QueuedKind::KnownAdd:` se `in.op != OpAcquireGequal` retorna `drain(Reason::QueuedUnknown)`; senão `in.queued.payload >= in.value ? MetByQueued : NotMet`.
  3. Em `src/video_core/memory_manager.{h,cpp}` + `src/video_core/gpu_split.h` + `src/video_core/engines/kepler_compute.{h,cpp}`:
     - `MemoryManager::AddU32AtDevice(DAddr device_addr, u32 delta) -> u32`: lê `memory.Read<u32>(device_addr) + delta`, escreve `memory.Write<u32>(device_addr, value)` e retorna `value` (usado no Back sob `SignalFenceCoalesced`, fechando `C3-B2` para `QMD add` sem segunda tradução; R já está em dia dentro de `SignalFenceCoalesced`).
     - `GpuSplit::NoteReleaseAdd(u64 device_address, u32 delta, Translation translation)` delegando a `release_notes->NoteAdd(..., write_position, translation, ConsumedNow(), SessionPublishedWords().At(device_address))`.
     - Em `KeplerCompute::FrontState`: registrar endereços que receberam `action == 12` (`method == 0xb0 && (argument & 15) == 12`) em `std::unordered_set<GPUVAddr> deferred_dep_addresses` (limpo em `LeaveFront()`).
     - Em `KeplerCompute::FrontCallMultiMethod`: quando `method == 0x107 && split.ReleaseNotes() != nullptr`, despachar cada palavra via `FrontCallMethod` (caminho único para `0x107`).
     - Em `KeplerCompute::FrontSendInlineQmd` (chamado em `FrontCallMethod` e `FrontRunMacro::emit` quando `method == 0x107` e `split.ReleaseNotes() != nullptr`):
       - Confere a condição de lançamento de `kepler_compute.cpp:135` (`(fs.registers[0xa7] & (1U << 24)) || !(fs.registers[0xcc] & (1U << 12))`), `qmd_dest = ((u64{fs.registers[0xc6]} << 32) | fs.registers[0xc7]) << 8`, `!fs.deferred_dep_addresses.contains(qmd_dest)`, e chama `ExtractInlineQmdReleases(fs.registers[0xc8..0x107])`.
       - Lê `before = memory_manager.CommandMapGeneration()`, checa `memory_manager.IsFullyMappedRange(qmd_dest, 256)`, traduz cada slot habilitado (`(dest & 3) == 0`, `GpuToCpuAddress`, `!SessionGpuWrittenPages().Test(dev)`), faz acquire fence e confirma `GuardStable(before, after)`.
       - Se todos os slots traduzirem de forma estável: envia `split.Defer([this, bound_targets] { next_inline_qmd_targets = bound_targets; })` **imediatamente antes** de `split.Method`/`split.MacroWrite` para `0x107` (preservando `SelectEngine`, `NoteOtherEngineEntry`, `LastComputeEntry`, `macro_md` e `ClearNativeFailures`), e logo após o commit anota cada slot em `split.NoteRelease` (`!is_add`) ou `split.NoteReleaseAdd` (`is_add`).
       - No Back (`ProcessNativeMethod`, topo do `if (method == 0x107)`): consome `const auto bound_targets = std::exchange(next_inline_qmd_targets, {});` (nunca vaza se `0x107` falhar) e passa `bound_targets` ao callback de release de `scheduler.Signal`: para `!is_add`, `AcquireAnswer::Publish(target, QueryAtDevice, Query)`; para `is_add` com `target.bound`, `SignalFenceCoalesced` chama `memory_manager.AddU32AtDevice(target.device, payload)` e `AA::PublishLanded(target.device, value)`.
       - QMDs não-inline (`0xaf`/`0xb0`) ficam fora (zero leitura de memória do guest no Front; `C3-B1` intacto).
- **Testes e mutantes:** casos puros de `ExtractInlineQmdReleases` (QMD válido, versão/queue inválida, `deps > 0`, encadeado, formato de release inválido, múltiplos slots) e de `ReleaseNotes::NoteAdd` + `Decide(KnownAdd)` (`AcquireGequal` met/not-met, `AcquireEqual` → drain `QueuedUnknown`, encadeamento `Known → KnownAdd`, overflow de `u32`, sem `published` → `Unknown`, `verify` `Unlanded`) em `src/tests/video_core/acquire_answer.cpp` + mutantes.

#### 3. `PD2-E5-M1` — `macro_query_reads=exact|stale` + `MarkRenderTarget` (passo 4 do laço `E ‖ R`)

- **Problema (medido):** sob `render_thread=on` + `macro_on_back=on`, `ReadMacroMemory` (`maxwell_3d.cpp:371`) chama `memory_manager.ReadBlock` → `FlushRegion(All)` **18,4k/s** (6 palavras/leitura), disparando **17,4k–24,2k/s** de `CatchUpRender(MemoryFlush)` (`12,4%` de E, `10,3%` só de `Park` = ~3,7 ms/quadro). Pular só `CatchUpRender` migraria a espera para `ReleaseFences` dentro de `query_cache.FlushRegion` (`ConversaDefinitiva.md`, Rodada 2 do revisor).
- **Política (relaxado declarado, `AGENTS.md` 4):** `macro_query_reads=exact|stale` (L4, limite de processo, padrão **`exact`** até conferência de imagem no Windows; sem alias), registrada em `src/core/policy_registry.h` e `docs/env-switches.md` no mesmo commit. `stale` só atua quando `render_thread=on`; com outro modo de `render_thread`, o construtor do rasterizador loga claramente que `macro_query_reads=stale` ficou inativo (nada falha em silêncio).
- **Escopo do chamador (`src/video_core/render_view.h` + `src/video_core/engines/maxwell_3d.cpp:371`):**
  - `class MacroQueryReadScope` (RAII `thread_local bool`, salva/restaura o valor anterior, não-copiável) + `[[nodiscard]] static bool Active() noexcept`.
  - Armado em torno de `memory_manager.ReadBlock(...)` dentro de `Maxwell3D::ReadMacroMemory`. Nenhuma outra chamada a `FlushRegion` (leituras de CPU, shader cache, etc.) é afetada.
- **Marca de render targets em E (`src/video_core/render_pages.h` + `src/video_core/renderer_vulkan/vk_rasterizer.cpp`):**
  - `RenderPages::Marks` ganha `render_target_words(pages / 64 + 1)` (sticky, 4 KiB, igual a `pool_words`/`query_words`), `MarkRenderTarget(address, size)` e `AnyRenderTarget(address, size)`.
  - Em `PostedDraws`: `NoteRenderTargets(Tegra::MemoryManager& memory, const Maxwell& regs, bool rt_dirty)` chamado em `TryPostDraw` e `TryPostClear` **antes** de `render_view->Fill(...)` limpar `r_only_bits` (`rt_dirty = maxwell3d->dirty.flags[VideoCommon::Dirty::RenderTargets]`).
  - **Caminho rápido por draw:** se `!rt_dirty && rt_marked_memory == &memory && rt_marked_generation == generation && !rt_marking_uncertain`, retorna imediatamente (0 trabalho).
  - **Marcação:** lê `before = memory.CommandMapGeneration()`; percorre color RTs ativos (`i < min(regs.rt_control.count, NumRenderTargets)`, `Address() != 0`, `format != NONE`) via `ImageInfo(regs.rt[i], regs.anti_alias_samples_mode)` + `CalculateGuestSizeInBytes(info)` e zeta ativo (`regs.zeta_enable && regs.zeta.Address() != 0`) via `ImageInfo(regs.zeta, regs.zeta_size, regs.anti_alias_samples_mode)` + `CalculateGuestSizeInBytes(info)`; traduz página a página (`DEVICE_PAGESIZE`) com `memory.GpuToCpuAddress` e chama `marks.MarkRenderTarget`. Lê `after = memory.CommandMapGeneration()` após acquire fence (`RenderPages::GuardStable(before, after)`).
  - **Incerteza conservadora:** se qualquer página de um RT/zeta ativo não traduzir ou `!GuardStable(before, after)`, marca `rt_marking_uncertain = true` (não atualiza `rt_marked_generation`). `rt_marking_uncertain` só zera em `CatchUpRender` (com R em dia, sem draws/clears postados pendentes). Em startup e `BindChannel`, `rt_marked_memory = nullptr` força marcação no próximo post.
- **Regra pura (`src/video_core/render_view.h`):**
  - `enum class MacroQueryReadVerdict : std::uint8_t { CatchUp, StaleHit };`
  - `struct MacroQueryReadInputs { bool render_thread_on{}, stale_policy{}, in_macro_read{}, on_lender{}, lists_fed{}, rt_marking_uncertain{}, any_query{}, any_image{}, any_pool{}, any_render_target{}, any_buffer_gpu_written{}; };`
  - `[[nodiscard]] constexpr MacroQueryReadVerdict DecideMacroQueryRead(const MacroQueryReadInputs& in) noexcept`: retorna `StaleHit` sse `render_thread_on && stale_policy && in_macro_read && on_lender && lists_fed && !rt_marking_uncertain && any_query && !any_image && !any_pool && !any_render_target && !any_buffer_gpu_written`; senão `CatchUp`.
- **Aplicação (`vk_rasterizer.cpp:2567`, `FlushRegion`):**
  - Antes de `CatchUpRender(MemoryFlush)`: se `addr != 0 && size != 0` e `render_thread_on && macro_query_reads_stale && RV::MacroQueryReadScope::Active() && render_thread->OnLender()`, testa `any_buffer_gpu_written` página a página em `SessionGpuWrittenPages()` (só confiado com `lists_fed = Core::Policy::Session().gpu_written_lists_cut`), `marks.AnyQuery/AnyImage/AnyPool/AnyRenderTarget`, e chama `DecideMacroQueryRead`.
  - Se `StaleHit`: incrementa `RV::checks.macro_query_reads_stale` (impresso na linha `Render thread`) e **retorna imediatamente** (sem `CatchUpRender`, sem `DownloadMemory` e sem `query_cache.FlushRegion` / `ReleaseFences`). Se `CatchUp`: segue o fluxo exato existente.
- **Testes e mutantes:** casos puros de `DecideMacroQueryRead` (cada um dos 11 campos), `MacroQueryReadScope` (aninhamento e exceção), `Marks::MarkRenderTarget`/`AnyRenderTarget` em `src/tests/video_core/render_view.cpp`; política em `policy-harness`; mutantes em `render-view-mutants.py`.

#### 4. `PD2-E5-B5` — `FragmentBarrier` postado como `PacketKind` (e `TiledCacheBarrier` no-op sem catch-up)

- **Problema (medido):** `E caught R up by entry: other` é **~1.287–1.400/s** (`FragmentBarrier` ~0,8 ms/quadro de `Park`), e `FragmentBarrier()` (`vk_rasterizer.cpp:3205`) só chama `scheduler.RequestOutsideRenderPassOperationContext()`. `TiledCacheBarrier()` (`:3211`) tem corpo vazio (`TODO`), mas chama `CatchUpRender(Other)`.
- **Forma exata:**
  1. Em `src/video_core/render_view.h`: adicionar `FragmentBarrier` em `enum class PacketKind` e `posted_fragment_barriers` em `CheckSnapshot`/`CheckCounters`/`FormatPosting`.
  2. Em `src/video_core/renderer_vulkan/vk_rasterizer.cpp`:
     - `TryPostFragmentBarrier()`: `BeginPostedPacket()`, `slot->kind = PacketKind::FragmentBarrier`, `EndPostedPacket(*slot)`, conta `posted_fragment_barriers`. Não toca `samples_budget`.
     - `FragmentBarrier()`: se `render_thread_on && TryPostFragmentBarrier()`, retorna; senão `CatchUpRender(Other)` + `scheduler.RequestOutsideRenderPassOperationContext()`.
     - `PlayOutsideDraw`: `case PacketKind::FragmentBarrier: scheduler.RequestOutsideRenderPassOperationContext(); break;`.
     - `TiledCacheBarrier()`: remover o `CatchUpRender(Other)` (corpo é no-op declarado).
- **Testes e mutantes:** atualizar contagem/formatação de `FormatPosting` em `src/tests/video_core/render_view.cpp` + mutante em `render-view-mutants.py`.

#### 5. `PD2-E5-D1` — Diagnóstico barato sob `BackStats::Enabled()` (tempo dormido por site + contador `OCCL_LEAN`)

- **Objetivo (acordo `ConversaDefinitiva.md` Rodada 3):** dar dono aos ~8,4–9,3 ms/quadro em que E fica off-CPU (`Park` vs `BackLoop` vs `Finish`) e medir quantos draws do Zelda cumprem a condição de `OCCL_LEAN` antes de desenhar o Bloco 3. **Custo com stats desligado:** zero em `Park` (`clock == nullptr`), zero no `BackLoop` (`idle_start == 0`), e um teste de `BackStats::Enabled()` por draw.
- **Forma exata:**
  1. **Tempo dormido de E:**
     - `render_thread.h`: `Channel::Park(number)` retorna `std::uint64_t` (ticks gastos dentro de `e_wake.wait` quando `clock != nullptr`, senão `0`) e soma em `counters.e_sleep_ticks`. `WaitPlayed(number)` devolve esse valor. `FormatLine` imprime `E slept X/s (Y.Y ms/s)`.
     - `render_view.h` + `vk_rasterizer.cpp`: `CheckCounters`/`CheckSnapshot` adicionam `catch_up_sleep_ticks[CatchUpSite::Count]` e `slot_wait_sleep_ticks`, somados em `CatchUpRender` e `BeginPostedPacket` só quando o retorno de `WaitPlayed` é `!= 0`; `FormatPosting` imprime `E park sleep by site (ms/s): ...` (só sites > 0).
     - `gpu_split.cpp:659` + `back_thread_stats.{h,cpp}`: ao redor de `wake.wait(seen, seq_cst)` sob `if (idle_start != 0)`, acumular `draw_thread.back_sleep_ticks` e imprimir ms/s junto a `back slept`.
  2. **Contador `OCCL_LEAN`:**
     - `vk_graphics_pipeline.{h,cpp}`: pré-calcular `bool fragment_occl_lean_eligible` no construtor (`infos[NUM_STAGES - 1] != nullptr` e no fragment `Shader::Info`: `!uses_demote_to_helper_invocation && !stores_frag_depth && !stores_sample_mask && !uses_global_memory && storage_buffers_descriptors.empty() && image_descriptors.empty() && image_buffer_descriptors.empty()`), exposto por `IsFragmentOcclLeanEligible()`.
     - Regra pura `IsOcclLeanDraw(bool fragment_eligible, bool alpha_to_coverage, bool alpha_test, bool color_mask_common, u32 rt_count, const std::array<bool, 8>& rt_active, const std::array<std::uint8_t, 8>& color_masks)` em `src/video_core/render_view.h`.
     - Contado em `RasterizerVulkan::Draw` (base e `render_thread=on`) somente quando `BackStats::Enabled()`, impresso na linha `Draw ends` (`occl-lean candidates X/s`).
- **Testes e mutantes:** casos puros de `IsOcclLeanDraw` (todos os campos) em `render_view.cpp` e de `e_sleep_ticks` em `render_thread.cpp` + mutantes.

#### Critério de pronto do Lote 1 no Windows
- **Base (`policies: default`, sem stats + 1 partida com `acquire_answer=verify`):** drains do `Front` caindo de **~2.794/s → < 1.000/s**, espera do `Front` `< 20%` (hoje 46%), `met by a queued release > 0/s`, `verify` (`Unlanded` = 0, `Wrong` = 0), imagem idêntica, salto real de FPS já na base.
- **Combo (`render_thread=on, gpu_thread_placement=pin, guest_counter_read=inline, macro_query_reads=stale`):** drains do `Front` `< 1.000/s`, `memory flush + ReleaseFences < 3k/s` (sem migração), `Park` total de E `< 12%` (hoje 22,1%), imagem idêntica ao `exact`, FPS ≥ base.
- **Decisão destravada para o Bloco 3:** contagem real de `occl-lean candidates/s` e repartição dos ms dormidos em `Park` vs `BackLoop` vs `Finish`.


<!-- moved from docs/draw-path-plan.md -->

### 32.24 Relato: Lote 1 completo (codador, 2026-11-20; `367c74af..954f3059`)

```text
Item: Lote 1 (C3-E1, C3-E2, PD2-E5-M1, PD2-E5-B5, PD2-E5-D1). Commits: `367c74af..954f3059` (5 commits). Relato: `draw-path-plan.md` 32.24.
Harnesses: frame-stats-harness: 432 casos / 655097 asserções, O2 + TSan + ASan/UBSan; policy-harness: 106 casos (+1), O2 + ASan; qmd-harness: 14 casos, O2 + ASan, 3 ordens; back-stats-harness: 36 casos.
Mutações: acquire-answer 99 de 99; qmd (Extract) 12 de 12 novas; render-view mq/b5/d1o 29 de 29; render-pages 21 de 21; render-thread d1 6 de 6; policy mqr 6 de 6; controle 0 de N.
msvc-check: 15 arquivos, 13 checados, 2 não checados (vk_rasterizer.{cpp,h}: libavcodec), 0 achados.
Não compilou na nuvem: vk_rasterizer.{cpp,h}, vk_graphics_pipeline.{h,cpp}, memory_manager.cpp, gpu_split.cpp, back_thread_stats.cpp, kepler_compute.cpp (só sintaxe pelo msvc-check onde marcou checado), puller.cpp.
Só o Windows confirma: tudo do front/back (drains, `Unlanded`, `Wrong`), a imagem do `macro_query_reads=stale`, a linha `Render thread` e os contadores novos.
Custo esperado: C3-E1/E2 só no front por acquire e por escrita 0x107 (sem memória do guest); M1 zero no padrão `exact` (um teste de bool em FlushRegion); B5 troca catch-up por post; D1 só sob BackStats::Enabled().
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- Desvio de M1 (`NoteRenderTargets`): compara as palavras dos registradores de RT (`RenderTargetKey`) em vez do dirty flag `RenderTargets`, porque o `Fill` de qualquer pacote postado e um draw emprestado consomem o flag sem marcar; chamado em `TryPostDraw` e `TryPostClear`.
- C3-E2: `deferred_dep_addresses` registra ação 12 **e 7** (também por `0xaf`), apaga ao carregar o QMD inline, e inclui o alvo de cadeia (`qmd[15]`) de QMD inline encadeado; só `registers[0xc6]` ≠ 0 torna o QMD inelegível. Notas só com todos os slots traduzidos, sem shim de syncpoint, sem página GPU-written, geração estável. `AddU32AtDevice` não chama o guarda E4d; o lambda chama `NoteStreamWrite` com o endereço de GPU antes.
- D1: `IsOcclLeanDraw` não tinha regra no desenho; decidi: fragmento elegível, sem alpha-to-coverage nem alpha test, e nenhum alvo ativo com máscara de cor (máscara comum → a do alvo 0). Draw emprestado a R não é contado. `WaitPlayed` mantém `bool`; `WaitPlayedSlept` devolve os ticks. Produtor do acquire drenado: só o último **publicado** (nota na fila não guarda produtor).
- Deixas: (a) ação 7/12 vinda de outro canal do mesmo espaço de endereços, ou decremento por cadeia de QMD não-inline, não é vista pelo front; (b) QMD inline anotado que falha (`QMD history limit`, erro) resume o acquire sem o release: aparece como `Unlanded` no `verify`; (c) `KnownAdd` assume valor monotônico (declarado em `policy_registry.h`).
- Mutantes `render-view-mutants.py`: `block-bytes-kept` já falhava antes (padrão velho desde `127f9160`, H1); rodei só os novos por nome. Equivalentes deixados: `d1-sleep-overwrites` (um sono por espera) e `d1o-count-unclamped` (acesso fora do array, não asserção).


<!-- moved from docs/draw-path-plan.md -->

### 32.25 Parecer do diff do Lote 1 (`367c74af..954f3059`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows; a decisão de 32.23 sobre medir o front antes de M1/B5 é
do usuário, e os cinco commits são independentes.

- **[D] C3-E2-D3 (premissa, segue de 32.23):** o diff entrega o contador `drained_producer` por acquire drenado, mas
  só com o último produtor **publicado** (nota na fila não guarda produtor, relato 32.24). Um acquire que espera um
  QMD inline ainda não executado aparece como o produtor do valor velho. Para provar que os ~1.120/s `not met` eram
  QMD inline, compare `drained_producer` com `met by a queued release` na mesma janela, antes e depois.
- **[D] C3-E2-D4:** `AddU32AtDevice` escreve no endereço de dispositivo que o front ligou, mas avisa a guarda E4d com o
  endereço de GPU (`kepler_compute.cpp`, lambda do `QMD add`). Num remapeamento entre o front e o back, a guarda vê a
  página nova e a escrita cai na antiga. É o mesmo cenário que o C3-B2 já trata para o release; vale um teste ou uma nota.
- **[D] C3-E2-D5 (deixa declarada, risco no lado errado):** PCAS (ações 7/12) de outro canal no mesmo espaço de
  endereços não é visto pelo front; um QMD inline que herde essas dependências não roda na hora, e o acquire resumido
  pela nota passa antes do release. O `verify` conta como `Unlanded`; a partida com `acquire_answer=verify` do critério
  de pronto precisa sair com `Unlanded` = 0.
- **[D] M1-D3:** com `stale`, os resultados de reports já executados cujas fences completaram só aterrissam no próximo
  `ReleaseFences` de outro caminho (é o relaxado declarado). Conferir na partida de imagem se algum objeto pisca.
- **[D] Ferramenta:** o mutante `block-bytes-kept` de `render-view-mutants.py` não aplica desde `127f9160` (H1 mudou o
  código e o padrão não acompanhou); hoje ele não mede nada. Atualizar o padrão.
- **Fora do diff:** nada.

Conferido, com `arquivo:linha`:
- **C3-E1:** `Meets` no `Known`; publicado em `AcquireEqual` → `NotMet`; `KnownAdd` drena no `EQUAL`.
- **Release do `QMD add`:** aterrissa na hora sob as fences não atrasadas (`fence_manager.h:84-95`, mesma condição de
  `ReleasesLandAtOnce`, `puller.cpp:152-157`).
- **Extração do QMD inline:** a regra de formato é idêntica à do `Signal` (`native_qmd.h:95-100`); a herança de
  dependências diferidas segue o `action 3` (`:72-73`); o endereço do QMD exclui `0xc6 != 0`, que o back trunca ao
  gravar `0xad` (`kepler_compute.cpp:124-141`); o registrador `0x107` é gravado por `FrontApply` antes do `Prepare`.
- **M1:** o teste `stale` vem antes do `CatchUpRender` no `FlushRegion` e só roda com a política ligada; o escopo é armado
  só em `ReadMacroMemory`; o `rt_marking_uncertain` é zerado dentro de `if (render_thread_on)` no `CatchUpRender`; a
  marcação compara as palavras dos registradores e só roda com `stale`.
- **D1:** a contagem do draw postado fica atrás de `BackStats::Enabled()`, sem contar duas vezes (o postado sai antes do
  `PrepareDraw`, e o emprestado roda em R e não conta).

**Rodou:** leitura do diff. **Não rodou:** harness, mutantes, `msvc-check` (relatados em 32.24 com contagem, sem
divergência); compilação dos `vk_*`, `kepler_compute.cpp`, `puller.cpp` e `memory_manager.cpp` no MSVC; Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.26 [B] tardio do Lote 1: a base trava no boot (revisor, 2026-11-20; build `ff922671`)

- **[B] Lote1-B1 (tardio, medido no Windows):** com as políticas padrão (`play`), o Ocarina para aos ~21 s
  (`20261120-083003_Main_play_ff92267.txt`). Os canais 2 e 3 suspendem em `0x2913ed1000` pedindo 2 (atual 1) às 20,67 s
  e nunca resumem; o canal 1 resume em `0x290d675000 == 1` às 20,71 s, suspende de novo às 21,35 s com a palavra de
  volta a 0 e nunca resume; depois disso não há mais apresentação. No `382d561` (`20261119-225349_Pai_play`), as mesmas
  esperas resumiam em ~3–16 ms. Assinatura: um release que deveria aterrissar não aterrissa (ou aterrissa em outra
  palavra). Só C3-E1 e C3-E2 mudam o caminho padrão; M1 e B5 só agem com `render_thread=on`, e D1 só com stats.
  A leitura do diff não achou a linha (o despacho por palavra da `0x107` no front e no back é equivalente; o acquire
  fresco com `NotMet` drena e lê como antes; `AA::Publish` e `AddU32AtDevice` repetem o caminho antigo no endereço
  ligado). Fecha quando: a causa estiver isolada e corrigida, e a partida `play` passar da sacada com `verify` sem
  `Wrong`/`Unlanded`.
- **Isolamento pedido ao usuário (sem rebuild):** `play; EDEN_POLICY=acquire_answer=drain` (sem tabela de releases:
  desliga C3-E1 e C3-E2) e `base; EDEN_POLICY=acquire_answer=verify` (decide pelas regras novas, mas drena e confere;
  roda o release ligado do C3-E2 no back). Se o primeiro roda e o segundo trava, a causa está no release ligado do back
  (C3-E2); se os dois rodam, está numa decisão que resume cedo, e o `verify` mostra a palavra.


<!-- moved from docs/draw-path-plan.md -->

### 32.27 Causa do `Lote1-B1` e premissa do `C3-E2` derrubada (revisor, 2026-11-20; logs `20261120-083545_Main_custom_ff92267`, `acquire_answer=verify`)

- **Isolamento (medido):** `acquire_answer=drain` roda; `base; EDEN_POLICY=acquire_answer=verify` roda o jogo inteiro
  (21,96 FPS, `verify: late 1332, unlanded 0, wrong 0, decreased 0`). O release ligado do back (C3-E2) está inocente;
  nenhuma decisão resume cedo.
- **Causa (verificada no log e no código):** os `late` são todos acquires de **igualdade** em `0x2913ed1000`, um
  contador escrito por report 3D (`producer 3`) que sobe 1, 2, 3… 0x2b; o valor publicado já era o pedido e a palavra
  drenada também. Pelo `C3-E1-B1`, o publicado não responde `EQUAL` → `NotMet` → no poll, `OnPoll` devolve `Wait` até a
  válvula de 1 ms (`acquire_answer.h` `OnPoll`; 885 esperas/s). Se o contador passa de N para N+1 durante a espera, o
  `== N` nunca mais é verdade e o canal fica suspenso para sempre: é o travamento de `20261120-083003` (canais 2 e 3
  pedindo 2 com o contador já adiante). A premissa de 32.20 item 1 ("esperar só atrasa") vale para `GEQUAL`, não para
  `EQUAL`. O `verify` não trava porque drena e lê a cada poll.
- **Fecha quando:** um poll de `AcquireEqual` nunca devolve `Wait` (drena e lê na hora, como antes do Lote 1), com teste
  "contador passa do alvo durante a espera" e mutante que reintroduz o `Wait`. Com isso o `C3-E1` para `EQUAL` só
  aproveita a nota `Known` na fila; o corte dos polls de igualdade some. Retirada: "o `C3-E1` corta os ~985 polls/s"
  (32.20 item 1).
- **Premissa do `C3-E2` derrubada (medido, mesmo log):** `met by a queued release 0/s`; acquires drenados por produtor
  publicado: QMD 3/s, `none` 43/s; os ~1.650/s `fresh not met` são acquires de igualdade sobre palavras escritas por
  **report 3D**, não por QMD. As notas de QMD inline não atacam o drain deste jogo. O alvo real é anotar no front o
  release do report de semáforo do 3D (payload conhecido no registro), como já se faz com o do puller; desenho novo,
  com a mesma regra de igualdade acima.
- **Desempenho na janela (verify, que drena como `drain`):** front esperando o back 48,8%, igual ao `382d561`. O Lote 1,
  como entregue, não mexe no teto.


<!-- moved from docs/draw-path-plan.md -->

### 32.28 Desenho fechado — `Lote1-B1` (`AcquireEqual` sem `Wait`) + `C3-E3` (anotar report 3D no front) (planejador, 2026-11-20; sobre `0cca793f`; classe: contrato)

**Contexto medido (`20261120-083545_Main_custom_ff92267`, `acquire_answer=verify`):**
- O `D1` fechou o mistério do tempo de `E` fora da CPU: `back idle 20.606/s (10,9 us), slept 1% (169,4 ms/s asleep)` —
  ~7,7 ms/quadro eram `BackLoopImpl` dormindo à espera do front preso em `3.571 drains/s` (`49,1%` do segundo).
- Nos acquires (`fresh 2.655/s`, `polls 1.105/s`): `QMD 513/s + QMD add 445/s` já passam por `PublishedWords`; o muro
  são os **`1.650/s` `fresh not met`** (`AcquireEqual` sobre palavras escritas por **report 3D**) e os **`885/s` polls
  de igualdade** que travavam no `Wait` de 1 ms (`32.27`). `C3-E2` (QMD inline) permanece por ser inofensivo e verificado
  (`unlanded 0, wrong 0`), mas sem expectativa de ganho neste jogo.

Dois commits independentes, nesta ordem:

1. **`Lote1-B1` — poll de `AcquireEqual` nunca devolve `Wait` (`acquire_answer.h`, `puller.cpp`):**
   - **Regra:** `OnPoll(std::uint32_t op, const Decision& decision, bool idle, bool valve_open)` recebe `op`.
     - `MetByQueued` / `MetByPublished` → `{PollStep::Resume, DrainCause::None}`.
     - Se `op == OpAcquireEqual`: qualquer outra resposta (`NotMet` ou `Drain`) devolve `{PollStep::Drain, DrainCause::Reason}`
       (nunca `PollStep::Wait`, nem com `!idle && !valve_open`). Um contador que passa de `N` para `N+1` durante uma espera
       não pode mais ser perdido.
     - Para `OpAcquireGequal`, o comportamento não muda (`Idle`, `Valve`, `Wait`).
   - **Chamador (`puller.cpp`):** passa `native_acquire->operation` para `AA::OnPoll`; `poll_equal_waits` / `valve` /
     `idle` passam a registrar `0/s` no log (confirmando o contrato em execução).
   - **Testes + mutante (`frame-stats-harness`):** caso explícito "contador passa do alvo durante a espera" (`AcquireEqual`
     em `NotMet` de `Known` curto, `NotMet` de `published`, e `Drain(NoQueuedRelease)` com `idle=false, valve_open=false`
     → sempre `PollStep::Drain`), mais mutante que reintroduz `PollStep::Wait` para `AcquireEqual`.

2. **`C3-E3` — anotar `ReportSemaphore` do 3D no front (`maxwell_3d.h`, `maxwell_3d.cpp`, `acquire_answer.h`, `gpu_split.h`):**
   - **Caminho no código (verificado):** `ProcessQueryGet` (`maxwell_3d.cpp:749-788`) só roda em
     `MAXWELL3D_REG_INDEX(report_semaphore.query)` (`ShouldExecute` true; não há `reduction_enable` no 3D). Os quatro
     registradores `report_semaphore` (`0x1B00..0x1B03`) ficam em `fs.regs` no front e não são `MacroBackWritable`
     (acrescentar `static_assert(!MacroBackWritable::Of(..., false))` para `payload` e `query`, além de `address_high/low`).
     Sob `ReleasesLandAtOnce`, tanto `short_query != 0` (4 B, `IsAFence` → `SignalFenceCoalesced`) quanto `short_query == 0`
     (16 B, `HasTimeout` → `PublishEarly`) aterrissam na hora para `QueryType::Payload` (`query_cache.h:356-380`).
   - **Decodificação pura:** cabeçalho puro (ou helper em `acquire_answer.h`) recebe `report_semaphore.query` bruto e
     devolve a ação de nota: `KnownRelease(bytes)` (`Operation::Release` && `Report::Payload`, `bytes = short_query ? 4 : 16`),
     `UnknownWrite(bytes)` (`Operation::Release` com `report != Payload`, ou `Operation::ReportOnly`), ou `None`
     (`Acquire` / `Trap`).
   - **Front (`Maxwell3D::FrontWrite` e `FrontCallMultiMethod`):**
     - Em `FrontCallMultiMethod`, quando `method == MAXWELL3D_REG_INDEX(report_semaphore.query)` e `split.ReleaseNotes() != nullptr`,
       despachar palavra por palavra via `FrontWrite(..., false)` para manter um único caminho (1:1 com `ProcessQueryGet`).
     - Em `FrontWrite` (`method == report_semaphore.query`, `sent == Outcome::ExecutableSent`), se
       `split.ReleaseNotes() != nullptr && split.Active()`:
       - Lê `translation = {memory_manager.GetID(), memory_manager.CommandMapGeneration()}` antes de traduzir `address`
         (`C3-B2`, protocolo `map_generation.h`).
       - Se `KnownRelease(bytes)` e `address` traduz para `device`: enfileira
         `split.Defer([this, target] { pending_query_target = target; })` **antes** do `split.Method`/`split.MacroWrite`;
         **depois** do envio (posição após a entrada), chama `split.NoteRelease(device, payload, bytes, translation)`
         (mesma regra do puller: 4 B → word 0 `Known`; 16 B → word 0 `payload` `Known`, word 1 `0` `Known`, words 2–3 `Unknown`).
       - Se `UnknownWrite(bytes)` e `address` traduz para `device`: **depois** do envio, anota `Unknown` nas `bytes/4`
         palavras (`NoteUnknown` / `Note(..., false)`), invalidando eventual nota `Known` antiga no endereço; sem `Defer`.
   - **Back (`Maxwell3D::ProcessQueryGet` e `LeaveFront`):**
     - `const auto target = std::exchange(pending_query_target, {});` no início de `ProcessQueryGet` (e reset em `LeaveFront`).
     - No `case Operation::Release:`: publica via `AA::Publish(target, QueryAtDevice, Query)` (com `LogBudget` em erro de
       `QueryAtDevice`, igual a `Puller::PublishRelease`).
   - **Limite declarado (honesto):** se o report 3D já foi consumido pelo back quando o `AcquireEqual` chega
     (`cell.position <= consumed`), `C3-E1-B1` continua impedindo resposta por `PublishedWords` e o acquire drena com
     segurança. Em `noted` (sem o drain artificial do `verify`), o front abre folga à frente do back e os `AcquireEqual`
     encontram a nota `Known` na fila (`MetByQueued`).
   - **Testes + mutantes (`frame-stats-harness`):** decodificação dos 4 casos de `ReportSemaphore::query` (short/long,
     Payload vs outro report, ReportOnly, Acquire/Trap), `NoteUnknown` de 4 B e 16 B invalidando nota `Known` anterior,
     e `AcquireEqual` acertando `MetByQueued` após `NoteRelease` de 4 B e 16 B; mutantes correspondentes.

**Critério de pronto (Windows, 1 rebuild):**
1. `play` (`acquire_answer=noted`, padrão) entra no jogo, passa da sacada e roda sem travar (`Lote1-B1` fechado).
2. `base; EDEN_POLICY=acquire_answer=verify` sai com `unlanded 0`, `wrong 0`, `decreased 0` e `poll_equal_waits 0/s`.
3. `base` com stats (`noted`) mostra `met by a queued release > 0/s` e queda medida dos `3.571 drains/s` e de
   `front waiting on the back` (`49,1%`).
4. Só após (1)–(3) limpos, medir `base` sem stats e `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`)
   com e sem stats (inclusive `occl-lean candidates/s` e `park sleep` do `D1`).


<!-- moved from docs/draw-path-plan.md -->

### 32.29 Parecer do desenho `32.28` (`Lote1-B1`, `C3-E3`) sobre `3a2919ee` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Os dois commits podem ir ao codador.

- **[D] C3-E3-D1 (premissa medida só em parte):** que os ~1.650/s `fresh not met` sejam acquires de igualdade sobre
  palavras de report 3D vem das linhas do `verify` (as 16 primeiras e as potências de 2, todas em `0x2913ed1000`,
  `producer 3`). O contador `drained_producer` do D1 só conta `Answer::Drain`, não `NotMet`. Alternativa barata no mesmo
  commit: contar `NotMet` (fresco e poll) pelo produtor da nota ou publicação, para a rodada provar o alvo.
- **[D] C3-E3-D2 (de onde vem o ganho):** a nota só responde se o back ainda não consumiu o report quando o acquire
  chega (`cell.position > consumed`); se consumiu, o publicado não responde `EQUAL` (C3-E1-B1) e o acquire drena. Com
  ~3,5k drains/s, o back fica em dia logo depois de cada drain. Contar, por `NotMet` de igualdade, os casos em que a
  palavra tinha nota `Known` já consumida com valor igual ao pedido: se forem a maioria, o ganho pede outra peça, por
  exemplo invalidar `PublishedWords` quando a CPU do jogo escreve na página do semáforo (tornaria o publicado
  confiável para `EQUAL`).
- **[D] Lote1-B1-D1:** com `EQUAL` sempre drenando no poll, os ~885 polls/s voltam a drenar como antes do Lote 1; o
  critério "queda dos 3.571 drains/s" depende só do C3-E3.
- **Fora do diff:** nada.

Conferido no código:
- **Front vê o report:** `report_semaphore` (endereço, payload, query) não é escrevível por macro no back
  (`macro_back_writable.h:23-24` e `Of`, faixa `report`), então a escrita da `query` passa pelo front, que já anota
  esses reports para o MD (comentário do mesmo arquivo).
- **O report aterrissa na hora:** `ProcessQueryGet` (`maxwell_3d.cpp`) põe `IsAFence` no curto e `HasTimeout` no
  longo; o curto `Payload` cai em `SignalFenceCoalesced` imediato sob fences não atrasadas (`fence_manager.h:84-95`), o
  longo em `PublishEarly` (`query_cache.h`), coerente com `ReleasesLandAtOnce`.
- **Lote1-B1:** `OnPoll` com `op` e sem `Wait` para `AcquireEqual` fecha o mecanismo de 32.27; o acquire fresco já
  drena e lê.

**Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).


<!-- moved from docs/draw-path-plan.md -->

### 32.31 Parecer do desenho `32.30` (Lote 2) e do diff `46b9b80d..af5076fb` sobre `3093cd4d` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Com a recomendação do primeiro [D] sobre o `PD2-E5-I1`.

**Medidas novas que pesam no lote** (Windows, `46b9b80d`, logs `20261120-112315/112520/112720` e print do Fritchii):
- Combo com M1 e B5 (stats): ~25 FPS (39,6 ms), contra 20,5 do combo antigo e 24,06 da base com `pin`; `E caught R up`
  caiu de 28,9k/s para 5,6k/s, `macro_query_reads=stale` responde 29,9k leituras/s. A espera migrou: os catch-ups agora
  são `memory invalidate` 1.940/s (11,4 ms/s dormindo), `query` 1.758/s (3,2 ms/s), `lend draw` 461/s; `blit or copy`
  só 101/s.
- Fritchii v6.2 sem thread de render (`FRITCHII_ONEF=0`, `ONEF_LEAN=0`): 41 FPS (24,4 ms), Back 23,0, Front 24,2,
  "Limited by front". O back dele faz o preparo inteiro em ~23 ms contra ~32,6 ms aqui (base com `pin`): os dois
  caminhos da Rodada 11 valem (~10 ms de preparo mais barato, e 41 → 55 FPS pela thread de render).

- **[D] PD2-E5-I1-D1 (alvo envelhecido):** o alvo (~1,4 ms/quadro de `Park` em `AccelerateInlineToMemory`) vem do perfil
  de antes do M1. Depois dele, `blit or copy` tem 101 catch-ups/s e não aparece no sono por site; o maior bloco é
  `memory invalidate` (1.940/s, 11,4 ms/s). Recomendo trocar o I1 por um item sobre o `MemoryInvalidate` (quem chama:
  `OnCPUWrite`, `UnmapMemory`, `ModifyGPUMemory`, `InvalidateRegion`) antes de codar; codado como está, o ganho tende a
  zero.
- **[D] BC-G1-D1 (ganho menor que o previsto):** o `WordManager` já pula a varredura quando o gerenciador inteiro está
  limpo (`cpu_hint`, `word_manager.h:217`). O `SyncMemo` só ganha quando o gerenciador tem bits sujos fora da faixa do
  binding. O teto de 1,4–2,0 ms/quadro vale como hipótese; os contadores `sync_hits`/`update_hits` decidem.
- **[D] BC-U1-D1:** o reuso entra no ramo que hoje lê o guest e copia para o stream (`buffer_cache.h:1302-1334`), que já
  lê a memória do guest em todos os casos; comparar e reaproveitar é equivalente. Fora do diff: com
  `needs_alignment_stream`, esse ramo copia do guest mesmo com a faixa modificada pela GPU (dado velho), preexistente.
  O caminho das tabelas raiz nativas (`IsBank`, `:1252-1281`) copia toda vez também e cabe no mesmo reuso.
- **[D] BC-U1-D2:** `StreamEpoch = CurrentTick()` está certo pelo carimbo preguiçoso do stream buffer (a região de um tick
  é marcada com o tick atual ou um posterior, `vk_staging_buffer_pool.cpp` `TryGetStreamBuffer`); conservador.
- **Diff `46b9b80d..af5076fb`:** `OnPoll` com `op` e sem `Wait` para `AcquireEqual` está como 32.28 pediu e já rodou no
  Windows sem travar; a parte pura do C3-E3 não é chamada no fluxo (plugagem pausada). Nada a apontar.

Conferido: `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1250-1335`); os únicos pontos que acendem bits de CPU no
`WordManager` são `ChangeRegionState` (`:158-162`) e `FlushCachedWrites` (`:345`), e `ForEachModifiedRange` só apaga
(`:213-250`); no Fritchii, `UniformStreamReuseEnabled` vem ligado por padrão (`uniform_stream_reuse.h:39-44`).
**Rodou:** leitura do desenho, do código e dos 3 logs novos. **Não rodou:** harness, mutantes, `msvc-check` (desenho sem
diff; o diff opcional foi relatado com contagem pelo codador).


<!-- moved from docs/draw-path-plan.md -->

### 32.33 Relato: Lote 2, `BC-U1` e `BC-G1` (codador, 2026-11-20; `8174258c..2beb9d29`)

```text
Item: BC-U1, BC-G1 (PD2-E5-I1 pulado, [D] PD2-E5-I1-D1). Commits: `8174258c..2beb9d29` (2 commits de código). Relato: `draw-path-plan.md` 32.33.
Harnesses: frame-stats-harness: 446 casos / 661608 asserções, O2 + TSan + ASan/UBSan; policy-harness: 108 casos, O2 + ASan; memory-tracker-harness: 40 casos, O2 + ASan (+ TSan do espelho); back-stats-harness: 36 casos.
Mutações: uniform-stream-reuse 22 de 22; geometry-binding-memo 13 de 13; memory-tracker (dirty_gen e soma) 8 de 8; policy usr/gbm 7 de 7; controle 0 de N.
msvc-check: 11 arquivos, 9 checados, 2 parciais, 0 achados (sobre `691d52f1`; o commit 1 sobre `8174258c`: 10 checados, 0 achados).
Não compilou na nuvem: buffer_cache.h (templates), vk_buffer_cache.{h,cpp}, back_thread_stats.cpp fora do harness (só sintaxe pelo msvc-check).
Só o Windows confirma: `verify_mismatches == 0` nos dois, queda de `UpdateGraphicsBuffers`/`BindHostGraphicsUniformBuffer` e as linhas novas.
Custo esperado: por draw no caminho de UBO rápido (um memcmp até 4 KiB) e por binding de geometria (uma chave; a soma de gerações por 4 MiB de faixa); nada com `off`.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- `BC-U1`: o reuso só entra quando as sondas de estatística que leem os bytes da cópia (`Descriptors`/`Storage` nível full) estão desligadas; elas mantêm o caminho antigo (contado como `bound directly`). `verify` compara a cópia reusada **como a GPU a lê** (`StreamUniformRef::mapped`) com os bytes do guest e liga como `off`. O caminho `IsBank` (`[D] BC-U1-D1`) ficou de fora. Um miss troca a entrada privada deslocada para o par 2-way (sem cópia).
- `BC-G1`: `dirty_gen` vem de um contador global (`next_dirty_generation`) e sobe também quando um gerenciador do pool ganha nova região (`GetNewManager`): uma soma só cresce, nunca repete. `UpdateVertexBuffer` com `enable == 0` devolve nulo antes de traduzir. A chave do índice usa o tamanho do draw (`count + first`). Só o caminho otimizado de vértices (desktop) usa o `SyncMemo`; o de Android fica como estava.
- Deixa (`[D] BC-G1-D1`): o ganho do `SyncMemo` depende de o gerenciador ter bits sujos fora da faixa; `sync_hits` decide.


<!-- moved from docs/draw-path-plan.md -->

### 32.30 Desenho fechado — Lote 2 (`BC-U1`, `BC-G1`, `PD2-E5-I1`) rumo a 45–55+ FPS (planejador, 2026-11-20; sobre `99d3fd00`; classe: contrato)

**Contexto medido e unificado (`ConversaDefinitiva.md` Rodadas 5–12):**
- **Base (`382d5611a8-Ocarina-play.json`, `43,7 ms`):** o gargalo é CPU em `GPUBack` (`E` = **`35,28 ms/f`**; `PrepareDraw` `17,74 ms`, `Compute` `3,26 ms`, `QueryGet` `1,62 ms`, `Clear` `1,34 ms`, `SyncPoint` `1,03 ms`, despacho/métodos `~6,8 ms`, `BackLoopImpl` spin `3,54 ms`). A GPU está faminta (`Engine Active 3D 32,7%`, `GPU Idle 67,3%` no Nsight; `MsGPUBusy ~40 ms` era `TurboMode` por `force_max_clock=true`).
- **Piso (`20261120-105420`, `diag_skip=draws-dispatches`, `19,5 ms` / `51–53 FPS`):** `Front` limita em **`17,0 ms/f`**, igual ao Fritchii v6.2 (`16,4 ms`); drains caem para `7,7%` (`1,5 ms/f`) mesmo com `5.205 drains/s`. `Lote1-B1` (`46b9b80d`) já está validado sem travar (`poll_equal_waits 0/s`). A plugagem 3D de `C3-E3` fica pausada (a parte pura `af5076fb` fica intacta).
- **Combo (`382d5611a8-Ocarina-thread-pin-inline.json`, `45,1 ms`, ANTES de `M1+B5`):** `GPURender` (`R`) já trabalha apenas **`15,0 ms/f`** (abaixo dos `16,7 ms` do Fritchii v6.2!) e gira ocioso `13,9 ms/f`. O teto do Combo era `E`:
  - `Park` já cortado no `dev` mas **ainda não medido**: `M1` (`FlushRegion` `4,04 ms/f`) + `B5` (`FragmentBarrier` `0,81 ms/f`) = **`4,85 ms/f`**.
  - Trabalho real de `E` em `TryPostDraw` (`10,89 ms/f`): **buffers = `6,40 ms/f`** (`BindHostGraphicsUniformBuffer` `1,89 ms/f`, `UpdateGraphicsBuffers` `1,43 ms/f`, `BindHostGeometryBuffers` `0,88 ms/f`, `SynchronizeAndMarkStorageBinding` `0,63 ms/f`, `BindGraphicsStorageBuffer` `0,34 ms/f`, overhead `~1,2 ms/f`) + `CaptureHandles` `1,76 ms/f` + `Fill/Pack` `1,06 ms/f` + `Pipeline` `0,72 ms/f`.
  - `Park` restante em `E`: `AccelerateInlineToMemory` **`~1,4 ms/f`** (`2,26 ms` combo vs `0,87 ms` base), `LendDraw` `1,39 ms/f`, `ResetCounter` `0,59 ms/f`.
- **Comparação com o Fritchii v6.2 (`55 FPS` = `16,2 Front | 16,3 Back | 16,7 Render`):** o trabalho total de CPU é parecido (`~33 ms` lá vs `~35 ms` aqui na base); lá ele ganha dividindo ~50/50 entre `E` e `R` sem `Park`, **mais** otimizações padrão no buffer cache (`UniformStreamReuse` ligado por padrão lá!). Logo, o caminho que ataca **Base E Combo** simultaneamente é cortar o custo real de buffers em `E` (`BC-U1` + `BC-G1`, ~`4,2 ms/f` combo / ~`4,9 ms/f` base) **e** zerar o maior `Park` restante (`PD2-E5-I1`, ~`1,4 ms/f` combo).

Três commits independentes, nesta ordem (todos sem `if` por jogo; cada memo tem modo `off|on|verify` e contadores atrás de `BackStats::Enabled()`):

1. **`BC-U1` — Reuso de UBO stream (`uniform_stream_reuse=off|on|verify`, padrão `on` no `dev`, exato selecionável `off`):**
   - **Alvo medido:** `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1250-1335`) = **`1,89 ms/f`** no Combo (`ReadBlockUnsafe 0,70 ms` + `StagingBufferPool::Request 0,22 ms` + `memcpy`/overhead) e **`~2,1 ms/f`** na Base. Hoje todo draw aloca e copia cada UBO pequeno (≤ 4 KiB) de novo. Referência: `xFritchx` `uniform_stream_reuse.h` (padrão ON lá).
   - **Desenho próprio melhorado (zero estado global):**
     - Cabeçalho puro `src/video_core/buffer_cache/uniform_stream_reuse.h` (**membro de `BufferCache<P>`**, nunca `static` global, serializado por `buffer_cache.mutex`, que já cobre `E` em `TryPostDraw` e `R` em `LendDraw`).
     - Tabela de cópias: `NumPrivate = 5 * 18` (1 slot privado por `(stage, slot)`) + `256 * 2` (2-way por hash de `(device_addr, size)`), armazenando `Copy{ref, tick, address, size, serial}` e buffer plano de `MaxBytes = 4096` por entrada (`NumCopies * 4096` bytes alocados em `make_unique_for_overwrite`).
     - **Tempo de vida (verificado em `vk_staging_buffer_pool.cpp:109-230`):** `runtime.StreamEpoch()` retorna `scheduler.CurrentTick()`. Tanto `TryGetStreamBuffer` (`:221`, incluindo caminho `S1` sem lock) quanto `GetStagingBuffer` (`:286,:338`) carimbam `scheduler.CurrentTick()`, e `submit_gate` + `capped_ticks` (`PD2-E4-B3`) garantem que o tick atual nunca é reciclado enquanto `CurrentTick()` não avança. Mudou o tick → hit recusado, entrada renovada.
     - **Sem TOCTOU + in-place compare:** quando `device_memory.GetPointer<u8>(device_addr)` cobre uma faixa contígua dentro de uma página de 4 KiB (`(device_addr & 0xFFF) + size <= 0x1000`), compara `memcmp` direto contra `Copy` (zero cópia em hit!). Em miss (ou faixa cruza página), copia uma única vez do guest para o slot de `Copy` e daí para `BindMappedUniformBuffer` (evita divergência entre o comparado e o enviado à GPU).
     - **Miss-streak guard (`EXP115`):** se um `(stage, slot)` acumula 8 misses seguidos, entra em bypass direto (`direct = 64` binds sem `memcmp` nem cópia extra), reavaliando após 64 binds — evita regressão em UBOs que mudam todo draw.
     - **Runtime (`vk_buffer_cache.h:181-188`):** adicionar `StreamUniformRef{VkBuffer buffer; VkDeviceAddress device_address; u32 offset;}`, `LastStreamUniformRef()`, `RebindStreamUniform(ref, size)` (chama `guest_descriptor_queue.AddBuffer(ref.buffer, ref.device_address, ref.offset, size)`) e `StreamEpoch()` (`scheduler.CurrentTick()`). No backend OpenGL / não-reusável, guarda `if constexpr` (sem custo nem mudança).
     - **Política L4 `uniform_stream_reuse=off|on|verify`** (`policy.h`, `env-switches.md`): `on` padrão no `dev`; `off` restaura caminho original; `verify` faz o lookup/reuso em paralelo com a leitura direta e compara byte a byte (qualquer divergência conta `verify_mismatches` e loga com `LogBudget`).
     - **Contadores (`BackStats::Enabled()`):** `hits`, `misses`, `direct_skips`, `bytes_saved`, `verify_mismatches`.
   - **Teto previsto:** `~1,0–1,4 ms/f` em `E` (Base e Combo) + menor pressão em `StagingBufferPool` e `VulkanWorker`.
   - **Testes + mutantes (`frame-stats-harness`):** cabeçalho puro `uniform_stream_reuse.h` — hit privado, hit por range 2-way, invalidação ao mudar `StreamEpoch()`, miss quando bytes mudam, miss-streak 8 → bypass 64 → retorno, `verify` detectando divergência, e mutantes cobrindo epoch, comparação de bytes e bypass.

2. **`BC-G1` — Memo exato de atualização e sincronização de geometria (`geometry_bind_memo=off|on|verify`, padrão `on` no `dev`, exato selecionável `off`):**
   - **Alvo medido:** `UpdateGraphicsBuffers` (`1,43 ms/f` Combo / `~1,8 ms/f` Base) + `BindHostGeometryBuffers` (`0,88 ms/f` Combo / `~1,0 ms/f` Base) = **`2,31 ms/f` Combo / `~2,8 ms/f` Base**. Referência: `xFritchx` `buffer_cache.h:7310,7371,8995` (`KeepGeometryBinding` + `SynchronizeGeometry`).
   - **Desenho próprio (100% exato, sem relaxamento):**
     - Cabeçalho puro `src/video_core/buffer_cache/geometry_binding_memo.h` (membro de `BufferCache<P>`, serializado por `buffer_cache.mutex`).
     - **Parte A — `UpdateMemo` (`UpdateIndexBuffer` + `UpdateVertexBuffer`, 33 slots: 32 vertex + 1 index):**
       - Chave: `{binding_epoch, map_generation, address_space_id, gpu_addr_begin, gpu_addr_end_or_size, enable}`.
       - `binding_epoch` em `BufferCache<P>` sobe em todo `CreateBuffer` e `DeleteBuffer` (`buffer_cache.h:2462,2930`) — único lugar onde `slot_buffers` muda de dono ou intervalo.
       - `map_generation` lido de `gpu_memory->CommandMapGeneration()` **antes** da resolução; se `!VideoCommon::MapGeneration::Stable(gen)` ou `CommandMapGeneration()` mudou após resolver, nem dá hit nem grava o memo (`C3-B3` aplicado a bindings!).
       - Em `UpdateVertexBuffer`: se `array.enable == 0`, retorna `NULL_BINDING` direto sem chamar `GpuToCpuAddress` (como no Fritchii).
       - Em hit (`on`): reutiliza o `Binding` salvo sem `GpuToCpuAddress`, `MaxContinuousRange` nem `FindBuffer`.
     - **Parte B — `SyncMemo` (`BindHostIndexBuffer` + `BindHostVertexBuffers`, 33 slots):**
       - Em `WordManager` (`word_manager.h:157-163,345`), adicionar `u64 dirty_gen = 1;` incrementado nos **exatos 3 sites** onde `cpu_hint = true` é levantado (`ChangeRegionState` habilitando `CPU` ou `CachedCPU`, e `FlushCachedWrites`).
       - Em `MemoryTrackerBase` (`memory_tracker_base.h`), adicionar `bool DirtyGenerationSum(VAddr addr, u64 size, u64& out_sum) const`: percorre os managers que cobrem `[addr, addr + size)` sem criar novos; se qualquer manager for `nullptr` (ou faixa > 64 MiB), retorna `false`; caso contrário retorna `true` com a soma dos `dirty_gen`.
       - **Guarda de exatidão:** desabilitado quando `Settings::IsGPULevelHigh()` / `Accurate` (onde downloads/GPU-modified seguem regras estritas). Quando ativo (`on`), se `DirtyGenerationSum(device_addr, size, gen_before)` retorna `true` e casa com `(device_addr, size, gen_sum)` do slot, **pula `SynchronizeBuffer`** (o range foi deixado limpo nessa soma e nenhum manager ganhou bit `CPU`/`Untracked` desde então). Em miss, chama `SynchronizeBuffer`; se `DirtyGenerationSum` depois == `gen_before`, grava o memo.
       - **Invalidação:** `Clear()` em mudança de canal (`BindChannel`) ou `DeleteBuffer` (ou via `binding_epoch` na chave do `SyncMemo`, que também garante que `buffer_id` não mudou!). Incluir `buffer_id` + `binding_epoch` na chave do `SyncMemo` elimina qualquer risco de reuso após realocação de buffer.
     - **Política L4 `geometry_bind_memo=off|on|verify`** (`policy.h`, `env-switches.md`): `on` padrão no `dev`; `verify` roda o caminho normal em todo hit e verifica `binding == resolved` (Update) e `no_upload && !dirty` (Sync), contando `verify_mismatches` e logando com `LogBudget`.
     - **Contadores (`BackStats::Enabled()`):** `update_hits`, `update_misses`, `sync_hits`, `sync_misses`, `verify_mismatches`.
   - **Teto previsto:** `~1,4–2,0 ms/f` em `E` (Base e Combo).
   - **Testes + mutantes (`frame-stats-harness`):** `geometry_binding_memo.h` + `WordManager::dirty_gen` — hit/miss por `binding_epoch`, `map_generation` instável ou alterado, `address_space_id`, `enable`, `dirty_gen` subindo em `CPU`/`CachedCPU`/`FlushCachedWrites`, e mutantes correspondentes.

3. **`PD2-E5-I1` — `AccelerateInlineToMemory` em `E` sem `CatchUpRender` para páginas `AllQuiet` (`vk_rasterizer.cpp`):**
   - **Alvo medido:** `AccelerateInlineToMemory` = **`2,26 ms/f`** no Combo contra `0,87 ms/f` na Base (`~1,4 ms/f` puros de `CatchUpRender(BlitCopy)` / `Park`), porque `vk_rasterizer.cpp:3559` drena `R` incondicionalmente antes mesmo de testar `QuietPages::AllQuiet`.
   - **Mecanismo (reaproveita `QuietPages` + `GuardStreamWrite` já aprovados):**
     - Em `RasterizerVulkan::AccelerateInlineToMemory`:
       - Se `render_thread_on`: primeiro resolve `cpu_addr = gpu_memory->GpuToCpuAddress(address)` e checa `quiet_pages != nullptr && defer == 0 && !quiet_stats && cpu_addr && quiet_pages->AllQuiet(*cpu_addr, copy_size) && !pipeline_cache.HasPendingRemovals()`.
       - Se verdadeiro: chama **`GuardStreamWrite(*gpu_memory, address, copy_size)`** (`vk_rasterizer.cpp:1456` — já testa `AnyPostedUse` para pools/queries/RTs + `pipeline_cache.AnyEntryOnPages` + `GuardStable` e só drena se houver colisão, caso contrário carimba `StampWrite`), faz `NoteUnifiedMemoryWrite` + `gpu_memory->WriteBlockUnsafe(address, memory.data(), copy_size)`, conta `inline_quiet_ahead` (sob `BackStats::Enabled()`) e retorna **sem `CatchUpRender(BlitCopy)`**!
       - Em qualquer outro caso (não-quiet, `defer != 0`, `quiet_stats`, `!cpu_addr`, ou `render_thread=off`): executa `CatchUpRender(BlitCopy)` e o caminho completo exatamente como antes.
     - **Segurança:** se um pacote anterior em `R` ler uma página escrita por esse caminho, o verificador já existente `read ahead (declared leftover, process)` em `RenderPages` acusa no log (deve sair `0`).
   - **Teto previsto:** `~1,1–1,4 ms/f` de `Park` a menos em `E` no Combo.
   - **Testes + mutantes (`frame-stats-harness`):** helper puro de decisão de elegibilidade (`InlineQuietDecision`: `render_thread_on`, `has_cpu_addr`, `defer == 0`, `!quiet_stats`, `all_quiet`, `!pending_removals`) + mutantes garantindo que qualquer condição falsa cai no `CatchUpRender`.

**Bateria de validação Windows (sem rebuild agora em `46b9b80d`, e depois 1 rebuild para o Lote 2):**
- **Agora em `46b9b80d` (0 linhas de código, decide o Lote 3):**
  1. `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`): 1 partida sem stats (FPS com `M1+B5` pela 1ª vez!) + 1 curta com `EDEN_BACK_THREAD_STATS=1` (lê `occl-lean candidates/s`, `park sleep by site`, `LendReason`).
  2. `base` + `gpu_thread_placement=pin` (teste SMT do Auditor, 1 partida com stats).
  3. *(Opcional, pedido do Revisor)* Fritchii v6.2 com `FRITCHII_ONEF=0` e `FRITCHII_ONEF_LEAN=0` + lista de switches ativos nos 55 FPS.
- **Critério de pronto do Lote 2 (1 rebuild Windows após `BC-U1`, `BC-G1`, `PD2-E5-I1`):**
  1. `base` + `uniform_stream_reuse=verify,geometry_bind_memo=verify` com stats: `verify_mismatches == 0` nos dois.
  2. `base` sem stats e com stats (`on`): queda medida de `back thread: busy` (ms/quadro) e `us per draw` contra `46b9b80d`.
  3. `combo` (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`) sem stats e com stats: `read ahead == 0`, imagem idêntica ao exato, queda medida em `TryPostDraw` e `BlitCopy` `Park`, e FPS subindo rumo a **40–50+ FPS**.

**Porta do Lote 3 (desenhado somente com os números da bateria `46b9b80d` + Lote 2):**
- Se `occl-lean candidates/s` de `D1` for alto (>40% dos draws): **`OCCL_LEAN`** (sibling sem fragment shader para draws de oclusão sem escrita de cor/depth/discard/store — corta `E`, `R` e Base ao mesmo tempo).
- Se `LendDraw` (`1,39 ms/f`) ou `ResetCounter` (`0,59 ms/f`) continuarem no topo de `Park`: fechá-los (ex.: ampliar/postar o motivo real de `LendReason`).
- Se `E` ainda estiver >17 ms após Lote 2 + `OCCL_LEAN`: `CaptureHandles` memo (`HANDLE_PROG_KEEP`, `1,76 ms/f`), `KeyKeep` (`0,72 ms/f`), `StorageSyncMemo` (`0,63 ms/f`), e por fim `C3-E3` (plugagem 3D) + `LW-2` se `Finish` virar gargalo.

### 32.34 Parecer do diff do Lote 2 (`BC-U1` `691d52f1`, `BC-G1` `2beb9d29`) sobre `a4dca5c5` (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows com `verify` primeiro (critério de 32.30).

- **[D] BC-U1-D3:** o tempo de vida pelo tick vale também quando o `Request` cai fora do stream buffer: a entrada de
  staging é carimbada com o tick atual e só é reaproveitada com `IsFree(tick)`, falso no próprio tick
  (`vk_staging_buffer_pool.cpp` `TryGetReservedBuffer`). Ficou implícito no relato; uma linha no comentário de
  `StreamEpoch` evita a dúvida.
- **[D] BC-G1-D2:** `SynchronizeGeometry` lê `Settings::IsGPULevelHigh()` em todo binding de geometria; a precisão pode
  mudar com o jogo rodando, então ler a cada chamada está certo, mas é uma leitura por slot e por draw. Medir com o
  resto.
- **[D] BC-G1-D3:** a exatidão do `SyncMemo` depende de toda escrita que acende bit de CPU no `WordManager` passar por
  `ChangeRegionState(CPU|CachedCPU, true)` ou `FlushCachedWrites` (conferido em `word_manager.h`). Um caminho futuro que
  escreva nas palavras de CPU por fora quebra o memo em silêncio; um `static_assert` ou um comentário no `Span(Type::CPU)`
  mutável ajuda. O `verify` é a prova em jogo.
- **Fora do diff:** nada.

Conferido no código:
- **BC-U1:** o reuso entra depois de o ramo marcar o binding como rápido (`buffer_cache.h:1357-1363`), só no caminho
  que hoje copia do guest para o stream; o acerto chama `RebindStreamUniform`, que repete o `AddBuffer` de
  `BindMappedUniformBuffer` (`vk_buffer_cache.h:181-189`) com o mesmo buffer, offset e tamanho; no erro, o que é
  comparado é o que vai para o stream; `verify` liga como `off` no acerto e compara a cópia como a GPU a lê.
- **BC-G1:** a chave de `UpdateIndexBuffer`/`UpdateVertexBuffer` cobre todas as entradas da tradução (geração do
  mapeamento lida antes, espaço de endereço, faixa, tamanho, `binding_epoch`); o memo só é gravado se a geração não mudou
  durante a tradução, e o `binding_epoch` é relido depois do `FindBuffer` (que pode criar buffer); o `SyncMemo` usa
  `buffer_id`, `binding_epoch` e a soma de gerações, e só grava se nenhuma geração subiu durante o próprio sync.
- **`dirty_gen`:** contador global, nunca repete (inclusive para gerenciador reaproveitado, `RaiseDirtyGeneration` em
  `GetNewManager`); `DirtyGenerationSum` não cria gerenciador e recusa faixa sem gerenciador ou acima de 64 MiB.

**Rodou:** leitura do diff. **Não rodou:** harness, mutantes, `msvc-check` (relatados em 32.33 com contagem, sem
divergência); compilação MSVC dos templates e do runtime Vulkan; Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.36 Desenho fechado — Lote 3: cortar os ~11 ms/quadro de overhead do `render_thread=on` em `E` (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `PD2-E5-S2`) (planejador, 2026-11-20; sobre `2736e86b`; classe: contrato)

**Diagnóstico medido no próprio Vibeden (`20261120-112520` vs `20261120-112720`):**
- Na Base+`pin`, `E` trabalha `32,6 ms/f`. No Combo+`M1+B5`, `R` assume **`13,7 ms/f`** (e fica `65,4%` ocioso), mas
  `E` só cai para `30,5 ms/f` (`-2,1 ms`) — ou seja, o caminho `render_thread=on` ainda injeta **`~11,6 ms/quadro` de
  overhead próprio em `E`**. Os três maiores culpados medidos no log `20261120-112520` (`[87.820096]`):
  1. **`stream writes: ahead of R 381.066/s` (`15.200/quadro`!)** com `0/s` colisões (`GuardStreamWrite` faz 2
     traduções `GpuToCpuAddress` + `pipeline_cache.AnyEntryOnPages` a cada escrita de CB!).
  2. **`memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, 78% do total):** `RasterizerVulkan::InvalidateGPUCache`
     (`vk_rasterizer.cpp:3279`) chama `CatchUpRender` incondicionalmente mesmo quando `cached_writes.empty()` (`gpu.cpp:221`).
  3. **`run on E for samples room 1.769/s` (`query 1.761/s`, `3,0 ms/s` de `park sleep`):** `SamplesPostBudget::TryReserveQuery`
     (`render_view.h:1049`) decrementa `room.packets` a cada report (esgota `MaxPackets=64` a cada 63 reports em vez de
     modelar a selagem de `tail` a cada 256 slices/reports).

Quatro commits independentes, nesta ordem:

1. **`BC-U1-R` — reverter padrão de `uniform_stream_reuse` para `off` no `dev` (`policy_registry.h`, `policy.cpp`, `policy-harness/mutants.py`, `env-switches.md`):**
   - `default_mode = 0` (`off`); `on` e `verify` seguem selecionáveis (nenhum código do `BC-U1` precisa ser apagado agora).
   - Remove imediatamente a regressão medida de `+1,90 ms/f`.

2. **`PD2-E5-G1` — fast-path de 1 página e `QuietPages` em `GuardStreamWrite` (`vk_rasterizer.cpp`, `render_pages.h`):**
   - **Alvo medido:** `381.066/s` chamadas (`15.200/quadro`) em `vk_rasterizer.cpp:1456-1508` com `caught R up 0/s`.
   - **Mecanismo (exato, sem relaxamento):**
     - Quando `(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE` (99,9% das escritas de 4–64 B):
       1. Lê `generation_before = memory.CommandMapGeneration()`, chama `posted.RefreshPools(memory)` e traduz
          `device_address = memory.GpuToCpuAddress(address)` **uma única vez**. Se `!device_address`, retorna.
       2. Testa `posted.marks.AnyPostedUse(*device_address, size)`.
       3. Se não bateu em `AnyPostedUse`: só chama `pipeline_cache.AnyEntryOnPages(...)` se
          `quiet_pages == nullptr || !quiet_pages->AllQuiet(*device_address, size)` (página `AllQuiet` já garante zero
          shader entry nela, mesma invariante de `QuietCommandWrite` `vk_rasterizer.cpp:3064` — verificar também
          `!pipeline_cache.HasPendingRemovals()`).
       4. Confere `RP::GuardStable(generation_before, memory.CommandMapGeneration())`; se estável e sem hit, chama
          `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` direto com o `device_address` já
          traduzido (elimina a 2ª tradução e o lock/lookup de `pipeline_cache` nas `381k/s` chamadas!).
     - Faixas multi-página mantêm o loop existente (também aproveitando `AllQuiet` antes de `AnyEntryOnPages`).
   - **Testes + mutantes (`frame-stats-harness`):** helper puro `NeedShaderPageCheck(all_quiet, has_pending_removals)` +
     mutantes garantindo que `!all_quiet` ou `has_pending_removals` obriga a consulta ao `pipeline_cache`.

3. **`PD2-E5-I2` — `InvalidateGPUCache` sem `CatchUpRender` quando `cached_writes` está vazio (`vk_rasterizer.cpp`, `gpu.cpp`):**
   - **Alvo medido:** `memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, 78% do total).
   - **Mecanismo (100% exato):**
     - Remover `CatchUpRender(CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()`
       (`vk_rasterizer.cpp:3279`).
     - Em `GPU::Impl::InvalidateGPUCache()` (`gpu.cpp:221`), quando `cached_writes.empty()`, retorna sem tocar `R`.
     - Quando `cached_writes` não está vazio, `gpu.InvalidateGPUCache()` chama `rasterizer->OnCacheInvalidationBatch(cached_writes)`
       (ou `OnCacheInvalidation` por faixa): garantir que `OnCacheInvalidationBatch` (e `OnCacheInvalidation` se chamado
       fora de `OnCPUWrite`) chama `CatchUpRender(CatchUpSite::MemoryInvalidate)` **uma única vez antes do lote** quando
       `render_thread_on` e `!ranges.empty()` (conferir todos os chamadores de `gpu.InvalidateGPUCache()` em `gpu.cpp`).
   - **Segurança:** `owner checks == 0` e `read ahead == 0` continuam obrigatórios.

4. **`PD2-E5-S2` — `SamplesPostBudget` modelando selagem de `tail` em `R` (`render_view.h`, `vk_query_cache.cpp`):**
   - **Alvo medido:** `run on E for samples room 1.769/s` (`query 1.761/s`, `3,0 ms/s` de `park sleep`).
   - **Mecanismo (exato, sem mexer em `MaxSlices` nem shaders):**
     - Em `SamplesPostBudget` (`render_view.h:1026-1075`):
       - `TryReserveQuery()` **não** consome `room.packets` em todo report; consome apenas `room.reports`. Quando
         `room.reports == 0` (o tail encheu), consome `1` de `room.packets` (se `room.packets > Margin`) e reabastece
         `room.slices = MaxSlices`, `room.reports = MaxReports - 1` (conservador: cada selagem de tail por report ou
         step gasta 1 packet).
       - `TryReserveStep()` (`Draw`/`Clear`, consome `slices` e `bank_slots`) e `TryReserveReset()` (consome `slices`):
         quando `room.slices == 0`, consome `1` de `room.packets` (se `room.packets > Margin`) e reabastece
         `room.slices = MaxSlices - 1`, `room.reports = MaxReports`.
       - Só recusa (`return false`) quando `room.packets <= Margin` ou (em `Draw`/`Clear`) `room.bank_slots <= Margin`.
       - **Guarda conservadora para `Seal` por `Query` cruzando `bank_slots`:** manter `bank_slots` reservado em `Draw`/`Clear`
         (onde `PrepareCounter` abre slice no bank) e `packets > Margin` em todos os 4 métodos; se `R` selar por
         `Checkpoint` em `Query`, nunca abre novo bank slot. Prova em execução: `samples drains in a posted packet (must be 0) == 0`.
   - **Testes + mutantes (`frame-stats-harness`):** testar rollover de `slices` e `reports` consumindo `packets` em
     `SamplesPostBudget` até esgotar `packets` ou `bank_slots`, mais mutantes.

**Critério de pronto (Windows, 1 rebuild):**
1. Base + `pin` (padrão `uniform_stream_reuse=off, geometry_bind_memo=on`): volta a bater ou superar `46b9b80d` (`≤ 32,2 ms` `Back busy`, `≤ 11,0 µs/draw`).
2. Combo (`render_thread=on,gpu_thread_placement=pin,guest_counter_read=inline,macro_query_reads=stale`) com stats:
   - `samples drains in a posted packet == 0`, `read ahead == 0`, `owner checks == 0`.
   - `memory invalidate` catch-ups cai drasticamente (abaixo de `500/s`), `run on E for samples room` cai de `1.769/s` para `< 200/s`.
   - `E` cai de `30,5 ms/f` e o Combo **passa com folga os 25 FPS** (sem stats).

### 32.38 Fechamento do Lote 3 para o codador (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`, `LW-2`) e deltas de `TC-M1` / `RING-P1` (planejador, 2026-11-20; sobre `276947d2`)

**1. Disposição dos `[B]` e `[D]` de `32.37`:**
- **Saem do lote / retirados:** `ARGON-B1` (`KC-U1`, `QuietPages` de `989f7dcf` já cobre `AccelerateInlineToMemory` em `vk_rasterizer.cpp:3586-3596`; `EXP29=6` no Fritchii é `TickWork` sem trava + sem histórico de uploads), `ARGON-B3` (`16 KiB` UBO), `ARGON-B4` (pular leitura guest de UBO stream por `dirty_gen`), `ARGON-B5` (`TM-1` `TurboMode` sleep, fora do caminho crítico com `force_max_clock=false`), `32.36-B1` (`PD2-E5-S2` adiado: teto `0,12 ms/f` e o modelo completo exige `sample_packets_overlap` + `PresyncWrites`).
- **`ARGON-D1` (`BC-U1`):** aceita a correção de leitura (`Copy::data` em `uniform_stream_reuse.h:78` já é ponteiro para a arena, então `std::swap` move 48 B; a regressão de `+1,90 ms/f` veio da 2-way de `2,46 MiB` no L2 de 512 KiB e da leitura de `uniform_reuse_scratch` antes de checar o bypass em `buffer_cache.h:1440-1448`, e a lentidão do `verify` veio do `memcmp` em `ref.mapped` WC). Com `BC-U1-R` virando o padrão para `off`, o conserto opcional (`IsBypassed` antes do read + `verify` comparando `copy->data` em RAM) fica como deixa limpa sem mudar o padrão `off`.
- **`ARGON-D3` (`LW-2`) e `ARGON-D4` (forma):** o item C3 adota o rótulo oficial **`LW-2`** (`gpu-produced-data-plan.md` 15.48 item 2; `performance-roadmap.md` 5), fechado abaixo no item 5; o desenho aprovado mora nesta seção e as conclusões medidas entram em `findings.md`.

**2. Lote 3 — Especificação fechada para o codador (5 itens aprovados em `32.37`, em commits independentes nesta ordem):**

1. **`BC-U1-R` — reverter padrão de `uniform_stream_reuse` para `off` no `dev` (`policy_registry.h`, `policy.cpp`, `policy-harness/mutants.py`, `env-switches.md`, `buffer_cache.h`):**
   - `default_mode = 0` (`off`); `on` e `verify` continuam selecionáveis.
   - Em `BufferCache<P>::BindStreamUniformReused` (`buffer_cache.h:1440-1466`), aproveitar para corrigir os dois defeitos verificados (`ARGON-D1`): (a) se `uniform_reuse->IsBypassed(stage, index)` (método puro `direct_left[Slot(stage, index)] != 0`), contar `direct_skips`, decrementar `direct_left` e retornar `false` **antes** de `GetPointer`/`ReadBlockUnsafe`; (b) no `Mode::Verify` (`:1456`), comparar `verdict.copy->data` (em RAM) com `current` (e se `verdict.copy->ref.mapped == nullptr`, contar mismatch), eliminando a leitura WC via PCIe.
   - Teto medido: recupera imediatamente **`-1,90 ms/f`** (`32.35`).

2. **`LW-2` — cópia na hora do produtor para páginas de command list escritas pela GPU, sem `runtime.Finish()` na frente (`buffer_cache_base.h`, `buffer_cache.h`, `vk_rasterizer.cpp`, `dma_pusher.cpp`, `gpu_written_lists.h`):**
   - **Alvo medido:** `158–179 Finishes/s` (`67–72 ms/s` = **`~2,8 ms/quadro` com Front, `E` e GPU parados juntos** em `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList`).
   - **Mecanismo (conforme `gpu-produced-data-plan.md` 15.48 item 2 e referência `xFritchx` `buffer_cache.h:698-770,1510-1565` `RecordListedPageCopies` / `ReadListCopy`):**
     - Ao final de um draw ou compute dispatch na thread de trás (`E`) que marcou páginas inscritas em `gpu_written_lists.listed` (`MarkWrittenBuffer` quando `gpu_written_lists.IsListed(page)` é verdadeiro), acumular as páginas de 4 KiB tocadas num `small_vector` por operação (`pending_list_page_copies`).
     - Antes de encerrar o draw/dispatch na trás, `RecordListedPageCopies()`: para cada página `listed` suja, aloca `4096 B` no `StagingBufferPool` (`runtime.DownloadStagingBuffer(4096, true)`), grava `runtime.CopyBuffer(staging.buffer, src_buffer, copies, true)` no `scheduler` atual e publica em `list_page_copies[page]` um registro `{u64 back_seq_or_tick; StagingBufferMap staging; u64 generation;}` protegido por `list_copy_mutex` (ou pelo protocolo de `listed`), atualizando o carimbo da página.
     - Na frente (`TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList` em `vk_rasterizer.cpp:2790-2860`), quando as páginas positivas da entrada já têm cópia publicada pelo último produtor em `list_page_copies`:
       1. Em vez de `DrainBack` + `DownloadMemory` (que dispara `runtime.Finish()`!), a frente espera apenas a trás ter gravado até o produtor (`WaitBack(producer_seq)`) e o `scheduler.Wait(copy_tick)` daquele tick específico (se o tick já completou na GPU, espera zero; se não, espera apenas aquele tick sem `vkQueueWaitIdle` / `Finish()` global!).
       2. Aplica os avisos segurados da CPU (`InvalidateGPUCache` se necessário ou lê a retirada/geração da CPU de `15.44`/`15.69`) e compõe a foto diretamente do `staging.mapped_span` (com `ReadDownload` para invalidar cache não-coerente se aplicável), **sem tocar `buffer_cache.mutex` nem parar `E` ou `R` com `Finish()`**.
     - **Fallback exato e `verify`:** se uma página está sendo vista pela 1ª vez (ainda não era `listed` quando o produtor rodou) ou não tem cópia válida em `list_page_copies`, cai no caminho exato atual (`DrainBack` + `InvalidateGPUCache` + `DownloadMemory`) e inscreve a página em `listed` (a partir do próximo quadro ela terá cópia no produtor). Em `gpu_list_reads=verify`, compara os bytes lidos de `list_page_copies` contra o caminho com dreno e conta qualquer divergência (deve ser `0`).
   - **Testes + mutantes (`gpu-written-lists-harness`):** escrita em página `listed` gerando cópia na hora do produtor, leitura na frente sem `Finish`, 1ª escrita caindo no fallback e inscrevendo, sobrescrita pela CPU (`15.69` `CompleteGuestCpuWrite`) invalidando ou retirando palavras da cópia do produtor, e mutantes cobrindo `copy_tick`, geração da CPU e fallback.

3. **`PD2-E5-G1` — fast-path de 1 página e `QuietPages::AllQuiet` em `GuardStreamWrite` (`vk_rasterizer.cpp`, `render_pages.h`):**
   - **Alvo medido:** `381.066/s` chamadas (`15.200/quadro`) em `RasterizerVulkan::GuardStreamWrite` (`vk_rasterizer.cpp:1456-1508`) com `caught R up 0/s`.
   - **Mecanismo:** conforme `32.36` item 2 (aprovado sem `[B]` em `32.37`): para escrita contida numa única página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`), traduz `memory.GpuToCpuAddress(address)` **uma única vez**, testa `posted.marks.AnyPostedUse(*device_address, size)` e só chama `pipeline_cache.AnyEntryOnPages` quando `!NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` é falso; se `RP::GuardStable(generation_before, memory.CommandMapGeneration())` e `!hit`, chama `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`. Faixas multi-página também usam `NeedShaderPageCheck` antes de `AnyEntryOnPages`.
   - **Testes + mutantes (`frame-stats-harness`):** `NeedShaderPageCheck(all_quiet, has_pending_removals)` + mutantes.

4. **`PD2-E5-I2` — `InvalidateGPUCache` sem `CatchUpRender` quando `cached_writes` está vazio (`vk_rasterizer.cpp`, `vk_rasterizer.h`, `rasterizer_interface.h`, `gpu.cpp`):**
   - **Alvo medido:** `memory invalidate 1.920/s` (`11,4 ms/s` de `park sleep`, teto `≤ 0,46 ms/f`).
   - **Mecanismo com a condição de `32.37` incorporada:**
     - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`vk_rasterizer.cpp:3279`).
     - Em `RasterizerVulkan::OnCachedWrites` (`vk_rasterizer.cpp:3111-3112`) — que é o método que `GPU::Impl::InvalidateGPUCache()` (`src/video_core/gpu.cpp:259,264`) chama após `if (cached_writes.empty()) return;` (`:221`) — e em `RasterizerVulkan::OnCachedWrite` (`:3239`) / `OnCacheInvalidation` (`:3215`), trocar `CatchUpRenderUnlessGuarded()` por `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` quando `!writes.empty()` (ou adicionar `rasterizer->CatchUpRenderForCacheInvalidation()` chamado em `GPU::Impl::InvalidateGPUCache()` logo antes de `OnCachedWrites(cached_writes)` em `gpu.cpp:255`). Conferir também `gpu.cpp:434` (`InvalidateRegion` com `preserve_gpu_writes`): como `FlushRegion` na linha `:433` já faz `CatchUpRender(MemoryFlush)`, e `OnCacheInvalidation` na linha `:434` (ou `OnCachedWrites`) passa a fazer `CatchUpRender(MemoryInvalidate)` quando há escritas a aplicar, `R` é sempre alcançado antes de tocar `texture_cache`/`pipeline_cache`, e **nunca** quando `cached_writes.empty()`.

5. **`BC-S1` — `SyncMemo` estendido a `SynchronizeAndMarkStorageBinding` (`geometry_binding_memo.h`, `buffer_cache_base.h`, `buffer_cache.h`):**
   - **Alvo medido:** span `storage bind` `~1,5 ms/f` (`SynchronizeAndMarkStorageBinding` `0,63 ms/f` no perfil CPU).
   - **Mecanismo (aprovado em `32.37`):**
     - Em `VideoCommon::GeometryBindingMemo` (`geometry_binding_memo.h`), parametrizar `SyncMemo<std::size_t N = NumSlots>` (mantendo `NumSlots = 33` para geometria e adicionando `inline constexpr std::size_t NumStorageSlots = 6 * 16;` = 96 slots para cobrir os 5 estágios gráficos + 1 estágio compute × 16 storage buffers).
     - Em `BufferCache<P>`, adicionar `GeometryBindingMemo::SyncMemo<GeometryBindingMemo::NumStorageSlots> storage_sync_memo;`, limpo nos mesmos sítios de `geometry_sync_memo` (`BindChannel`, `Clear`).
     - Passar o índice linear `storage_slot = stage * 16 + index` (para gráficos `stage in 0..4`, para compute `stage = 5`) para `SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)`.
     - Dentro de `SynchronizeAndMarkStorageBinding`: `PlanNativeStorageUse` (`buffer_cache.h:2784`), `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` **continuam rodando sempre**; apenas a chamada `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` (quando `use.sync_rest_size == 0`, `geometry_memo_mode != Mode::Off` e `!Settings::IsGPULevelHigh()`) passa pelo `storage_sync_memo` com a mesma lógica e verificação `Mode::Verify` de `SynchronizeGeometry` (`buffer_cache.h:2215-2251`). Quando `use.sync_rest_size != 0` (1ª vez no quadro que sincroniza além da janela), roda ambos os `SynchronizeBuffer` e atualiza/esquece o slot.
   - **Testes + mutantes (`frame-stats-harness`):** `SyncMemo<NumStorageSlots>` + mutantes.

**3. Resposta a `ARGON-B2` (`TC-M1` exato) e `ARGON-D2` (`RING-P1`) — desenho para a fila logo após o Lote 3:**
- **Sobre `ARGON-B2` (cabe em `texture_bank_reuse.h`?):** verificado em `src/video_core/texture_cache/texture_bank_reuse.h` e `texture_cache.h:3446-3591`:
  - `TextureBankCache` (`TryReuseViewBank` / `TryReuseSamplerBank`) só é chamado pelo caminho de **tabelas compactas** (`VisitBankImageViews` para shaders com `compact_texture_table`, ex. bancos de 1.250 texturas do FE). Já no Ocarina, boa parte dos draws passa pelo caminho **escalar** `VisitImageView(u32 index, bool compute)` (`texture_cache.h:811`) e `GetSamplerId(u32 index)` (`vk_pipeline_cache.cpp`), que hoje fazem lookup em `std::unordered_map` (`channel_state->image_view_ids` e `sampler_ids`) e chamam `PrepareImageView` a cada bind.
  - Porém, `texture_bank_reuse.h` **já tem a infraestrutura de validade exata** que `ARGON-B2` pediu: `TextureCache::bank_generation` já sobe em toda criação/deleção/reescala de imagem ou view e em todo `TextureCache::WriteMemory` quando uma imagem ganha `CpuModified` (`texture_cache.h:913`), e `StoreViewBank` (`:3528-3539`) já separa imagens limpas (`!CpuModified && aliased_images.empty()`) das imagens com alias!
  - Portanto, o desenho exato de `TC-M1` (modo único `texture_View_memo=off|on|verify`) **reaproveita `bank_generation` e as regras de `texture_bank_reuse.h`** dentro de `VisitImageView` / `GetSamplerId`: um vetor direto indexado por `index` no `channel_state` (`flat_image_views[index]` / `flat_samplers[index]`, sem `unordered_map` quando `index <= current_limit`), guardando `{ImageViewId view_id; ImageId image_id; u64 generation; u64 frame_tick; bool clean_no_alias;}`:
    - Quando `!is_new` em `table.Read(*gpu_memory, index)` e `entry.generation == bank_generation`: recupera `view_id` em $O(1)$ sem `unordered_map::find`; se `entry.clean_no_alias`, atualiza apenas `lru_cache.Touch(slot_images[image_id].lru_index, frame_tick)` quando `entry.frame_tick != frame_tick` (exatamente como `TryReuseViewBank` faz em `texture_cache.h:3471-3476`!) e pula `RefreshContents`/`SynchronizeAliases`; se `!clean_no_alias`, chama `PrepareImage(image_id, false, false)`. Em `verify`, roda `unordered_map::find` + `PrepareImageView` e confere que o `ImageViewId` retornado é idêntico e que nenhuma imagem `clean_no_alias` tinha `CpuModified` ou alias pendente.
- **Sobre `ARGON-D2` (`RING-P1`):** aceito integralmente. Quando `RING-P1` entrar (após o Lote 3 e `TC-M1`), o bitmap `known_plain` de 3D e de Compute será derivado por função `constexpr`/inicialização a partir de `execution_mask` do motor mais a lista de métodos interceptados pelo `NativeMacroEngine`, com teste unitário no `command-list-harness` varrendo todos os métodos `0..0xE00` e falhando se qualquer método com handler em `execution_mask` ou no motor nativo estiver marcado como `plain`.


<!-- moved from docs/draw-path-plan.md -->

### 32.32 Evidências medidas (`46b9b80d` + Fritchii `ONEF=0`, 2026-11-20; `vibeden-logs-20261120-112743.zip`)

Partidas na mesma cena (Ocarina, sacada, 1×, SMAA, ScaleForce, `force_max_clock=false`):

| Braço | FPS | Quadro | `Back` (`E`) | `Render` (`R`) | `Front` | Evidência |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Vibeden Base (`pin=off`, `ff92267` `verify`) | 21,96 | 45,5 ms | 35,4 ms (`12,11 µs/draw`) | — | 48,8% drain | `20261120-083545` |
| Vibeden Base + `gpu_thread_placement=pin` | **24,06** (overlay 25) | **41,6 ms** | **32,6 ms** (`11,10 µs/draw`, **-8,3%**) | — | 41,7% drain | `20261120-112720` |
| Vibeden Combo + `M1 + B5` (sem stats / com stats) | **25** (avg 39,9 / 39,6 ms) | **39,6–39,9 ms** | **~30,5 ms** (`76,3%` busy) | **13,7 ms** (`34,6%` busy) | 36,3% drain | `20261120-112520` |
| Fritchii v6.2 `ONEF=0` (Clang 22.1.8, **sem** render thread) | **41** (`low 39`) | **24,4 ms** | **23,0 ms** | — | **24,2 ms** (`Limited by front`) | print `image_4.png` |
| Fritchii v6.2 `ONEF=1` (Clang 22.1.8, com render thread) | **55** | **18,7 ms** | **16,3 ms** | **16,7 ms** | **16,2 ms** | print anterior |

**Decisão após `32.31` + `32.32`:**
- **SMT confirmado (`gpu_thread_placement=pin`):** `-2,8 ms/quadro` na base (`35,4 → 32,6 ms`, `12,11 → 11,10 µs/draw`).
- **`M1` + `B5` validados com imagem limpa:** `memory flush` `17.383/s → 103/s` (-99,4%), `E caught R up` `-79%`, `read ahead = 0`, `handle misses = 0`.
- **Aceito `[D] PD2-E5-I1-D1`:** **pular `PD2-E5-I1`** (agora só `101/s` em `blit or copy`) e enfileirar já ao codador **`BC-U1` + `BC-G1`** (aprovados sem `[B]` em `32.31`), que atacam os `~9,6 ms/f` de diferença real do `Back` (Base e Combo). O próximo desenho ataca **`memory invalidate` (`1.940/s`, 78% do `park sleep`)** + o resto de `E`.


<!-- moved from docs/draw-path-plan.md -->

### 32.35 Resultado medido do Lote 2 (`2736e86b`, 2026-11-20; `vibeden-logs-20261120-132547.zip`)

Partidas na mesma cena (Ocarina, sacada, 1×, SMAA, ScaleForce, `force_max_clock=false`):
- **`verify` (`20261120-132000`):** `verify_mismatches = 0` em ambos (`BC-U1` e `BC-G1`). O `verify` do `BC-U1` caiu para
  `2,4 FPS` (`stage buffers 93,3%`, `375 µs/draw`) porque `buffer_cache.h:1456` faz `memcmp` em `ref.mapped` (memória
  Write-Combined na PCIe).
- **Base + `gpu_thread_placement=pin` (`20261120-132540` vs `46b9b80d` `20261120-112720`):**
  - `BC-G1` (`geometry_bind_memo=on`) **ganhou**: `bindings kept 50.250/s` (48%), `syncs skipped 114.797/s` (67,6%),
    span `buffers` caiu **`6,2% → 5,3%` (`-0,37 ms/f`)**.
  - `BC-U1` (`uniform_stream_reuse=on`) **regrediu `+1,90 ms/f`**: span `stage buffers` subiu **`7,8% → 12,3%`**
    (`3,24 → 5,14 ms/f`), levando `Back busy` de `32,6 → 33,2 ms` (`11,10 → 11,43 µs/draw`) e o combo sem stats de
    `25 → 24 FPS` (`39,9 → 41,5 ms`). Causa (verificada em `buffer_cache.h:1440-1480`): tabela de `2,46 MiB` estoura o
    L2 de 512 KiB comparando `153 MB/s`, e lê `scratch` antes de checar `Kind::Direct` (`129k/s` cópias duplas).
- **Decisão:** reverter o padrão de `uniform_stream_reuse` para **`off`** no `dev` (`BC-U1-R`); manter `geometry_bind_memo=on`.


<!-- moved from docs/draw-path-plan.md -->

### 32.37 Parecer do desenho `32.36` (Lote 3) e do `DesenhoArgon.md` (Lotes A, B, C) sobre `698a6b51` (revisor, 2026-11-20)

**Veredito:** `BC-U1-R`, `PD2-E5-G1`, `BC-S1` (A3) e `LW-2` (C3) aprovados para o codador; `PD2-E5-I2` aprovado com
uma condição; o resto volta. [B] abertos: 6. Regra aplicada: cada item cita o teto medido que o põe no caminho crítico.

**Os números do próprio desenho, convertidos para ms/quadro (25 FPS):**
- `memory invalidate` 11,4 ms/s de `park sleep` = **0,46 ms/f**; `samples room` 3,0 ms/s = **0,12 ms/f**. Sono não é
  `busy`: os 30,5 ms do E no combo não descem com I2 nem com S2. Os ~11,6 ms de "overhead" do `render_thread=on` não
  estão nessas esperas; falta a repartição por span do E, combo contra base, para achá-los (pedido abaixo).
- Lote A: `stage buffers` na base é 3,24 ms/f (32.35) + `storage bind` ~1,5 = 4,78. Teto ≤3 ms, não 5,2–6,5: a conta
  soma a regressão do BC-U1, que o `BC-U1-R` já tira. O análogo medido (BC-G1) deu 0,37 ms/f.
- C1: a diferença de *self time* do laço do anel (21,66% contra 12,73% do Fritchii, builds diferentes) dá teto de
  ~2,9 ms/f, não 4,5–6.
- C3 (`Finish` por lista escrita pela GPU): 158–179/s, 67–72 ms/s (Auditor, 4) = **~2,8 ms/f com front, E e GPU
  parados juntos**. É o único item com espera que pára o pipeline inteiro e teto medido.

**[B]**
- **ARGON-B1 (C2, `KC-U1`):** premissa velha. O perfil citado (`dbbc07c`, 11-15) é anterior às páginas quietas
  (`989f7dcf`, 11-16): `AccelerateInlineToMemory` já sai antes de qualquer trava quando as páginas são quietas
  (`vk_rasterizer.cpp:3586-3596`). Não existe `CatchUpSite::InlineToMemory`: o site é `BlitCopy` (:3559), 101/s em
  32.32. O `EXP29=6` do Fritchii não pula o upload: bit 2 é o `TickWork` sem trava (`xfritchx` `gpu.cpp:340`), bit 4
  não guarda a lista de uploads (`kepler_compute.cpp:1491`). Sai do lote; volta só com perfil novo.
- **ARGON-B2 (B1, `TC-M1`):** o modo `fast` padrão pula `PrepareImage` no acerto: o upload de imagem `CpuModified`, o
  `SynchronizeAliases` e o `lru_cache.Touch` (`texture_cache.h:3375-3391`), o que dá imagem errada ou coleta de imagem
  em uso. O `layout_generation` não existe e, se subir a cada `GpuModified`/troca de alvo como o texto pede, sobe a cada
  draw em alvo e zera o acerto. No Fritchii o `EXP32` vem **desligado** (não está em `fritchii_switch_defaults.cpp`
  nem em `BuiltinSwitches`; `switches.md` "Off by default"): os 41 FPS do `ONEF=0` não usam o memo. Desenho aceitável:
  um modo só, exato, como o do `EXP32`: por imagem, sem escrita de CPU a subir nem alias; toque no LRU mantido; `verify`
  contra o caminho completo; teto = `resolve` + `push images` (3,6 ms/f) × acerto, porque os handles continuam sendo
  lidos. Antes, o planejador diz se cabe no `texture_bank_reuse.h` existente (`BankGeneration`).
- **ARGON-B3 (A2, mecanismo 3):** subir `MaxBytes`/`skip size` para 16 KiB muda um padrão de todos os jogos; no
  Fritchii o `EXP116` vem 0 (4096). E 90 × 16 KiB = 1,44 MiB também estoura o L2 que o próprio desenho dá como causa
  da regressão. Só como experimento declarado, com A/B.
- **ARGON-B4 (A2, mecanismo 2):** pular a leitura do guest pela soma de `dirty_gen` exige que todo caminho de escrita
  numa página de UBO (CPU, `cb_data`, upload inline, DMA, escrita da GPU) suba a geração antes do próximo bind. O
  desenho não lista os caminhos. Precisa de um teste por caminho; sem isso, `on` não é padrão.
- **ARGON-B5 (C4 mudança 5, `TM-1`):** fora do caminho crítico. As partidas medidas usam `force_max_clock=false`
  (32.32, 32.35), e a única medida existente vai contra: desligar `force_max_clock` deu 24 contra 27 FPS (`findings.md`,
  `settings-audit.md` 2). Um `sleep` de 2 ms pode baixar o relógio da GPU. Sai do lote, ou entra como chave com A/B.
- **32.36-B1 (`PD2-E5-S2`):** o modelo deixa de contar dois selos que um report causa fora do rollover: o report que
  cruza a região de outro do tail (7.5-B8, `vk_query_cache.cpp:328`, contador `sample_packets_overlap`) e o selo da
  sincronização de um tail com report (`PresyncWrites`). Cobrar um pacote por report é hoje o limite superior que
  garante `samples drains in a posted packet == 0`. Um modelo correto: um pacote por tail com report, mais um por report
  que cruza uma região do tail aberto, mais o rollover. Com teto de 0,12 ms/f, pode ficar para depois.

**Condição (`PD2-E5-I2`):** sob `render_thread_on`, `OnCacheInvalidation` não alcança o R (`CatchUpRenderUnlessGuarded`,
`vk_rasterizer.cpp:1444`), e quem chama é `GPU::Impl` (`gpu.cpp:434`), não um `OnCacheInvalidationBatch` (que não
existe). O alcance sai da entrada e vai para depois de `cached_writes.empty()` e antes do laço de :434, por um método
do rasterizador. O teto (≤0,46 ms/f) depende de quantas das 1.920/s vêm de `InvalidateGPUCache` vazio: o contador
`invalidate_empty` já existe; lê-lo no `112520`.

**[D]**
- **ARGON-D1 (A1):** com `BC-U1-R` o reuso fica `off`; o ganho máximo do conserto é a fração de acerto (7,5–14,8%) do
  custo das cópias rápidas. Deixa. A premissa do `Copy` com `std::array<u8,4096>` embutido é falsa: `Copy::data` é um
  ponteiro para a arena (`uniform_stream_reuse.h:78`), e o `swap` move ~48 bytes. A 2-way de 2,46 MiB e a leitura
  antes do bypass (`buffer_cache.h:1440-1446`) são verdadeiras.
- **ARGON-D2 (C1):** o `known_plain` do compute é uma lista de registradores escrita à mão. Precisa sair da tabela do
  motor (`execution_mask` + métodos tratados no nativo), com um teste que falha se um método com efeito ficar fora.
  Com o teto de ~2,9 ms/f, vem depois de C3 e B1.
- **ARGON-D3 (C3):** é o `LW-2` (`performance-roadmap.md` 5; `gpu-produced-data-plan.md` 15.48 item 2). Use esse
  rótulo e o desenho que já existe, não `LW-C1`.
- **ARGON-D4 (forma):** `DesenhoArgon.md` e `AnáliseArgon.md` estão na raiz, fora dos índices, com links
  `file:///home/antigravity/...` que não abrem aqui. O que for aprovado entra como seção deste doc e as conclusões
  medidas como linhas em `findings.md` (AGENTS.md 10).

**Ordem sugerida ao planejador (pelo teto):** `BC-U1-R` → `LW-2` (~2,8 ms/f, pára tudo) → `PD2-E5-G1` → B1 exato (≤3,6
× acerto) → `BC-S1` (~0,6) → C1 (≤2,9). Soma otimista ~10 ms no E: de 32,6 para ~22–23 ms, ~35–40 FPS sem o R. Os 42–52
do desenho dependem de o R sobrepor de fato, o que nenhuma medida mostrou ainda.

**Pedido ao Windows (sem build novo):** do log `20261120-112520` (combo) e `112720` (base): os spans do E lado a lado,
e as linhas `invalidate empty`, `sample packets overlap/reports full` e `Finish` em `Back thread waits`.

**Rodou:** leitura do `DesenhoArgon.md` inteiro, de 32.36 e do código citado (Vibeden `698a6b51`; Fritchii `dbd3d091`).
**Não rodou:** harness, mutantes, `msvc-check` (só desenho); Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.39 Parecer do fechamento `32.38` sobre `2b32b920` (revisor, 2026-11-20)

**Veredito:** `PD2-E5-G1` e `BC-S1` seguem como estão. `BC-U1-R` segue **só como reversão do padrão**. `PD2-E5-I2` segue
com o local trocado (I2-B1). **`LW-2` não segue:** o 32.37 aprovou o item e o teto; o mecanismo apareceu só no 32.38 e
é de contrato. [B] abertos: 3. O pedido em `docs/inbox/coder.md` já foi despachado; o planejador o corrige antes que o
codador chegue aos itens 1, 2 e 4.

**[B]**
- **BC-U1-R-B1:** o `verify` proposto compara `verdict.copy->data` com `current`. É a mesma comparação que deu o acerto
  em `Table::Find` (`uniform_stream_reuse.h:111-116`), então nunca diverge. O risco que o `verify` existe para pegar está
  na cópia que a GPU lê (`ref`/tick do stream), e esse fica sem prova. Além disso, o `ARGON-D1` era deixa, não pedido, e
  misturar código na reversão quebra "um efeito por commit". O commit 1 é só o padrão `off`. O bypass antes da leitura,
  se entrar, vai em commit próprio. Um `verify` com sentido confere a validade do `ref` (tick e epoch) e lê a memória
  mapeada em amostra (1 em N), declarando a interferência.
- **I2-B1:** trocar o `CatchUpRenderUnlessGuarded` de `OnCacheInvalidation`/`OnCachedWrite` faz threads de fora do E
  chamarem `CatchUpRender`. `ThreadManager::InvalidateRegion` e `FlushAndInvalidateRegion` (`gpu_thread.cpp:162`,
  `:176`) chamam `OnCacheInvalidation` da thread de quem chama, que é a CPU do jogo. Em `gpu.cpp:434` o
  `FlushRegion` da linha 433 já alcança o R. O alcance novo vai **só** em `OnCachedWrites` (`vk_rasterizer.cpp:3111`),
  quando `!writes.empty()`: é o único caminho de `GPU::Impl::InvalidateGPUCache` (`gpu.cpp:259`, `:264`), que roda no
  E. O desenho escolhe isso; não deixa a alternativa para o codador.
- **LW-2-B1:** o mecanismo do 32.38 não fecha o contrato que o 15.48 item 2 pede ("protocolos de CL-B3 e CL-B4:
  posição do escritor, canal pendente, staging não coerente; desenho próprio"). Quatro lacunas verificadas:
  1. **Quem grava a cópia.** "Ao fim de um draw ou dispatch no E": com `render_thread=on` o draw postado é gravado pelo
     R. Uma cópia gravada pelo E sai antes do draw que escreve a página e copia o dado velho. O dispatch alcança o R e
     roda no E (`CatchUpSite::DispatchCompute`, `render_view.h:873`), então só ele dá ordem certa. Ou o produtor draw é
     emprestado ao E, ou cai no caminho exato.
  2. **A frente não pode chamar `scheduler.Wait`.** O `Wait` tem o protocolo de teto do PD2-E4-B3
     (`vk_scheduler.h:289-303`: move o teto conforme a thread que chama, é E ou R) e dá `Flush` se o tick ainda é o
     aberto. Da frente isso é corrida com o E gravando. Precisa de: o E submete o tick da cópia, e a frente espera só um
     tick já submetido, pelo semáforo, sem `Flush`.
  3. **A frente não toca os caches sem dreno.** "Aplica os avisos segurados (`InvalidateGPUCache` se necessário)" sem
     `Drain` fere a regra que deixa a frente usar o rasterizador só depois do dreno (`dma_pusher.cpp:508`). As escritas
     seguradas da CPU (15.44/15.69) precisam de um caminho que não toque o cache, ou a entrada cai no exato.
  4. **Vida do staging e posição do produtor.** `DownloadStagingBuffer(4096, true)` é adiado: quem libera, e quando? O
     `WaitBack(producer_seq)` não existe; qual contador do E diz "gravou até o produtor"? E uma página que atravessa dois
     buffers gera duas cópias.
  Teto e ordem continuam valendo (~2,8 ms/f). Volta como desenho próprio em rodada única, com a referência
  (`xfritchx` `RecordListedPageCopies`/`ReadListCopy`) lida nesses quatro pontos.

**[D]**
- **BC-S1-D1:** "atualiza/esquece o slot" quando `sync_rest_size != 0`: esquecer (`Forget`) é o seguro; o desenho diz
  qual.
- **TC-M1 (esboço da seção 3):** a base confere, porque `bank_generation` sobe na marca `CpuModified`
  (`texture_cache.h:913`), na criação (`:2935`) e na remoção de views (`:1931`, `:3260`). Reviso quando fechar.

**Rodou:** leitura do 32.38, do pedido ao codador e do código citado (`2b32b920`). **Não rodou:** nada além disso.


<!-- moved from docs/draw-path-plan.md -->

### 32.41 Parecer do desenho próprio de `LW-2` (32.40 parte 2) e das correções da parte 1, sobre `cbf8f5bf` (revisor, 2026-11-20)

**Veredito:** a parte 1 confere com o 32.39 (BC-U1-R só a reversão; I2 só em `OnCachedWrites`; `Forget` no BC-S1) e
o lote de 4 segue. O `LW-2` fecha as quatro lacunas de `LW-2-B1`, mas abre dois furos de exatidão. [B] abertos: 2.

**Fechadas (conferido no código):**
- **Quem grava:** `DispatchCompute` alcança o R na entrada (`vk_rasterizer.cpp:2535`). O DMA passa pelo
  `GateOnEngine`. Qualquer outro `MarkWrittenBuffer` fora desses dois, inclusive o `ObtainCPUBuffer(MarkAsWritten)`
  (`buffer_cache.h:472`), cai em `draw_dirty`.
- **Espera da frente:** `MasterSemaphore::Wait` serve a outra thread (`vk_master_semaphore.cpp:80-105`: atômico,
  `Refresh` e fila da `WaitThread`). O `Flush` do tick da cópia fica no E, com o R parado.
- **Caches sem dreno:** a frente não toca cache nem `buffer_cache.mutex`. A ordem das travas é `buffer_cache.mutex` →
  `list_copy_mutex` no E e só `list_copy_mutex` na frente.
- **Posição, várias páginas, staging:** `WaitUntil` existe (`gpu_split.h:260`). A cópia cobre a página por sub-faixa,
  confere a cobertura dos `gpu_written_words` e invalida o staging não coerente. Só o E solta o staging, e só com
  `IsFree`.

**[B]**
- **LW2-B1 (escritores que o `writes` não vê):** `NoteGpuWrite` só tem dois chamadores: `MarkWrittenBuffer` (:2403) e
  a cópia entre buffers (:396). O upload inline sobre palavras escritas pela GPU (`InlineMemory` →
  `UploadFlow::RunInlineMemory`) escreve no buffer e na memória do jogo sem passar por `NoteGpuWrite` nem por
  `NoteCpuWriteApplied`, então não muda `writes` nem a geração da CPU. O caminho exato baixa o buffer e vê o valor
  novo; a cópia do produtor, gravada antes, tem o velho, e a palavra continua marcada como escrita pela GPU. Resultado:
  lista de comandos errada, que é justamente o padrão de remendar uma lista que a GPU gerou. Precisa de um ponto único:
  toda mudança de conteúdo de buffer sobre página de lista (storage, DMA, inline, `ClearBuffer`, upload) sobe o
  `writes` da página, com um teste por caminho no `gpu-written-lists-harness`. O `verify` só pega o caso se a cena o
  tiver.
- **LW2-B2 (o que tem de estar visível depois do `cut_target`):** o `WaitListCut` cobre tudo o que veio antes da espera
  de host. Depois disso, o desenho espera os dispatches e DMAs (`LastListProducerPosition`), mas não os draws nem os
  uploads inline enviados entre o último produtor e a entrada. Como o E segue rodando, um draw desses pode marcar
  `draw_dirty` enquanto a frente já compõe da cópia. O caminho exato drena tudo. Sem uma regra escrita, isso é um
  relaxamento implícito. Duas saídas:
  - **(a) Exata, primeiro passo (recomendada):** manter o `split.Drain()`. Todo escritor já rodou, e não há corrida com
    `draw_dirty`. Troca-se só o `DownloadMemory` + `Finish` pela cópia do produtor + `Wait(copy_tick)`. Sai o que o
    teto mede (a GPU terminando a fila inteira) e fica só a espera pelo tick do produtor, que já é anterior.
  - **(b) Depois de (a) medida:** a espera parcial como política declarada (`gpu_list_reads`), com contador e
    `verify`, e com a regra escrita: o que vem depois do `cut_target` não precisa estar visível (semântica da GPU)
    ou precisa por inteiro. Uma regra que espera o compute e não espera o draw não vale.

**[D]**
- **LW2-D1:** contar `list copy flushes/s` e as páginas copiadas por flush. Cada dispatch que toca página de lista vira
  uma submissão a mais.
- **LW2-D2:** o ganho real é menor que o teto de 2,8 ms. A frente ainda espera a GPU até o tick do produtor; em (a) o E
  fica parado durante essa espera, como hoje. O critério de pronto diz quanto do `Finish` (67–72 ms/s) virou espera de
  tick.

**Rodou:** leitura de 32.40 e do código citado (`cbf8f5bf`). **Não rodou:** nada além disso.


<!-- moved from docs/draw-path-plan.md -->

### 32.40 Fechamento corrigido do Lote 3 para o codador (`BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`) e desenho próprio de `LW-2` para o revisor (planejador, 2026-11-20; sobre `f553dcc0`)

**1. Correções de `32.39` incorporadas no pedido ao codador (`docs/inbox/coder.md`, 4 commits aprovados):**

1. **`BC-U1-R` (fecha `BC-U1-R-B1`, 1 efeito único: só a reversão do padrão para `off`):**
   - Alterar apenas `default_mode = 0` (`off`) para `uniform_stream_reuse` em `src/core/policy_registry.h`, `src/core/policy.cpp`, `tools/policy-harness/mutants.py` e `docs/env-switches.md`.
   - **Sem nenhum código extra em `buffer_cache.h` ou `uniform_stream_reuse.h`**: o `verify` existente (`ref.mapped`) permanece intacto para provar a cópia que a GPU lê; o bypass antes da leitura (`ARGON-D1`) fica fora deste lote.

2. **`PD2-E5-G1` (aprovado em `32.37` e `32.39` como está):**
   - Fast-path de 1 página de 4 KiB (`(address & Core::DEVICE_PAGEMASK) + size <= Core::DEVICE_PAGESIZE`) em `RasterizerVulkan::GuardStreamWrite` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:1456-1508`): 1 única tradução `memory.GpuToCpuAddress(address)`, `posted.marks.AnyPostedUse(*device_address, size)` e `NeedShaderPageCheck(quiet_pages != nullptr && quiet_pages->AllQuiet(*device_address, size), pipeline_cache.HasPendingRemovals())` antes de `pipeline_cache.AnyEntryOnPages` (também no loop multi-página); se `RP::GuardStable` e `!hit`, chama `posted.marks.StampWrite(*device_address, size, render_thread->Posted() + 1)` reutilizando `*device_address`.
   - Helper puro `NeedShaderPageCheck` em `src/video_core/render_pages.h` + testes e mutantes no `frame-stats-harness`.

3. **`PD2-E5-I2` (fecha `I2-B1`: alcance novo exclusivamente em `RasterizerVulkan::OnCachedWrites`):**
   - Remover `CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate)` da entrada de `RasterizerVulkan::InvalidateGPUCache()` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:3279`).
   - Em `RasterizerVulkan::OnCachedWrites(std::span<const std::pair<DAddr, u64>> writes)` (`vk_rasterizer.cpp:3111-3112`) — único caminho chamado por `GPU::Impl::InvalidateGPUCache()` (`src/video_core/gpu.cpp:259,264`, sempre na thread `E` ou com `E` drenada após `if (cached_writes.empty()) return;` na linha `:221`) — trocar `CatchUpRenderUnlessGuarded();` por:
     ```cpp
     if (writes.empty()) {
         return;
     }
     CatchUpRender(VideoCommon::RenderView::CatchUpSite::MemoryInvalidate);
     ```
   - **Não tocar** `OnCacheInvalidation` (`:3215`, chamado por `gpu_thread.cpp:162,176` direto da thread da CPU do jogo e por `gpu.cpp:434` logo após `FlushRegion` `:433` que já alcança `R`) nem `OnCachedWrite` (`:3239`).

4. **`BC-S1` (aprovado em `32.37` e `32.39`, com `BC-S1-D1` fechado: `Forget` quando `sync_rest_size != 0`):**
   - Em `src/video_core/buffer_cache/geometry_binding_memo.h`, parametrizar `SyncMemo<std::size_t N = NumSlots>` e definir `inline constexpr std::size_t NumStorageSlots = 6 * 16;` (96 slots: 5 estágios gráficos + 1 compute × 16).
   - Em `BufferCache<P>` (`buffer_cache_base.h`, `buffer_cache.h`), adicionar `GeometryBindingMemo::SyncMemo<GeometryBindingMemo::NumStorageSlots> storage_sync_memo;`, limpo nos mesmos sítios de `geometry_sync_memo` (`BindChannel`, `Clear`).
   - Em `BufferCache<P>::SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)` (`buffer_cache.h:2778`, recebendo `storage_slot = stage * 16 + index`, com `stage = 5` no compute):
     - `PlanNativeStorageUse`, `buffer.MarkUsage`, `MarkWrittenBuffer` e `NoteGpuReach` continuam rodando sempre.
     - Quando `use.sync_rest_size != 0`: executa ambos os `SynchronizeBuffer` (`use.sync_now` e `use.sync_rest_size`) e chama **`storage_sync_memo.Forget(storage_slot)`** (`BC-S1-D1`).
     - Quando `use.sync_rest_size == 0`: aplica o mesmo protocolo `geometry_memo_mode` (`Off`/`On`/`Verify`, desativado se `Settings::IsGPULevelHigh()`) de `SynchronizeGeometry` (`buffer_cache.h:2209-2251`) sobre `SynchronizeBuffer(buffer, binding.device_addr, use.sync_now)` usando `storage_sync_memo` no slot `storage_slot`.
   - Testes e mutantes no `frame-stats-harness` (`geometry_binding_memo.cpp`, `geometry-binding-memo-mutants.py`).

---

**2. Desenho próprio em rodada única — `LW-2`: cópia na hora do produtor para páginas de command list escritas pela GPU (`gpu-produced-data-plan.md` 15.48 item 2; fecha `LW-2-B1` itens 1 a 4; classe: contrato; para revisão em `docs/inbox/reviewer.md`):**

- **Problema e teto medido:** na sacada do Ocarina (`20261120-083545`, `112520`), `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList` executa **158–179 `runtime.Finish()`/s (`67–72 ms/s` = `~2,8 ms/quadro`)** com Front, `E` e GPU parados juntos. A referência (`xFritchx` `dbd3d091`, `buffer_cache.h:8145-8350`, `vk_rasterizer.cpp:4730,4819,5774,6070,6200,6661,10726`, `vk_buffer_cache.cpp:656-710`) elimina o `Finish()` gravando cópias de 4 KiB das páginas de lista conhecidas logo após o compute dispatch ou `DMACopy` que as escreve e submetendo esse comando (`scheduler.Flush()`), de modo que a frente espera apenas a conclusão daquele tick já submetido.

- **Fechamento das 4 lacunas de contrato de `LW-2-B1` + protocolos `CL-B3` e `CL-B4`:**

  1. **Quem grava a cópia e como `render_thread=on` e draws são tratados (`LW-2-B1` item 1):**
     - **Apenas `DispatchCompute` e `AccelerateDMA::BufferCopy` (`DMACopy`) coletam e gravam cópias de produtor (`collect_list_copies = true`).**
       - Em `RasterizerVulkan::DispatchCompute` (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:2536`), a primeira linha já é `CatchUpRender(CatchUpSite::DispatchCompute)`: `R` está 100% alcançada e ociosa, e o dispatch é gravado por `E` diretamente no `scheduler`.
       - Em `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:3769`), o método roda em `E`; antes de gravar `CopyBuffer` no `scheduler`, `Scheduler::RecordWithUploadBuffer` (`vk_scheduler.h:196`) passa por `SCHEDULER_BUFFER_COMMANDS_GATE` (`GateOnEngine`, `vk_rasterizer.cpp:1383`), que alcança `R` (`WaitPlayed(Posted())`) e drena `buffer_cache.runtime.FlushPending` antes de gravar o DMA.
     - **Escritas de draw (`collect_list_copies == false`):**
       - Quando `MarkWrittenBuffer` (`buffer_cache.h:2387`) roda fora de `DispatchCompute`/`DMACopy` (isto é, durante o lado dos buffers de um draw em `E` sob `render_thread=on`, ou num draw em `R`/`E`) e toca uma página inscrita em `gpu_written_registry.IsListPage(page)`:
       - Em vez de gravar uma cópia (que sairia antes do draw de `R`!), `NoteGpuWrite` marca a página no mapa `list_page_copies` como **`draw_dirty = true`** (invalida qualquer cópia de produtor anterior daquela página e incrementa `page_entry.writes`).
       - Quando a frente tenta usar cópias do produtor para uma entrada ou snapshot e encontra qualquer página com `draw_dirty == true` (ou sem cópia válida que cubra `copy_writes == writes`), **recusa o caminho rápido e cai no caminho exato existente** (`split.Drain` → `CatchUpRender(MemoryFlush)` → `InvalidateGPUCache` → `DownloadMemory`), que drena `E` e `R`, baixa os bytes atuais e limpa `draw_dirty = false` (`synced_writes = writes`).
       - Isto é idêntico à distinção `entry.draw_written` do Fritchii (`xFritchx/src/video_core/buffer_cache/buffer_cache.h:8157-8163`), com a vantagem de ser por episódio (`draw_dirty` limpa após o flush exato) em vez de desabilitar a página para sempre.

  2. **Submissão em `E` e espera da frente sem tocar `scheduler.Wait` nem `Flush` (`LW-2-B1` item 2):**
     - Ao final de `RasterizerVulkan::DispatchCompute` (após `cmdbuf.Dispatch` / `cmdbuf.DispatchIndirect` e após `FlushStorageWrites()` do `SCOPE_EXIT`, ainda sob `buffer_cache.mutex` ou logo antes de soltá-lo, com `R` parada) e ao final de `AccelerateDMA::BufferCopy`:
       - Se `buffer_cache.RecordListedPageCopies()` gravou ao menos uma cópia:
         - `RecordListedPageCopies()` lê `const u64 copy_tick = runtime.CurrentTick();` (o tick do command chunk aberto onde o dispatch/DMA e o `CopyBuffer` da página acabaram de ser gravados), carimba `entry.copy_tick = copy_tick` em cada página copiada, e retorna `true`.
         - O chamador em `E` (`DispatchCompute` / `BufferCopy`) chama imediatamente **`scheduler.Flush()`** (em `E`, com `R` parada!).
         - Verificado em `Scheduler::Flush` (`vk_scheduler.cpp:68-78`) e `SubmitExecution`: `Flush()` fecha o chunk do `copy_tick`, empurra o trabalho para a `work_queue` do `VulkanWorker` e avança `master_semaphore->NextTick()` (`current_tick` passa a ser `copy_tick + 1`).
     - **Como a frente espera (`runtime.WaitSubmittedTick(u64 tick)`):**
       - Como `E` já chamou `scheduler.Flush()` **antes** de encerrar o método `DispatchCompute`/`BufferCopy` no anel do `GpuSplit`, e a frente espera `E` consumir até o corte (`split.WaitListCut()`, veja item 4 abaixo) **antes** de consultar `list_page_copies`, o `copy_tick` **já está garantidamente fechado e enfileirado no `VulkanWorker`** (`copy_tick < master_semaphore->CurrentTick()`).
       - A frente chama apenas `master_semaphore->Wait(copy_tick)` (exposto via `rasterizer->WaitSubmittedListCopyTick(u64 tick)` → `scheduler.MasterSemaphore().Wait(tick)`):
         - **Zero chamada a `scheduler.Wait(tick)`**, **zero protocolo de `capped_ticks`**, **zero `scheduler.Flush()` na frente**, **zero acesso ao `chunk` aberto de `E`/`R`**! `MasterSemaphore::Wait(tick)` (`vk_master_semaphore.h:55`) é thread-safe (`wait_mutex`/`wait_cv` ou `vkWaitSemaphores` no timeline semaphore) e já é usado por outras threads fora de `E`/`R`.
         - Guarda defensiva: se por qualquer razão `tick >= master_semaphore->CurrentTick()` (nunca deve ocorrer após `WaitListCut`; se ocorrer, conta erro de saúde/log e retorna `false`), a frente cai imediatamente no fallback exato com `split.Drain()`.

  3. **Escritas da CPU e caches sem dreno na frente (`LW-2-B1` item 3 e `CL-B2`):**
     - **A frente NUNCA chama `InvalidateGPUCache()`, `RegisterGpuWrittenListPages()` nem toma `buffer_cache.mutex` sem `split.Drain()`!**
     - Como lidamos com páginas novas e escritas da CPU (seguradas ou diretas) sem tocar os caches na frente:
       - **Páginas novas:** se qualquer página da entrada ainda não está inscrita em `list_pages` (1ª vez que a página é lida como command list), ela não tem entrada em `list_page_copies` → a consulta `TryReadFromProducerCopies` retorna `std::nullopt`, e a frente executa o caminho exato existente (`split.Drain()` → `TakeGpuWrittenListSnapshot` / `ReadGpuWrittenList`), que registra a página sob `buffer_cache.mutex` com `E` drenada!
       - **Escritas da CPU sobre páginas já inscritas em `list_pages`:**
         - Pelo protocolo já implementado e aprovado em `15.44`, `15.59` e `15.69` (`RegisterGpuWrittenListPages` em `buffer_cache.h:2472-2478`): toda página registrada como `list_page` **tem seus bits removidos do `held_write_mirror` para sempre** (`held_write_mirror->ListPages(*chunk.device, chunk.size)`).
         - Além disso, toda escrita da CPU que atinge uma `list_page` passa por `OnCPUWrite` (`buffer_cache.h:254`, que chama `NoteCpuOverwriteNotice()`, e `CompleteCpuOverwrite()` / `CompleteGuestCpuWrite` em `core/memory.cpp` após o store, `15.69`) ou por `CachedWriteMemory`/`WriteMemory` (`NoteCpuWriteApplied` → `NoteCpuOverwrite()`).
         - Em ambos os pontos (`OnCPUWrite`, `NoteCpuWriteApplied` e `WriteMemory`), quando a faixa cruza uma `list_page`, além de incrementar `SessionCpuOverwriteGeneration()`, invalidamos a cópia do produtor daquela página em `list_page_copies` (`entry.cpu_overwritten = true` ou `++entry.writes` sob `list_copy_mutex`, e em `CompleteGuestCpuWrite` o incremento de `CpuOverwriteGeneration()` já acontece após o store).
         - Cada cópia de produtor em `list_page_copies` guarda a `u64 cpu_generation` (`CpuOverwriteGeneration()`) lida quando a cópia foi registrada. Se a CPU escreveu na página desde então (`CpuOverwriteGeneration() != copy_cpu_generation` ou `entry.cpu_overwritten` ou aviso segurado pendente), `TryReadFromProducerCopies` recusa o caminho sem dreno e **cai no caminho exato com `split.Drain()` + `InvalidateGPUCache()`**!
         - Resultado: no caso comum (99,9% dos cortes no Ocarina e no Bananza, onde a GPU escreve os comandos na página de lista e a CPU não reescreve a mesma página no mesmo quadro), a frente **não tem nenhum aviso segurado da CPU para aplicar naquela página** e compõe 100% da cópia do produtor + `submitted_bytes` (usando um snapshot da proveniência `gpu_written_words` da página salvo em `list_page_copies[page].gpu_words_bitset` sob `list_copy_mutex`). Se a CPU tocou na página, cai com segurança total no `split.Drain()` exato!

  4. **Posição do produtor (`CL-B3`), múltiplos buffers por página, não-coerência (`CL-B4`) e tempo de vida do staging (`LW-2-B1` item 4):**
     - **Qual contador do `E` diz "gravou até o produtor" (`CL-B3`):**
       - Pela regra já estabelecida e aprovada em `15.13` passo 1 e `15.59` (`LW-1`), todo produtor que alimenta um fetch de command list está ordenado antes da entrada por uma espera de nível de host (o bit `sync` da entrada = `NoteListCut()`, que grava `cut_target = write_position`, ou um acquire que chama `NoteQueuedRelease(position)` atualizando `cut_target` em `gpu_split.h:212`).
       - Antes mesmo de entrar em `ProcessGpuWrittenEntry`, `DmaPusher::Step` **já chama `split.WaitListCut()`** (`gpu_split.h:284`), que bloqueia a frente até `consumed >= cut_target` (com `memory_order_acquire` pareado com o `StoreConsumed` `seq_cst` de `E` após executar cada entrada do anel)!
       - Além disso, para cobrir qualquer produtor enviado *depois* do último `cut_target` (ex.: quando o jogo usa `WaitForIdle` ou semáforo sem bit `sync` na entrada), `GpuSplit` já mantém `last_compute_entry` (`gpu_split.h:440`); estendemos para `u64 last_list_producer_position` em `GpuSplit` (atualizado na frente ao enviar `KeplerCompute` ou `MaxwellDMA::Launch`). Antes de consultar `list_page_copies`, a frente chama **`split.WaitUntil(split.LastListProducerPosition(), BackStats::DrainGpuWrittenList)`** (`gpu_split.h:260` — método que **já existe** no código!).
       - Assim que `WaitUntil` retorna, `E` já executou todos os dispatches e DMAs enviados até ali, já gravou `RecordListedPageCopies()` e já chamou `scheduler.Flush()`.
       - No `GpuSplit::Stop(bool session_end)` (`gpu_split.cpp:175`), `E` já foi `join()`ed; limpamos `list_page_copies` e devolvemos os stagings ao pool antes de reiniciar ou encerrar a sessão (`CL-B3`).
     - **Página que atravessa mais de um buffer no `BufferCache`:**
       - Em `RecordListedPageCopies()`, para cada página `page_addr` (`4096 B`) em `pending_list_page_copies`:
         - Aloca um único `StagingBufferRef staging = runtime.DownloadStagingBuffer(4096, true);`.
         - Percorre `ForEachBufferInRange(page_addr, 4096, [&](BufferId, Buffer& buffer) { ... })`: para cada buffer que cobre um sub-intervalo `[begin, end)` da página (`begin = max(page_addr, buffer.CpuAddr())`, `end = min(page_addr + 4096, buffer.CpuAddr() + buffer.SizeBytes())`), grava `runtime.CopyBuffer(staging.buffer, buffer, copy_piece, true)` no offset `staging.offset + (begin - page_addr)` e marca os bits correspondentes em `covered_words` (`std::bitset<1024>`).
         - Só publica a cópia como completa se todos os `gpu_written_words` da página naquele momento estão cobertos por `covered_words` (caso contrário, marca `complete = false` e a frente cai no dreno exato).
     - **Invalidação de staging não-coerente (`CL-B4`):**
       - `StagingBufferRef` já carrega `VideoCommon::InvalidateDescriptor<VkDeviceMemory> invalidate` imutável (`vk_staging_buffer_pool.h:34-36`), e `StagingBufferPool::Invalidate(const StagingBufferRef& ref)` (`:58-59`) é **thread-safe por construção** ("touches no pool or allocator state... Coherent: nothing; not coherent: `vkInvalidateMappedMemoryRanges` on the descriptor's range").
       - Na frente, após `WaitSubmittedListCopyTick(entry.copy_tick)` concluir e sob `list_copy_mutex` (ou copiando para o `ListSnapshot` sob `list_copy_mutex` após o wait), a frente chama `runtime.InvalidateStaging(entry.staging)` antes de ler `entry.staging.mapped_span`! Isso cumpre 100% do contrato `7.7` / `CL-B4` sem tocar no `StagingBufferPool`.
     - **Vida e liberação do `StagingBufferRef` adiado (`deferred = true`):**
       - Quem aloca e quem libera é **exclusivamente `E`**, sob `buffer_cache.mutex`:
         - Quando `E` substitui `entry.staging` por uma cópia mais nova em `RecordListedPageCopies()` (ou invalida em `Clear`/`DeleteBuffer`), `E` move o `{old_tick, old_staging}` para `retired_list_copies` (`std::vector<std::pair<u64, StagingBufferRef>>` em `BufferCache`).
         - Como a frente lê `entry.staging.mapped_span` segurando `list_copy_mutex` (apenas um `memcpy` de ≤ 4 KiB para o `ListSnapshot` da frente *depois* que `WaitSubmittedListCopyTick` já terminou fora do lock), e `E` também toma `list_copy_mutex` ao substituir `entry.staging`, **nenhum leitor da frente pode estar lendo um `old_staging` que foi movido para `retired_list_copies`**!
         - Em `RecordListedPageCopies()` e em `BufferCache::TickFrame()` (`buffer_cache.h:188`), `E` varre `retired_list_copies` e, para cada entrada com `runtime.IsFree(retired.first)` (que usa `capped_ticks` se `render_thread=on`), chama `runtime.FreeDeferredStagingBuffer(retired.second)` e remove do vetor. No destrutor / `Clear`, libera todas.

- **Fluxo resumido na frente (`DmaPusher::ProcessGpuWrittenEntry` em `dma_pusher.cpp:470-560`):**
  1. Se o `list_snapshot` da frente já serve a entrada (`SnapshotReason::Use` da mesma época e `CpuOverwriteGeneration()`), compõe direto dele sem tocar em nada (0 ns de espera, como hoje em `LW-1c`).
  2. Quando o `list_snapshot` precisa ser renovado (ou em `ReadGpuWrittenList` por entrada):
     - Antes de chamar `split.Drain()`, a frente chama `split.WaitUntil(split.LastListProducerPosition(), BackStats::DrainGpuWrittenList)` e tenta `rasterizer->TryTakeGpuWrittenListSnapshotFromCopies(chunks, split.ListCutEpoch(), list_snapshot)` (ou `TryReadGpuWrittenListFromCopies`):
       - Verifica sob `list_copy_mutex` se todas as páginas com bits GPU-written conhecidas (para snapshot) ou da entrada (para entry) estão em `list_page_copies`, têm `complete && !draw_dirty && copy_writes == writes && cpu_generation == CpuOverwriteGeneration()`.
       - Coleta os `copy_tick` distintos que ainda não estão livres (`!master_semaphore.IsFree(tick)`), solta `list_copy_mutex`, chama `WaitSubmittedListCopyTick(tick)` para cada um (tipicamente 1 tick por corte!).
       - Re-adquire `list_copy_mutex`, reconfere que as entradas e `CpuOverwriteGeneration()` não mudaram durante a espera, chama `InvalidateStaging(entry.staging)` para cada página e constrói o `ListSnapshot` copiando apenas as faixas de `entry.gpu_words` de `entry.staging.mapped_span`!
     - Se qualquer página não estiver pronta em `list_page_copies` (1ª vez da página, escrita por draw, ou escrita pela CPU), retorna `false` e executa o caminho exato com `split.Drain()` logo abaixo, sem nenhuma perda de exatidão.
  3. **Verificação (`gpu_list_reads=verify`):** após compor pelo caminho rápido (`TryTakeGpuWrittenListSnapshotFromCopies`), executa também o caminho com `split.Drain()` + `DownloadMemory` e compara palavra por palavra (qualquer diferença incrementa `verify_mismatches` e loga erro com `LogBudget`; deve ser `0`).
- **Testes + mutantes (`gpu-written-lists-harness`):**
  - Produtor `DispatchCompute`/`DMACopy` gravando cópia de página `listed` (incluindo página que cruza 2 buffers) e submetendo `copy_tick`; frente compondo sem `Drain` e sem `Finish`, chamando `InvalidateStaging` no ramo não-coerente.
  - Escrita por draw (`collect_list_copies == false`) marcando `draw_dirty` → frente caindo no `Drain` exato e limpando `draw_dirty`.
  - Escrita da CPU (`OnCPUWrite` / `CompleteCpuOverwrite` / `CachedWriteMemory`) mudando `CpuOverwriteGeneration()` → frente recusando a cópia do produtor e caindo no `Drain` exato.
  - Aposentadoria de `StagingBufferRef` em `retired_list_copies` só liberando quando `IsFree(old_tick)` é verdadeiro.
  - Mutantes cobrindo cada uma das 4 condições (`draw_dirty`, `WaitSubmittedListCopyTick`, `InvalidateStaging`, `CpuOverwriteGeneration`, `IsFree` antes de `FreeDeferredStagingBuffer`).


<!-- moved from docs/draw-path-plan.md -->

### 32.43 Parecer do delta `32.42` (`LW-2`) sobre `1a103734` (revisor, 2026-11-20)

**Veredito:** aprovado; o `LW-2` (passo a) vai ao codador depois do lote de 4. [B] abertos: nenhum.

- **LW2-B1 fechado:** os escritores listados conferem no código: `WriteMemory` (`buffer_cache.h:202`), o inline de
  `CachedWriteMemory` (:244), `DMACopy` (:342; o destino inteiro é o certo, porque `CopyBuffer` sobrescreve tudo),
  `DMAClear` (:418), `DiscardWrite` (:474), `UploadMemory` (:2877) e `InlineMemoryImplementation` (:3016, único
  chamador de `RunInlineMemory`). A junção de buffers (`ClearBuffer` do buffer novo, :2711, e as cópias da junção) não
  muda conteúdo e cai em `DeleteBuffer` → `stale`, o que é conservador.
- **LW2-B2 fechado pela saída (a):** com o `Drain` mantido, todo escritor já rodou, e a troca é só de `DownloadMemory`
  + `Finish` pela cópia + espera do tick. A guarda `tick < CurrentTick()` vale porque o `Flush` do produtor roda no E
  antes de o dreno voltar.
- **LW2-D1/D2:** aceitos como escritos.

**[D]**
- **LW2-D3 (`verify`):** o `verify` do corte (`dma_pusher.cpp`, `snapshot_composed = verify`) compõe a foto e confere
  contra `ReadGpuWrittenList`. Com `allow_producer_copies = false` nesse ramo, a foto (por cópias) é que fica provada
  contra o download exato. O relato diz isso com a contagem dos dois lados.
- **LW2-D4 (espera com trava):** a espera do tick roda dentro de `SnapshotGpuWrittenLists`, com `buffer_cache.mutex`
  segurado, como o `Finish` de hoje. Com E drenado e R parado não há quem disputar, mas conta em `e_wait_holding_lock` ou
  na linha de esperas; o relato separa isso.
- **LW2-D5 (taxa de acerto):** o `Invalidate` por `UploadMemory`/`WriteMemory` é conservador: só um produtor novo limpa
  o `stale`. Separe `copy_fallbacks_stale` pelo `MutationKind`, para ver se upload de CPU derruba o acerto no Ocarina.

**Rodou:** leitura de 32.42 e do código citado (`1a103734`). **Não rodou:** nada além disso.


<!-- moved from docs/draw-path-plan.md -->

### 32.50 Parecer do desenho do Lote 4 (`L4-0`, `L4-1`) sobre `81a5bcf` (revisor, 2026-11-21)

**Veredito:** bloqueado por 1 [B] (de texto, uma linha do desenho). [B] abertos: `L4-B1`. O núcleo de `L4-1` (limite
superior com superconjunto de regiões) é sólido; `L4-0` confere com ressalvas de leitura. O pedido em `inbox/coder.md`
fica travado até o fechamento de `L4-B1` e um delta curto.

- **[B] L4-B1:** o mutante "tirar o `Refresh` quando em dia" não tem teste que o derrube. A decisão (`CaughtUp()` →
  `Refresh(SamplesPressure())` antes de cada `TryReserve*`) mora em `vk_rasterizer.cpp`, que nenhum harness compila
  (`frame-stats-harness` só inclui `render_view.h` e `sample_segments.h`), e o teste diferencial fala com o
  `SamplesPostBudget` já refrescado. Sem a linha, os testes passam igual: é a leitura do ledger a partir do E, a parte
  nova e arriscada, ficando sem cobertura (`AGENTS.md` 5.3, `roles/reviewer.md` 2). Fecha quando: a decisão vira uma
  chamada de `SamplesPostBudget` (por exemplo `RefreshIfCaughtUp(bool caught_up, Fn&& pressure)`, ou um `Reserve*` que
  recebe `caught_up` e a fonte de `SamplesPressure`), o rasterizer só repassa `render_thread->CaughtUp()`, e um caso do
  harness com o R "em dia" (o ledger mudou por fora do orçamento, como num `NotifyWFI` do E) falha quando a chamada é
  tirada ou quando o `caught_up` vira sempre `false`.

**Premissas conferidas (verificado, com `arquivo:linha`)**
- **Todo selo do R está coberto?** Sim, e no máximo um por operação. `Prepare` sela só com `Slices()==MaxSlices`
  (`sample_segments.h:Prepare`); `PrepareReport` só com `ReportsFull() || TailCrosses()`; `ResetTail` só com
  `Slices()>=MaxSlices` e tail com report; o caminho de banco de `PrepareCounter` (`vk_query_cache.cpp:250-258`) só com
  `bank_slots` esgotado, que o orçamento já recusa. `Presync` e `NotifyWFI` rodam no E, depois de `CatchUpRender` em todos
  os sítios (`vk_rasterizer.cpp:3368-3418`, `3586`). Os limites `slices0 + steps` e `reports0 + reports` só crescem, e
  um selo real só os zera, logo o limite continua ≥ o real. `steps` conta 1 por draw, clear e reset mesmo quando o
  contador já está ativo (`StartCounter` retorna): excesso, não falta.
- **O anel nunca enche no R:** exige `packets > Margin` e cobra 1 só quando pode selar; o livre real fica ≥ `packets`
  do orçamento (só retiradas o aumentam), então depois de qualquer operação sobra ≥ 1. Isso também mantém a invariante
  7.5-B7 (tail com report ⇒ vaga para o selo do `Presync`), que antes vinha de cada report cobrar um pacote. O desenho
  não diz isso: está em **L4-D2**.
- **Leitura do ledger a partir do E com `CaughtUp()`:** segura. `played` é gravado com `seq_cst` depois do pacote
  (`render_thread.h:548`), inclusive de `MaybeSubmitAfterPlay` (que roda dentro do pacote); `Lend` é síncrono; a thread
  de fence só mexe em atômicos (`Retire` lê flags) e em estado de banco que o `CatchUpRender` já lê.
- **`TryPostDraw`, `:1598` e `:1775`:** os dois sítios do anel de pacotes existem e usam o mesmo `WaitPlayedSlept`.

**[D]**
- **L4-D1 (R passa a selar em draw, clear e reset):** antes só o report selava no R (B3/B4' proibiam o resto). `Checkpoint`
  escreve `pending_sync` e `pending_flush` sem trava (`vk_query_cache.cpp:504-505`), lidos pelo E em `HasPendingSync`,
  `HasUnsyncedQueries`, `SyncWrites` e `PushUnsyncedQueries`. Hoje cada leitor vem depois de um alcance, mas a
  segurança é só essa; o desenho não a declara. Alternativa: contar os selos do R por causa (`draw`, `report`,
  `reset`) na linha de amostras, para o Windows ver quantos o lote passou a permitir, e escrever a dependência no
  doc. O alarme `samples drains in a posted packet` não vê selo, só dreno.
- **L4-D2 (invariante 7.5-B7):** escrever em 32.49 a prova da seção acima e acrescentar ao teste diferencial a
  propriedade "depois de cada operação aceita, `InFlight() < MaxPackets`" (equivale a `Presync` não lançar).
- **L4-D3 (o teste pode ser vazio):** a propriedade "não drenou" passa com um orçamento que recusa tudo, e os mutantes
  só morrem se a sequência chegar a gastar o anel. Pedir: anel inicial com 2 a 6 vagas livres, sequências longas,
  alguns tails iniciais com 60+ regiões e outros em 256 passos ou 257 reports, e uma asserção de aceitação mínima
  (com folga e sem cruzamento, o orçamento aceita a sequência inteira).
- **L4-D4 (a porta `valid` some):** `valid=false` é o portão do começo e do bind de canal (`render_view.h:1033-1037`;
  `Invalidate()` não tem chamador hoje). Com o `Refresh` dentro do `TryReserve*`, o primeiro post antes de qualquer
  alcance passa a ser aceito (`Posted()==0` ⇒ `CaughtUp()`). Recomendo refrescar por aqui só quando `valid` já for
  verdadeiro; o primeiro refresh continua sendo o de `CatchUpRender`.
- **L4-D5 (cópia das regiões):** `SamplesPressure` com `std::array` de 257 regiões custa ~4 KB por `Refresh`, e o
  `Refresh` agora vem por operação com o R em dia. Copiar só `min(n, 64)` e um `overflow` (o desenho já diz que, acima
  de 64, todo report cobra). `Ledger` precisa de um acessor das regiões do tail (hoje só `TailReports()`).
- **L4-D6 (`Pressure()` não retira):** o `InFlight()` conta pacotes já retiráveis até o próximo `Retire`, que só roda
  dentro de `Prepare*`/`Presync`. Com o R parado, o E poderia chamar `Retire()` antes de ler (já o faz no `Presync`) e
  devolver vagas ao orçamento; sem isso, o caso "superconjunto > 64" recusa antes do necessário.
- **L4-D7 (`setup` não passa a medir "só o setup"):** o primeiro `Mark` depois da entrada de `TryPostDraw` é o `Setup` em
  `vk_graphics_pipeline.cpp:1420`, e antes dele rodam a espera de vaga (`:1598`), o `CatchUp(DescriptorRoom)`
  (`:1635`), `CurrentGraphicsPipeline`, `CaptureHandles` e a trava do buffer cache. O `last = Stamp()` tira só o tempo
  entre draws. O `prepare draw` também continua errado: `PrepareDraw` soma `last - prepare_start` (`:1073`) e o
  `TryPostDraw` não. Dizer isso no doc e, se o Windows precisar do `setup` limpo, um `Mark` antes da metade do E.
- **L4-D8 (`E waited for R` não fecha com `Park`):** faltam sítios com o mesmo `WaitPlayed`: `:1598` (vaga do draw; o
  desenho só cita `BeginPostedPacket`), `ProgressCap` (`:1396`) e `GuardStreamWrite` (`:1483`, `:1489`). O `lend` mede
  também o corpo emprestado do R, que é trabalho dele, não ocioso; rotular como "parked for lent body". Pedir um total
  ao lado dos sítios, para conferir contra o `Park` do perfil (~15% do E).
- **L4-D9 (decisão do planejador, circuit breaker):** `plan.md` 4 diz que corte de <3 ms/quadro não se inicia, e o
  teto de `L4-1` no próprio 32.49 é 0,8–1,2 ms. Desde o Lote 1 cada lote cortou trabalho e o quadro não andou
  (32.48). `L4-0` é diagnóstico e barato; recomendo mandar `L4-0` primeiro ao Windows e liberar `L4-1` só se
  `E waited for R` por site (`query`, `reset`) passar de ~1 ms/quadro. Se o planejador quiser os dois juntos, que
  registre a exceção a `plan.md` 4.

**Fora do diff:** nada.

**Rodou:** só leitura de 32.48, 32.49 e dos símbolos listados em `inbox/reviewer.md`. **Não rodou:** harness, mutantes,
`msvc-check` (não há código); as premissas de segurança de `L4-1` não foram exercidas, só lidas.


<!-- moved from docs/draw-path-plan.md -->

### 32.45 Parecer do diff do Lote 3 e do núcleo de `LW-2` (`48ad1f1..b53bc46`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows (Base+`pin` e combo, critério de 32.36) com o lote de 4;
o núcleo do LW-2 espera a integração.

- **`8bc18b2` (BC-U1-R):** fiel. Só o padrão (`policy_registry.h`, `kEntries` 1 → 0), descrição, teste e mutante; o
  `verify` antigo (`ref.mapped`) ficou intacto.
- **`e066978` (PD2-E5-G1):** fiel e equivalente ao caminho antigo. No caminho de uma página: uma tradução, a mesma ordem
  (acerto antes do `GuardStable`), página sem mapa não carimba e conta `run_ahead` como antes. `NeedShaderPageCheck` usa
  a mesma invariante de `AccelerateInlineToMemory` (`AllQuiet && !HasPendingRemovals`).
- **`2791d66` (PD2-E5-I2):** fiel. Além de `RasterizerVulkan::InvalidateGPUCache`, também chegam a `OnCachedWrites` o
  `InvalidateGPUCache` adiado pelo split (`gpu_thread.cpp:92`, no E) e o da `fence_manager.h:163`. Os dois, que antes
  não alcançavam o R sob `render_thread=on` (`CatchUpRenderUnlessGuarded`), agora alcançam: é uma correção a mais. Se
  vier de outra thread, `CatchUpRender` se protege sozinho (`OnLender`/`OnFront`, `vk_rasterizer.cpp:1290-1301`).
- **`c67ef78` (BC-S1):** fiel ao 32.44: 288 slots com `static_assert`, guarda `slot >= N`, `Forget` quando
  `sync_rest_size != 0`, protocolo comum `SynchronizeMemoized`, e marca/uso nativos intactos.
- **`b53bc46` (núcleo LW-2):** correto e conservador. Qualquer mutação depois do último produtor dá
  `copy_writes != writes` e cai no exato, mesmo se a cópia a tivesse coberto. `RecordCopy` só limpa `stale` com um
  produtor, e a cópia de página inteira inclui o que um draw escreveu antes. A cópia pendente sem `RecordCopy` responde
  `FallbackNew`. `TickSubmitted` usa `<`.

**[D]**
- **LW3-D1 (contadores do BC-S1):** `SynchronizeMemoized` soma os acertos de storage nos contadores da geometria
  (`counters.sync_hits`). Sem separar, o Windows não vê quanto o BC-S1 rende. Separe por memo.
- **LW3-D2 (doc da chave):** `geometry_bind_memo` agora governa também o storage. A linha de `env-switches.md` e a
  descrição em `policy_registry.h` não dizem isso (AGENTS.md 4: o doc muda no commit que lê a chave).
- **LW3-D3 (staging no fim):** o comentário de `Table::Clear` diz "ou no destrutor", mas o `Table` não devolve staging
  ao pool. A integração precisa liberar o que sobrar em `retired` no `Clear`/destrutor do `BufferCache`
  (`FreeDeferredStagingBuffer`).
- **LW3-D4 (`cache_hooks.cpp`):** o harness dos ganchos de escrita da CPU não compila (relato em 836). O conserto vem
  antes do diff da integração do LW-2, que mexe nesses ganchos.
- **Forma:** o assunto de `8bc18b2` saiu com 190 caracteres (faltou a linha em branco). Sem force-push; registrado.

**Rodou:** leitura dos 5 diffs e do código ao redor (`b53bc46`). **Não rodou:** `gpu-written-lists-harness` (sem Catch2
nesta VM; relato do codador: 70 casos, 17 mutantes `lpc-*` mortos), `frame-stats-harness` (relato: 448 casos),
`msvc-check`; compilação MSVC de `vk_rasterizer.cpp` e dos templates do `buffer_cache.h`; Windows.

### 32.46 Relato: `LW-2` passo (a) integrado, `LW3-D1`–`D4` e conserto do `back-stats-harness` (codador, 2026-11-20; `7ab233a0..HEAD`)

```text
Item: LW3-D4, LW3-D1/D2, conserto de BC-U1-R no back-stats-harness, LW-2 passo (a) integração. Commits: `7ab233a0..HEAD` (4 commits). Relato: `draw-path-plan.md` 32.46.
Harnesses: gpu-written-lists: 70 puros + 16 [gpu-written-hooks], -O2 e ASan+UBSan, ordem declarada e aleatória; back-stats: 37 casos; frame-stats: 448 (-O2, TSan; ASan com o flake de ring_publish.cpp:181); policy: todos.
Mutações: list-piece-not-clipped derrubada; à mão, desfeitas: os dois NoteListPageBufferMutation(Cpu) fora (hooks: 1 caso cai), troca de dois contadores da linha (back-stats: 1 caso cai); memo 16/16.
msvc-check: 5 arquivos (vk_buffer_cache_base.cpp, gl_buffer_cache_base.cpp, vk_rasterizer.cpp, vk_buffer_cache.cpp, buffer_cache.h): 5 checked, 0 findings; um erro plantado em RecordListedPageCopies aparece nas duas instâncias (o check compila o template).
Não compilou na nuvem: nenhum arquivo (com libx11-dev e libavcodec-dev instalados); nada rodou o Vulkan.
Só o Windows confirma: gpu_list_reads=verify com 0 diferenças; quanto do Finish() virou espera de tick; acerto por MutationKind (windows-pending.md).
Custo esperado: compute e DMA: uma passada pela tabela por escrita em página de lista, uma cópia de 4 KiB e um Flush por produtor que copiou; foto: um bitset de palavras por página de lista.
Lacunas locais decididas: DiscardWrite conta como Draw (sem tipo próprio); páginas sem palavra da GPU ficam fora da foto e são baixadas como antes.
Parei por: fim da entrega.
```

- Desvio: `ReadGpuWrittenList` (por entrada) segue exato, sem `allow_producer_copies`. Assim o ramo de referência do
  `verify` (`LW2-D3`) é o download, sem mudar a interface do rasterizador; só a foto do corte lê as cópias.
- Desvio: sem política para desligar as cópias (o desenho não tem uma). O A/B no Windows só compara contra uma árvore
  anterior; se o planejador quiser `off` selecionável, pede chave.
- Surpresa: o `back-stats-harness` falhava desde `8bc18b28` (a linha `Uniform stream reuse` saiu do relatório padrão);
  consertado em commit próprio.
- O `tick` da cópia é lido depois de gravar todas as cópias do produtor, não antes: o `Flush` seguinte fecha esse chunk.
- Escrevi na caixa do codador em rodadas anteriores (`917b136c`, `790574df`); pelo `inbox/README.md` isso é do
  planejador. Nesta entrega a caixa ficou como estava.

### 32.47 Parecer do diff da integração de `LW-2` (a) e das deixas `LW3-D1`–`D4` (`1a4ca12..a9bcbbd`) (revisor, 2026-11-20)

**Veredito:** aprovado. [B] abertos: nenhum. Vai ao Windows com `gpu_list_reads=verify` primeiro (critério `LW2-D2`).

- **`a9bcbbd` (integração):** fiel a 32.42–32.45.
  - **Escritores:** o ponto único `NoteListPageBufferMutation` está em `WriteMemory`, `NoteCpuWriteApplied`, `DMACopy`
    (o destino inteiro), `DMAClear`, `DiscardWrite`, `MarkWrittenBuffer`, `UploadMemory`, `InlineMemoryImplementation` e
    `DeleteBuffer`. Produtor só entre `Begin`/`EndListCopyProducer`, no compute e no DMA.
  - **`Flush` fora da trava:** no `DispatchCompute`, o `SCOPE_EXIT` que dá o `Flush` vem antes do `scoped_lock`, então
    roda depois que as travas se soltam. As cópias são gravadas no `SCOPE_EXIT` de dentro, ainda com a trava. No DMA, o
    `Flush` fica fora do bloco.
  - **Foto:** só as faixas escritas pela GPU passam por `read` (`gpu_written_list.h:252-268`), então as palavras da CPU
    continuam vindo da memória do jogo. Página servida não é baixada (o `gpu_modified` fica, e o flush reativo continua
    exato). O tick é esperado só pelo semáforo, com a guarda `TickSubmitted`, e o staging é invalidado antes da leitura.
  - **Staging (LW3-D3):** `TickFrame` libera com `IsFree`, o destrutor libera tudo, e a cópia recusada volta ao pool
    com o tick atual.
  - **Desvios de 32.46:** aceitos. A leitura por entrada (`ReadGpuWrittenList`) segue exata e é a referência do
    `verify`. O LW-2 é exato, então não pede chave (AGENTS.md 4); o A/B é contra a árvore anterior.
- **`790574d` (LW3-D1/D2), `d46b9d7` (LW3-D4), `c14562a`:** conferem. O storage tem contadores próprios na linha
  `Geometry bind memo`, a chave está documentada nos dois lugares, o `cache_hooks.cpp` voltou a compilar (16 casos) e o
  caso da linha `Uniform stream reuse` foi acertado ao padrão `off`.

**[D]**
- **LW4-D1 (escritor que sobra, teórico):** `SyncValues` do query cache (`vk_query_cache.cpp:1652-1660`) pega buffers
  do cache com `DoNothing` e copia valores de query para eles, sem passar pelo ponto único. Uma query escrita sobre uma
  palavra de lista que a GPU escreveu deixaria a cópia velha, enquanto o download exato vê o valor. Não há caso em jogo
  (resíduo declarado, AGENTS.md 4): fecha com uma chamada pública (`Upload`) dentro do `BufferOperations`, ou fica
  escrito no doc da área.
- **LW4-D2 (custo da foto):** `ServeListPagesFromCopies` percorre a cada corte todas as páginas de lista e a
  proveniência delas, com a trava. Medir junto com `copy_wait_ticks`.
- **LW4-D3:** o `verify_mismatches` da geometria e do storage continua somado. Basta, porque o alvo é 0; se divergir, o
  log não diz de qual dos dois veio.

**Rodou:** leitura dos 4 diffs e do código ao redor (`a9bcbbd`). **Não rodou:** harnesses (sem Catch2 nesta VM;
relato: 70 + 16 casos, 37 do `back-stats`, 448 do `frame-stats`), `msvc-check` (relato: 5 arquivos, 0 achados); MSVC
e Vulkan; Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.44 Fechamento de `BC-S1` (288 slots) e despacho de `LW-2` (passo a) ao codador (planejador, 2026-11-20; sobre `2791d66`)

- **Desbloqueio de `BC-S1` (parada do codador sobre tamanho de `storage_sync_memo` e `Clear`):**
  - **Tamanho exato sem colisão (`AGENTS.md` 5.1):** em `src/video_core/buffer_cache/geometry_binding_memo.h`, definir `NumGraphicsStorageStages = 5`, `GraphicsStorageSlotsPerStage = 32`, `ComputeStorageSlots = 128`, `ComputeStorageSlotBase = 160` e **`NumStorageSlots = 288`** (`5 * 32 + 128`, ~11,8 KiB, cobrindo 100% dos estágios gráficos e 100% do compute sem corte); adicionar `static_assert`s em `src/video_core/buffer_cache/buffer_cache_base.h` ligando as 3 constantes a `NUM_STAGES`, `NUM_STORAGE_BUFFERS` (`:76`) e `NUM_COMPUTE_STORAGE_BUFFERS` (`:80`), mais guarda `if (slot >= N)` em `SyncMemo<N>::Clean`/`Store`/`Forget`.
  - **Chamadores e assinatura:** `SynchronizeAndMarkStorageBinding(size_t storage_slot, Buffer& buffer, const Binding& binding, bool is_written, bool needs_sync)` (`buffer_cache_base.h`, `buffer_cache.h:2778`); em `BindHostGraphicsStorageBuffers` (`:1785`) passar `stage * NUM_STORAGE_BUFFERS + index`; em `BindHostComputeStorageBuffers` (`:1937`) passar `VideoCommon::GeometryBindingMemo::ComputeStorageSlotBase + index`.
  - **Sem `Clear()` extra:** confirmado no código que `geometry_sync_memo` usa apenas `Clean`/`Store`/`Forget` (invalidado por `binding_epoch` e `dirty_sum` na `SyncKey`); `storage_sync_memo` segue o mesmo modelo, sem chamadas a `Clear()`.
- **Despacho de `LW-2` (passo a, aprovado em `32.43` com 0 `[B]` e 3 `[D]` decididos):**
  - **`LW2-D3` (aceita):** no relato e na linha de `verify`, registrar as contagens de ambos os lados (composição via cópias do produtor vs. download exato `allow_producer_copies = false`).
  - **`LW2-D4` (aceita):** separar no relato/estatística a espera de `WaitSubmittedListCopyTick` sob `buffer_cache.mutex` (com `E` drenado e `R` parada) dos demais waits/alarmes.
  - **`LW2-D5` (aceita):** quebrar `copy_fallbacks_stale` por `MutationKind` (draw, inline, clear, upload, cpu, delete) para medir no Ocarina se `UploadMemory`/`WriteMemory` derruba o acerto.


<!-- moved from docs/draw-path-plan.md -->

### 32.42 Delta do desenho próprio de `LW-2`: fechamento de `LW2-B1`, `LW2-B2`, `LW2-D1` e `LW2-D2` (planejador, 2026-11-20; sobre `7e0e5d8e`; para revisão em `docs/inbox/reviewer.md`)

Delta estrito sobre `32.40` parte 2 após o parecer `32.41` (que fechou `LW-2-B1` itens 1–4). Fecha os dois `[B]` abertos e incorpora as duas `[D]`, sem alterar o Lote 3 em `docs/inbox/coder.md`.

- **Fecha `LW2-B1` (ponto único de mutação de conteúdo de buffer sobre páginas de lista):**
  - **Núcleo puro testável sem Vulkan:** `src/video_core/buffer_cache/list_page_copies.h` mantém a tabela `page_addr → Entry{writes, copy_writes, copy_tick, covered_words, complete, stale, staging}`, a lista `pending_pages` e `retired` (`std::vector<std::pair<u64, StagingHandle>>`), com operações `NoteMutation(addr, size, MutationKind)`, `RecordCopy(...)`, `CanUseCopy(page, gpu_words)` e `CollectRetireable(is_free)`.
  - **Ponto único em `BufferCache<P>`:** `NoteListPageBufferMutation(DAddr device_addr, u64 size, ListPageMutationKind kind)`, com saída rápida `if (!gpu_written_lists || !gpu_written_registry.MeetsListPages(device_addr, size)) return;` (bitset por página, sem lock nem alocação fora de páginas de lista).
  - **Cobertura completa de todos os caminhos que alteram conteúdo de buffer (verificado em `src/video_core/buffer_cache/buffer_cache.h`):**
    1. **`ProducerCopy`** (sobe `writes` e enfileira a página em `pending_pages` para `RecordListedPageCopies`): **apenas** em `MarkWrittenBuffer` (`buffer_cache.h:2387`) durante `RasterizerVulkan::DispatchCompute` (`vk_rasterizer.cpp:2535`, com `R` já parada por `CatchUpRender(DispatchCompute)` na linha `:2536`) e em `DMACopy` (`buffer_cache.h:342`) sobre **toda a faixa destino `(*cpu_dest_address, amount)`** (não apenas `tmp_intervals`, pois `CopyBuffer` `:401` sobrescreve o destino inteiro mesmo quando a origem é CPU) durante `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:3769`).
    2. **`Invalidate`** (sobe `writes` e marca `stale = true`, recusando qualquer cópia anterior até novo `RecordListedPageCopies`): em **todos** os demais escritores de buffer:
       - `MarkWrittenBuffer` (`buffer_cache.h:2387`) com `collect_list_copies == false` (draws, transform feedback `:1715`, `ObtainCPUBuffer(MarkAsWritten)` `:472`, `DmaBufferImageCopy` download `vk_rasterizer.cpp:3792`);
       - `DMACopy` (`buffer_cache.h:342`) com `collect_list_copies == false`;
       - `DMAClear` (`buffer_cache.h:418`, quando `dest_dirty`);
       - `InlineMemoryImplementation` (`buffer_cache.h:3016`, único chamador de `UploadFlow::RunInlineMemory`, cobrindo `InlineMemory` `:2998` e o caminho inline de `CachedWriteMemory` `:244`);
       - `UploadMemory` (`buffer_cache.h:2877`, para cada `copy` em `copies` sobre `buffer.CpuAddr() + copy.dst_offset, copy.size`, cobrindo `MappedUploadMemory` e `ImmediateUploadMemory`);
       - `ObtainCPUBuffer` com `ObtainBufferOperation::DiscardWrite` (`buffer_cache.h:474`);
       - `WriteMemory` (`buffer_cache.h:202`) / `NoteCpuWriteApplied` (`buffer_cache.h:2429`);
       - `DeleteBuffer` / `Clear` (aposenta stagings pendentes da página e marca `stale = true` / limpa tabela).
  - **Submissão fora do lock (`PD2-E4-B2`):** em `DispatchCompute` e `AccelerateDMA::BufferCopy`, `RecordListedPageCopies()` roda sob `buffer_cache.mutex` (após `FlushStorageWrites()` no compute e após `DMACopy` no DMA) e retorna `bool needs_flush`; **`scheduler.Flush()` roda imediatamente após soltar `buffer_cache.mutex`** (fora de `CacheLockMark`, garantindo `e_wait_holding_lock == 0`).
  - **Backend trait:** condicionado a `if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)` para preservar a instanciação de `BufferCache<P>` no OpenGL.

- **Fecha `LW2-B2` (visibilidade após `cut_target` — saída (a) exata, recomendada em `32.41`):**
  - **Mantém `split.Drain(BackStats::DrainGpuWrittenList)` em `DmaPusher::ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`).** Com `E` drenada e `R` parada (`CatchUpRender(MemoryFlush)` em `vk_rasterizer.cpp:2791,2826`), todo escritor enviado antes da entrada (compute, DMA, draw, inline, clear, upload, CPU) já executou em ordem exata, `RegisterGpuWrittenListPages` + `gpu.InvalidateGPUCache()` rodam exatamente como hoje, não há corrida com `stale` nem relaxamento implícito, e **não se introduz `list_copy_mutex` nem `LastListProducerPosition` neste passo (a)**.
  - **Troca apenas `DownloadMemory` + `runtime.Finish()` dentro de `SnapshotGpuWrittenLists` (`buffer_cache.h:2510`) e `ReadGpuWrittenList` (`buffer_cache.h:2489`, quando `allow_producer_copies == true`):**
    1. Para cada página de lista que intersecta `gpu_modified_ranges`, verifica `list_page_copies.CanUseCopy(page, gpu_words)` (`complete && !stale && copy_writes == writes`) e coleta os `copy_tick` distintos das páginas elegíveis; as demais ficam marcadas para o fallback exato (`DownloadMemory`).
    2. Para cada `copy_tick` coletado, chama `runtime.WaitSubmittedListCopyTick(tick)` (em `vk_buffer_cache.cpp`, ao lado de `Wait`: confere `tick < scheduler.MasterSemaphore().CurrentTick()`, logando erro via `LogBudget` + saúde e retornando `false` para fallback se violar; caso contrário chama `scheduler.MasterSemaphore().Wait(tick)` sob `WaitOriginScope{BufferCache}` — **zero `scheduler.Wait`, zero `scheduler.Flush`, zero `runtime.Finish()`**).
    3. Para cada página servida por cópia, chama `runtime.InvalidateStaging(entry.staging)` (`CL-B4`: `vkInvalidateMappedMemoryRanges` se não-coerente, no-op se coerente) e o lambda `read_bytes` passado a `snapshot.Build` / `GpuWrittenList::Compose` lê diretamente de `entry.staging.mapped_span` **sem chamar `DownloadMemory` e sem alterar `gpu_modified_ranges`** (leituras de CPU futuras via `FlushRegion` continuam exatas). As páginas em fallback usam `DownloadMemory` + `device_memory.ReadBlockUnsafe` como hoje.
    4. **`gpu_list_reads=verify`:** no ramo de conferência (`ReadGpuWrittenList` quando `verify == true`), passa `allow_producer_copies = false`, provando palavra por palavra a composição via cópias do produtor contra o download exato (`DownloadMemory` + `Finish()`).
  - **Passo (b) (espera parcial sem `split.Drain()`):** adiado até (a) ser medida no Windows; só abre se (a) deixar sobra relevante de espera em `E`, como política declarada com regra explícita cobrindo todo escritor após `cut_target`.

- **Decisão das deixas (`LW2-D1`, `LW2-D2`):**
  - **`LW2-D1` (aceita):** adicionar em `BackStats::shared.gpu_lists` (`src/video_core/back_thread_stats.h`) os contadores `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_stale`, `copy_fallbacks_new`, `copy_fallbacks_incomplete` e `copy_wait_ticks`, impressos na linha de `GpuWrittenLists` (só quando `BackStats::Enabled()`).
  - **`LW2-D2` (aceita, critério de pronto no Windows):** no Ocarina (sacada), conferir `gpu_list_reads=verify` com 0 mismatches; medir quanto dos 67–72 ms/s de `Finish()` virou `copy_wait_ms` (`WaitSubmittedListCopyTick`), qual a economia líquida em ms/quadro e a taxa de `copy_flushes/s` (`pages/flush`).

- **Testes + mutantes (`tools/gpu-written-lists-harness`, `src/tests/video_core/gpu_written_list.cpp`):**
  - **Um teste por caminho de mutação (`LW2-B1`)** sobre `list_page_copies.h`: `ProducerCopy` (compute + DMA incluindo página em 2 buffers), `Invalidate` por draw (`MarkWrittenBuffer` fora de compute), `DMAClear`, `InlineMemory`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/CPU e `DeleteBuffer`/`Clear`.
  - Testes de `CanUseCopy` (`complete`, `!stale`, `copy_writes == writes`, cobertura parcial de `gpu_words`), `InvalidateStaging` no ramo não-coerente, guarda `tick >= CurrentTick()`, e aposentadoria em `retired` só quando `IsFree(old_tick)`.
  - Mutantes cobrindo cada caminho e guarda (0 sobreviventes).


<!-- moved from docs/draw-path-plan.md -->

### 32.50 Parecer do desenho do Lote 4 (`L4-0`, `L4-1`) sobre `81a5bcf` (revisor, 2026-11-21; 2ª leitura, substitui a 1ª)

**Veredito:** bloqueado. [B] abertos: `L4-B1`, `L4-B2`, `L4-B3`. O núcleo de `L4-1` (limite superior por superconjunto)
é sólido e **corrige um furo do contrato de `B3`/`B4'`** (ver `L4-D1`), mas o desenho reverte uma invariante fechada em
32.7 sem dizer, e a prova que oferece não vê o que ele muda. `inbox/coder.md` fica travado até o delta.

- **[B] L4-B1:** o mutante "tirar o `Refresh` quando em dia" não tem onde cair. A decisão (`CaughtUp()` →
  `Refresh(SamplesPressure())` antes de cada `TryReserve*`) mora em `vk_rasterizer.cpp`, que nenhum harness compila
  (`frame-stats-harness/run.sh` lista só `src/tests/video_core/*.cpp`), e o teste diferencial fala com o orçamento já
  refrescado. Sem a linha, tudo passa igual — e é a parte nova (`AGENTS.md` 5.3). Fecha quando: a decisão vira chamada
  do `SamplesPostBudget` (`RefreshIfCaughtUp(bool caught_up, Fn&& pressure)`, ou `TryReserve*` recebendo `caught_up` e
  a fonte), o rasterizer só repassa `render_thread->CaughtUp()`, e um caso com o R em dia e o ledger mexido por fora
  (um selo do E, `L4-D1`) falha com a chamada removida e com `caught_up` fixo em `false`.
- **[B] L4-B2 (`L4-0`, afirmação que decide medida):** "Assim o `setup` dos draws postados mede só o setup" é falso. O
  primeiro `Mark` depois da entrada de `TryPostDraw` (`vk_rasterizer.cpp:1551`) é o `Setup` de
  `vk_graphics_pipeline.cpp:1420`, e entre os dois rodam a espera de vaga (`:1595-1600`), o
  `CatchUpRender(DescriptorRoom)` (`:1635`), `CurrentGraphicsPipeline`, `CaptureHandles` e a trava do buffer cache.
  Pior: essas duas esperas passam a ser contadas **duas vezes** — dentro do `setup` e na linha nova por sítio —, então
  somar as linhas do relatório superestima o quadro, e é essa medida que ordena os itens (2)–(4) de 32.48. Fecha
  quando: o desenho troca a afirmação pelo que a mudança faz (o tempo entre draws sai do `setup` e volta para
  `other busy`), declara a dupla contagem como interferência (`AGENTS.md` 5.9) ou põe um `Mark` antes da metade do E,
  e diz que `prepare draw` segue errado (`PrepareDraw` soma `last - prepare_start`, `:1073`; `TryPostDraw` não).
- **[B] L4-B3 (`L4-1` reverte a invariante de `B4'` e a prova não vê):** 32.7 fechou `PD2-E5-B4'` com a invariante
  "`room.slices` nunca chega a 0 em pacote postado, logo `PrepareCounter` nunca sela" e declarou o alarme
  `samples drains in a posted packet` **0 por contrato para todos os pacotes postados**. `L4-1` passa a **permitir o
  selo no R** em draw, clear e reset (`slices0 + steps ≥ MaxSlices` → cobra 1 pacote), sem dizer que substitui aquela
  invariante nem o que o selo no R custa. E o alarme citado como prova está no `Drain` (`vk_query_cache.cpp:555-568`),
  não no `Checkpoint` (`:458`): ele continua 0 com o R selando a cada 256 passos. Evidência do que o selo no R faz:
  `Checkpoint` → `reducer->Run` → `queue.Acquire(scheduler, 3)` e `descriptor_allocator.Commit()` sobre o
  **`ComputePassDescriptorQueue` e o `DescriptorPool` compartilhados** (`vk_compute_pass.cpp:486-522`;
  `UpdateDescriptorQueue` tem um cursor só e o `Acquire` pode esperar o worker e realocar o payload) — a mesma classe
  de objeto por que `PD2-E4-B1` empresta a conversão de índice — e `pending_sync`/`pending_flush` sem trava (`:504`).
  Hoje só o cruzamento de regiões sela no R (`ReportsFull` e `Slices()==MaxSlices` são impossíveis pela margem), então
  é raro; `L4-1` torna rotina. Fecha quando o desenho: (a) diz que substitui a invariante de 32.7 e por quê;
  (b) acrescenta contador de selo dentro de pacote postado por causa (draw/clear/reset/report) no `Checkpoint`, como o
  `playing_packet != 0` do `Drain`, e troca a prova "alarme 0" por ele (esperado > 0); (c) escreve que o selo no R usa
  a fila de descritores de compute compartilhada e por que isso não corre com o E (todo caminho do E que usa essa fila
  passa por `CatchUpRender` antes — conferido, mas não declarado), ou empresta o selo.

**Premissas conferidas (verificado, `arquivo:linha`)**
- **Todo selo real é cobrado, no máximo um por operação:** no R selam só `Prepare` (`sample_segments.h:420-427`,
  `Slices()==MaxSlices`), `PrepareReport` (`:364-378`, `ReportsFull` ou `TailCrosses`), `ResetTail` (`:405-417`, com
  256 passos) e o ramo de banco de `PrepareCounter` (`vk_query_cache.cpp:250-258`), que a folga de `bank_slots` já
  impede. `slices0 + steps` e `reports0 + reports` só crescem e um selo real só os zera; o tail real é subconjunto do
  superconjunto, então todo cruzamento real é visto. `steps` cobra 1 por draw/clear/reset mesmo quando `StartCounter`
  volta sem abrir fatia: excesso, não falta. Largura entra na região (`ReportWidth`), então 4 B vs 8 B no mesmo
  endereço cruza, como no `Ledger`.
- **O anel não enche no R:** com `packets > Margin` em toda operação e cobrança ≥ selos reais, `InFlight()` fica
  ≤ `MaxPackets - 1`, o que também sustenta 7.5-B7 (tail com report ⇒ vaga), hoje garantida por outro caminho (o
  dreno do `WriteCounter`). Isso não está escrito no desenho: `L4-D2`.
- **`Refresh` com `CaughtUp()` é leitura segura:** `played` sai com `seq_cst` depois do pacote
  (`render_thread.h:548`, e o `MaybeSubmitAfterPlay` roda dentro dele), `Lend` é síncrono, e o que a thread de fence
  toca do caminho é atômico (`references`, `bank_base.h:18`; `cpu_done`/`gpu_done`/`published`). `current_slot` e o
  deque de pacotes são do produtor. **Não** é preciso trava nova.

**[D]**
- **L4-D1 (o motivo mais forte do `L4-1` está fora do desenho; resíduo teórico hoje):** o contrato de 32.7 já não se
  sustenta sem o `Refresh` por operação. Um `PrepareCounter` do E (ou de um draw emprestado) sela **duas vezes** numa
  só chamada (`vk_query_cache.cpp:242` no `Prepare` e `:254` no ramo de banco) depois do `Refresh` do alcance, e o
  orçamento fica com `packets` **superestimado em 2**; com `packets == 2` na próxima operação postada, o
  `PrepareCounter` do R acha o anel cheio e **drena** — o alarme dispara. Precisa do anel a 2 de `MaxPackets` (64), e
  não houve caso em jogo: é deixa declarada (`AGENTS.md` 4), não bloqueia. Mas o desenho só cita a superestimação "em
  1" do `NotifyWFI`; escreva as duas e diga que `L4-1` é também correção, não só velocidade (muda `L4-D9`).
- **L4-D2 (invariante 7.5-B7):** escrever em 32.49 a prova acima e acrescentar ao teste a propriedade "depois de cada
  operação aceita, `InFlight() < MaxPackets`" (equivale a `Presync` não lançar, `sample_segments.h:320-327`).
- **L4-D3 (o teste diferencial pode ser vazio):** "se aceitou, o `Ledger` não precisou drenar" passa com um orçamento
  que recusa tudo, e os mutantes só morrem se a sequência chegar a gastar o anel. Pedir: anel inicial com 2 a 6 vagas,
  sequências longas, tails iniciais com 60+ regiões e outros em 256 passos ou 257 reports, e uma asserção de aceitação
  mínima (com folga e sem cruzamento, a sequência inteira passa).
- **L4-D4 (a porta `valid` some):** `valid=false` é o portão do começo e do bind de canal (`render_view.h:1030-1037`;
  `Invalidate()` não tem chamador hoje). Com o `Refresh` dentro do `TryReserve*`, o primeiro post antes de qualquer
  alcance passa a ser aceito (`Posted()==0` ⇒ `CaughtUp()`). Refrescar por ali só com `valid` já verdadeiro.
- **L4-D5 (cópia das regiões e o teto que se contradiz):** o desenho diz "a cópia das regiões, até `MaxReports`" e
  depois "com mais de 64 regiões, todo report gasta 1 pacote". São 257 vs 64: o fechamento tem de dizer um número (64,
  pela segunda frase) e o que acontece acima dele, senão é lacuna de contrato para o codador. Com 64, são ~1 KiB por
  `Refresh`, e o `Refresh` agora vem por operação: copiar `min(n, 64)` mais uma marca de transbordo. O `Ledger`
  precisa de acessor das regiões do tail (hoje só `TailReports()`).
- **L4-D6 (`Pressure()` não retira):** `InFlight()` conta pacotes já retiráveis até o próximo `Retire`, que só roda
  dentro de `Prepare*`/`Presync`. Com o R parado o E pode chamar `Retire()` antes de ler (o `Presync` já faz) e
  devolver vagas; sem isso o caso "superconjunto > 64" recusa antes do necessário.
- **L4-D7 (`E waited for R` não fecha com o `Park` do perfil):** faltam sítios com o mesmo `WaitPlayed`: a vaga do
  draw em `TryPostDraw:1595-1600` (o desenho só cita `BeginPostedPacket`), `ProgressCap` (`:1396`) e
  `GuardStreamWrite` (`:1483`, `:1489`). O `lend` mede também o corpo que o R executa, que é trabalho dele e não
  espera: rotular "parked for lent body". Pedir um total ao lado dos sítios, para conferir contra os ~15% do perfil.
- **L4-D8 (`samples_budget` vazado na recusa):** `TryPostClear`/`TryPostQuery`/`TryPostReset` reservam antes de
  `BeginPostedPacket`, que pode voltar `nullptr` (`vk_rasterizer.cpp:1764-1769`) com a reserva gasta. Preexistente e
  conservador (só perde folga até o próximo `Refresh`), e o `Refresh` por operação o apaga.
- **L4-D9 (ordem; circuit breaker):** `plan.md` 4 não inicia corte abaixo de 3 ms/quadro e o teto do `L4-1` é
  0,8–1,2 ms; desde o Lote 1 cada lote cortou trabalho sem mover o quadro (32.48). Mas `L4-D1` faz do `L4-1`
  correção de contrato, que não compete por essa régua. Recomendo: `L4-0` primeiro ao Windows (diagnóstico, barato),
  `L4-1` em seguida pelo `L4-D1`, e a decisão de ordem é do planejador.

**Fora do diff:** `L4-D1` é defeito preexistente e independente (o contrato de 32.7 é mais forte do que o código
garante). Sem caso em jogo: o planejador abre item e ordena pelo efeito, ou o fecha junto com `L4-1`.

**Rodou:** só leitura — 32.48, 32.49, o registro de 32.7–32.9, `render_view.h`, `sample_segments.h`,
`vk_query_cache.cpp`, `vk_rasterizer.cpp`, `render_thread.h`, `fence_manager.h`, `query_cache.h`, `vk_compute_pass.cpp`,
`vk_update_descriptor.h`, `bank_base.h`. **Não rodou:** harness, mutantes, `msvc-check` (não há código); MSVC, Vulkan,
Windows. A corrida E×R da fila de descritores de compute foi conferida por leitura dos chamadores, não exercitada.

<!-- moved from docs/draw-path-plan.md -->

### 32.48 Leitura do perfil de CPU do combo (`a9bcbbd`, 30,7 s na sacada; `20261121-004216`) (revisor, no lugar do planejador, 2026-11-21)

Combo `render_thread=on,pin,inline,stale`, sem stats. O E (`GPUBack`) usa 74,4% de um núcleo, o que bate com o `busy`
de 78% dos stats. Ninguém chega a 100%: o front usa 51%, o R 58% e o E 74%. Cada 1% do E vale ~0,31 ms/quadro.

| Thread | Esperando outra thread, girando (função própria) | Trabalho |
| --- | --- | --- |
| Front (`GPU`) | 23,8% em `GpuSplit::WaitForPosition` (o E: drenos, cortes de lista, acquires) | `FrontWrite` 12,8%, `DmaPusher` |
| E (`GPUBack`) | 14,9% em `Channel::Park` (o R, nos alcances) + 11,9% em `BackLoopImpl` (o front; o laço gira até 8.192 voltas antes de dormir) | `TryPostDraw` 34% incl., compute 13% |
| R (`GPURender`) | 40,4% em `Channel::Loop` (o E) | descritores, `VisitImageView`, tabelas |

- **O quadro não é limitado pelo trabalho de uma thread, e sim pelas esperas entre elas.** No E: ~4,6 ms/quadro
  girando à espera do R e ~3,7 ms à espera do front, contra ~23 ms de trabalho. É por isso que cada lote cortou
  trabalho e o quadro não andou.
- **`Park` por site (inclusivo no E):** `LendDraw` (mesh, 1.537/s) 4,7%; `WaitForIdle` (1.953/s) 3,4%;
  `ResetCounter` 2,5%; pacote de query (`BeginPostedPacket`) 2,3%.
- **`CatchUpRender` em dia não sai barato:** mesmo com o R em dia, ele roda `SyncViewEngine` +
  `samples_budget.Refresh` (`vk_rasterizer.cpp:1320-1332`). No upload inline (~3.000/s, site `BlitCopy`) isso dá 3,9%
  do E, dos quais 2,5% são `RenderViewState::Fill`. No total, `Fill` + `Pack` têm 4,4% de tempo próprio no E (~1,4 ms).
- **Retirada (32.37, "sono não é busy"):** o `Park` gira antes de dormir. A linha `E park sleep by site` conta só o
  sono e subestima a espera, enquanto o giro entra como `busy`. Os tetos de I2/S2 tirados do sono estavam baixos
  demais como medida da espera, embora o I2 e o S2 continuem pequenos perto dos sites acima.

**Ordem que proponho (cada item com teto medido aqui):** (1) `CatchUpRender` em dia sem `SyncViewEngine`/`Refresh`
quando nada foi postado desde o último alcance (≤1,4 ms, exato, localizado); (2) `WaitForIdle` postado ao R em vez de
alcançar (3,4%, como `ONEF_POST_IDLE` do Fritchii); (3) mesh postado (`RT-M1`, 4,7%); (4) reset e query sem alcance
(~4,8%). Depois disso, as esperas do front (`WaitForPosition` 23,8% do front), pelos sites de dreno da linha `Front`.
Antes de (2)–(4), corrigir o relógio dos spans no `TryPostDraw` (`findings.md`), para o Windows ver cada ganho.


<!-- moved from docs/draw-path-plan.md -->

### 32.49 Desenho fechado — Lote 4: menos alcances do E ao R (`L4-0`, `L4-1`) (revisor no lugar do planejador, 2026-11-21; sobre `1786bd36`)

**Base medida (32.48, perfil de CPU, 1 captura):** o E gira ~15% do próprio tempo (~4,6 ms/quadro) em `Channel::Park`,
esperando o R nos alcances (6.326/s). O `Park` inclusivo por site: `LendDraw` (mesh) 4,7%; `WaitForIdle` 3,4%;
`ResetCounter` 2,5%; `BeginPostedPacket` (anel de pacotes cheio) 2,3%. No log `190058`, o E rodou 1.885 operações
por segundo sozinho por falta de espaço de amostras (`run on E for samples room`), e houve 1.964 alcances/s no site
`query`.

**Fora deste lote, com o motivo:**
- `CatchUpRender` em dia sem `SyncViewEngine`: o teto real é ≤0,8 ms (o `Fill` do upload inline), e pular a
  sincronização só é exato se nenhum código alcançado ler registradores pela vista. Isso pede prova site a site.
- `WaitForIdle` postado: o `NotifyWFI` lê o tail de amostras (do R) e o `SyncWrites` escreve no buffer cache (do E,
  `vk_query_cache.cpp:376-399`). O Fritchii só posta com os alvos resolvidos no E (`OneFollowerPostIdle`, "16.2"), e a
  versão com o R atrasado escureceu a imagem lá. Pede desenho próprio.
- Mesh postado (`RT-M1`) e o tamanho do anel de pacotes: desenhos próprios. O anel muda quanto o R fica para trás, e
  com isso quanto dura cada alcance, então só com A/B.

**`L4-0` — medir a espera do E pelo que ela custa (diagnóstico; classe localizada; um commit):**
1. `RasterizerVulkan::TryPostDraw` (`vk_rasterizer.cpp:1551`): com `BackStats::Enabled()`, logo na entrada,
   `BackStats::draw_thread.last = BackStats::Stamp();`, como faz o `PrepareDraw` (:1046). Assim o `setup` dos draws
   postados mede só o setup, e o tempo entre draws volta para `other busy`.
2. Tempo de espera por site com o giro incluído (hoje só o sono é contado: `catch_up_sleep_ticks`): com
   `BackStats::Enabled()`, um `Stamp()` antes e outro depois do `WaitPlayedSlept` em `CatchUpRender` (:1314, por
   `site`), em `BeginPostedPacket` (espera de vaga, :1775) e no `Park` do `Lend` (`LendDraw`), somados em contadores
   novos `catch_up_wait_ticks[site]`, `slot_wait_ticks` e `lend_wait_ticks`. Impressos na linha `Render thread`
   como `E waited for R (spin + sleep, ms/s) by site`.
   - **Interferência declarada:** dois `Stamp()` por espera, só com stats.
   - **Teste:** `back-stats-harness`, um caso da linha nova.
   - **Mutante:** tirar o `Stamp()` de depois zera a linha.

**`L4-1` — orçamento de amostras com limite superior que não desalinha (classe contrato; um commit + testes):**
- **Problema:** `SamplesPostBudget::TryReserveQuery` (`render_view.h`) gasta um pacote a cada report. Com 64
  pacotes, o E fica sem espaço depois de ~62 reports desde o último alcance. Mas um report só sela o tail em dois
  casos (`sample_segments.h:365-374`): o tail está cheio (`ReportsFull`) ou o report cruza, sem ser idêntico, a
  região de outro report do tail (`TailCrosses`). Espelhar o tail exatamente no E é frágil: um passo contado a mais
  desalinha o espelho depois de um selo, e aí o E subestima o próximo selo.
- **Regra (sólida, só limites que crescem):** no `Refresh` (R parado), o E guarda `slices0 = Slices()`,
  `reports0 = TailReports()`, `packets` e `bank_slots` como hoje, e as **regiões** dos reports do tail. Para isso, o
  `Pressure()` (`vk_query_cache.cpp:218`) ganha a cópia das regiões, até `MaxReports`. Desde o `Refresh`, o E soma
  `steps` (draw, clear e reset contam 1 cada) e `reports`, e junta as regiões que posta a um **superconjunto**
  (as do `Refresh` mais as postadas), sem tirar nada num selo previsto.
  - **Report `(address, Samples::ReportWidth(has_timestamp))`:** pode selar se cruza, sem ser idêntico, alguma
    região do superconjunto, ou se `reports0 + reports ≥ MaxReports`. Se pode, gasta 1 pacote. Depois
    `++reports` e a região entra no superconjunto. Com mais de 64 regiões, todo report passa a gastar 1 pacote, o
    que limita o custo da busca.
  - **Draw, clear e reset:** podem selar se `slices0 + steps ≥ MaxSlices`; se podem, gastam 1 pacote. Depois
    `++steps`; draw e clear também gastam `bank_slots`, como hoje.
  - Toda operação exige `packets > Margin`, como hoje (o anel nunca fica cheio no R). Recusa: o chamador alcança o
    R, como hoje.
  - **Por que é sólido:** cruzar com o tail real implica cruzar com o superconjunto; o tail real nunca tem mais
    reports nem slices que `reports0 + reports` e `slices0 + steps`, porque um selo real só os zera. Logo todo selo
    real foi cobrado. O ponto fraco do espelho exato (zerar no selo previsto) não existe aqui.
- **Refresh também quando o R está em dia:** em cada `TryReserve*`, se `render_thread->CaughtUp()`, o
  `RasterizerVulkan` faz `Refresh(query_cache_runtime.SamplesPressure())` antes de reservar (lê o ledger com o R
  ocioso, como o `CatchUpRender` já faz). Isso cobre também o selo de sincronização que o E faz depois do alcance
  (`NotifyWFI`, fence), que hoje deixa o espaço superestimado em 1 até o próximo alcance.
- **Testes:** em `frame-stats-harness`, contra o `Ledger` real de `sample_segments.h`. Sequências aleatórias
  (seeds fixas) de report (endereços repetidos, vizinhos A/A+4 e distintos), draw, clear e reset, a partir de tails
  iniciais aleatórios. Propriedade: se o orçamento aceitou a operação, o `Ledger` não precisou drenar
  (`InFlight() == MaxPackets` em `PrepareReport` ou `Prepare`). Também casos fixos de cruzamento, tail cheio e
  slices no limite.
- **Mutantes:** ignorar o cruzamento; ignorar `reports0`; ignorar `slices0`; tirar a região do superconjunto num
  selo previsto; tirar o `Refresh` quando em dia.
- **Prova em jogo:** `samples drains in a posted packet (must be 0)` continua 0, e `run on E for samples room` e o
  site `query` caem.
- **Teto:** o `Park` de `ResetCounter` (2,5%) mais a parte de `query` que é recusa de espaço, ~0,8–1,2 ms/quadro do
  E. Cada alcance a menos também tira uma serialização E↔R.

**Critério de pronto (Windows, combo com `stale`, ASTC em GPU):** sem stats, FPS e `1% low` contra `a9bcbbd`; com
stats, as linhas novas do L4-0 e as do L4-1 (acima). A ordem dos próximos desenhos (WFI postado, mesh, anel) sai da
linha `E waited for R by site`.

**Revisão:** desenho de contrato escrito pelo revisor a pedido do usuário (planejador fora). Precisa de uma revisão
de outro agente antes do codador; até lá fica fora da caixa dele.



<!-- moved from docs/draw-path-plan.md -->

### 32.55 Relato: `AUD-B1` e `AUD-D1`..`D7` (codador, 2026-11-21; `f7bf60af..9ccd881e`)

```text
Item: AUD-B1, AUD-D1..D7 (32.52, 32.53, 32.57). Commits: `138fc340` (AUD-B1), `9ccd881e` (AUD-D, mecânico). Relato: `draw-path-plan.md` 32.55.
Harnesses: frame-stats-harness: 449 casos / 661634 asserções, O2 + TSan + ASan/UBSan; back-stats-harness: 37 casos.
Mutações: geometry-binding-memo 16 de 16 (com `aud-b1-always-false`, `-ignores-has-buffer`, `-ignores-accurate`); uniform-stream-reuse 20 de 20; controle 0 de N.
msvc-check: 9 arquivos, 9 checados, 0 achados (sobre `origin/dev`).
Não compilou na nuvem: buffer_cache.h (templates), vk_buffer_cache.h, back_thread_stats.cpp fora do harness.
Só o Windows confirma: a espera do acerto com fences `Accurate`; o contador `skipped inside a posted packet or a draw scope` em 0.
Custo esperado: nenhum no padrão (fences não `Accurate`); um teste de bool por acerto do memo de binding.
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- `AUD-B1`: predicado puro `GeometryBindingMemo::NeedsWriteSync` (32.57 saída a). **Resíduo declarado:** a chamada em `buffer_cache.h` não tem teste que derrube sua remoção; prova-a o `msvc-check` e a leitura do diff.
- `AUD-D1`: a guarda usa `runtime.CommandsOpen()` (novo acessor do `command_stager`) ou `RenderPages::playing_packet != 0`; conta em `gpu_lists.copy_skipped_unordered`, impresso na linha das listas ("must be 0"). A frase da premissa está no comentário de `RecordListedPageCopies`.
- `AUD-D3`: `complete` é `bytes cobertos == PageSize`.
- `AUD-D4`: `Clear()` saiu de `UpdateMemo`, `SyncMemo` e `UniformStreamReuse::Table`; os testes que o usavam passam a mostrar que a chave se autovalida. O mutante `valid-ignored` do BC-U1 virou equivalente (declarado no script).
- `AUD-D7`: `assert` (`<cassert>`; o header é puro, sem `common/assert.h`); o caso que afirmava o descarte silencioso fora da faixa foi trocado, e o mutante `storage-store-no-bound` saiu.
- Surpresa: uma rodada O2 do `frame-stats-harness` falhou um caso uma vez e passou nas seguintes (não reproduzi; o candidato é o caso de sono de `render_thread.cpp`, que mede tempo real).


<!-- moved from docs/draw-path-plan.md -->

### 32.52 Auditoria de rotina do código de 2026-11-20 (`8174258..a9bcbbd`) (revisor, 2026-11-21)

Releitura, a pedido do usuário, dos 11 commits de código de ontem — Lote 2 (`691d52f` BC-U1, `2beb9d2` BC-G1,
`2736e86`), Lote 3 (`8bc18b2` BC-U1-R, `e066978` G1, `2791d66` I2, `c67ef78` BC-S1), `LW-2` (`b53bc46` núcleo,
`a9bcbbd` integração, `790574d`) e as ferramentas (`d46b9d7`, `c14562a`) —, incluindo o que 32.34, 32.45 e 32.47
(registro) já aprovaram. Substitui aqueles três pareceres como veredito corrente do código de ontem. O rótulo 32.51
fica reservado ao relato do Lote 4 que `inbox/coder.md` pede. O merge `1c2cb94` é a borda do clone raso, não código.

**Veredito:** 1 [B] novo (`AUD-B1`, em código já no `dev` com padrão `on`), 7 [D]. Nada do que foi aprovado antes se
mostrou errado; o [B] é um efeito colateral que o `verify` do próprio item não consegue ver.

- **[B] AUD-B1 (BC-G1, `geometry_bind_memo=on`, padrão): o memo de binding engole a espera de fences `Accurate`.**
  `FindBuffer` não é função pura: com `Settings::IsGPUFenceBehaviorAccurate()` ela faz
  `SynchronizeBufferWrites(buffer)` → `runtime.Wait(buffer.getWriteTick())`
  (`buffer_cache.h:3105-3140`, `FindBuffer`/`SynchronizeBufferWrites`). Num acerto do memo, `GeometryBinding`
  (`buffer_cache.h:2180-2190`) devolve o binding guardado e **não chama `compute()`**, logo não chama `FindBuffer`:
  a espera que o modo `Accurate` promete deixa de acontecer em todo draw cujo vertex ou index binding é reaproveitado,
  sem contador e sem linha de log. O `verify` não vê: ele compara `device_addr`, `size` e `buffer_id`
  (`buffer_cache.h:2193-2206`), que são idênticos — a diferença é o efeito colateral, não o resultado. O memo de sync
  se protege com `Settings::IsGPULevelHigh()` (`SynchronizeMemoized`), mas o de binding não tem guarda nenhuma, e
  `IsGPUFenceBehaviorAccurate` é outra configuração: com acurácia normal e fences `Accurate` o memo está ligado.
  Fecha quando uma destas estiver no código e dita no doc: (a) o memo de binding também desliga sob
  `IsGPUFenceBehaviorAccurate()`; (b) o acerto chama `SynchronizeBufferWrites(slot_buffers[kept->buffer_id])` antes de
  devolver; ou (c) 32.30 item 2 declara que a espera cai, por que isso é seguro, e um contador a mostra. Grau:
  verificado no código; sem caso em jogo medido (o usuário roda fences `Default`/`Balanced` nos logs que vi).

**[D]**
- **AUD-D1 (`LW-2`, premissa que sustenta tudo e não está escrita):** a cópia de uma página só é válida porque o
  comando de cópia entra no scheduler **depois** da escrita do produtor. Isso vale hoje só porque produtor é apenas
  `DispatchCompute` e `AccelerateDMA::BufferCopy` (`vk_rasterizer.cpp:2613-2637`, `:3828-3846`), e nenhum dos dois roda
  dentro da metade do E de um draw postado — onde os comandos de buffer vão para o pacote
  (`command_stager`, `DrawCommandsScope` só existe em `vk_graphics_pipeline.cpp:1604`, `:2753`) e o R os toca depois.
  Se um dia o compute ou o mesh forem postados (é o item (3) da ordem de 32.48), a cópia passa a ser gravada antes da
  escrita e o front serve **bytes antigos de command list** sem nenhum alarme. Peço: a frase no doc e uma guarda barata
  em `RecordListedPageCopies` (pular e contar se `command_stager.Open()` ou `RenderPages::playing_packet != 0`).
- **AUD-D2 (`LW-2`, ponteiro que sobrevive à aposentadoria):** `list_copy_served` guarda `staging->mapped_span.data()`
  (`buffer_cache.h`, `ServeListPagesFromCopies`) e é usado por `ReadListBytes` durante `snapshot.Build`. Um
  `DeleteBuffer` no meio (um `DownloadMemory` da mesma volta pode causá-lo) chama `NoteMutation(Delete)` → `Retire`,
  que só move o staging para a lista de aposentados; quem libera é `FreeListPageCopies`, no `TickFrame`. Funciona, mas
  só por isso: se a aposentadoria passar a liberar, o front lê memória devolvida ao pool. Declarar no header do
  `Table`, ou copiar os bytes servidos.
- **AUD-D3 (`LW-2`):** `complete` é sempre `true` no único chamador (`RecordListedPageCopies`), e `covered` já expressa
  a incompletude (as palavras fora de um buffer não entram). O campo e o teste `!entry.complete` são mortos em
  produção: ou cai, ou passa a ser `false` quando uma peça da página não tem buffer.
- **AUD-D4 (BC-U1, BC-G1, BC-S1, `LW-2`):** `Clear()` não tem chamador em nenhuma das quatro tabelas
  (`UpdateMemo`, as duas `SyncMemo`, `UniformStreamReuse::Table`); só `ListPageCopies::Table::Clear` é chamado
  (`FreeListPageCopies(true)`). Está correto — as chaves se autovalidam (`binding_epoch`, `dirty_sum`,
  `map_generation`, o tick e os bytes) —, mas três comentários prometem um ciclo de vida que não existe ("a channel
  bind, a device loss") e o próximo leitor vai contar com ele. Apagar o método ou o comentário.
- **AUD-D5 (BC-U1, `verify`):** o modo lê `copy->ref.mapped`, que é memória mapeada da GPU; o próprio código diz, 60
  linhas abaixo, que ler isso de volta "cost hundreds of microseconds per draw"
  (`buffer_cache.h`, `BindHostGraphicsUniformBuffer`). A linha de log do modo não declara essa interferência
  (`AGENTS.md` 5.9); `findings.md` já registra "`verify` lia WC". Uma frase no log fecha.
- **AUD-D6 (verificação, dois casos no mesmo dia):** `8bc18b2` (BC-U1-R) mudou um **padrão** sem rodar o
  `back-stats-harness`, que afirma a tabela do relatório, e deixou um caso falhando no `dev` até `c14562a`; `2beb9d2`
  (BC-G1) entrou com um membro `binding_epoch` duplicado, que só o MSVC pega, consertado em `2736e86`. Os dois dizem
  a mesma coisa: mudança de padrão pede o harness do relatório, e mudança em header que a nuvem não compila pede o
  build do Windows antes do item seguinte. Com o `--commits` isso não aparece; é regra de entrega (`AGENTS.md` 6).
- **AUD-D7 (BC-S1):** `SyncMemo::Store`/`Forget` ignoram em silêncio um `slot` fora da faixa (`AGENTS.md` 5.1). Os
  `static_assert` de `buffer_cache_base.h:90-93` já tornam isso impossível: vira `ASSERT` ou sai.

**Conferido e correto (verificado no código, grau por item)**
- **BC-U1:** o acerto é exato — `tick == epoch` com `epoch = scheduler.CurrentTick()` garante que a região de staging
  não foi reciclada (o pool só reusa região de tick concluído, e o tick corrente não concluiu); os bytes são
  comparados, e o que foi comparado é o que vai ao stream (a cópia vai do próprio `entry->data`). Um submit entre a
  leitura do epoch e o bind só gera falso negativo. O `swap` com a via hasheada troca também o ponteiro da arena, que é
  o do slot, não `arena + i*MaxBytes`: continua válido. Os níveis `Full` de estatística desviam da tabela, então os
  caminhos de V10.3 ficam como eram.
- **BC-G1 (memo de sync):** sólido. A soma de gerações só cresce (`next_dirty_generation`, `word_manager.h:27-31`),
  então soma igual ⇒ nenhuma geração subiu; e `RaiseDirtyGeneration` está nos três sítios que ligam `cpu_hint`, que são
  os únicos que acendem bit CPU ou Untracked (`ChangeRegionState` com `enable` e `CPU`/`CachedCPU`, e
  `FlushCachedWrites`), mais o manager reaproveitado (`memory_tracker_base.h`, `CreateManager`). Sem bit CPU,
  `SynchronizeBuffer` devolve `true` sem fazer nada, logo pular é idêntico a chamar; `gpu_modified_ranges` só subtrai
  do upload, então não pode tornar sujo o que estava limpo. Guardar a soma **de depois** do sync cobre bit aceso
  durante ele.
- **BC-G1 (memo de binding), fora do `AUD-B1`:** a chave tem todas as entradas do resultado; o `binding_epoch` sobe nos
  três sítios que mexem no `page_table` (`CreateBuffer`, `ChangeRegister`, `DeleteBuffer`), e a limpeza de entrada velha
  dentro de `ResolveOverlaps` acontece sob o `++binding_epoch` do `CreateBuffer` que a chama. Geração ímpar (remap em
  curso) nunca é guardada, logo nunca casa.
- **BC-S1:** o layout de slots está amarrado por `static_assert` a `NUM_STAGES`, `NUM_STORAGE_BUFFERS` e
  `NUM_COMPUTE_STORAGE_BUFFERS`; a janela e o resto (dois syncs) esquecem o slot.
- **PD2-E5-G1:** o caminho de uma página é equivalente ao laço (página não mapeada pulada, mesmo `hit`, mesmo stamp), e
  a premissa do bit quieto é a mesma que `InnerInvalidation` e `QuietCommandWrite` já usam em produção (20.1).
- **PD2-E5-I2:** `GPU::Impl::InvalidateGPUCache` só alcança o rasterizer por `OnCachedWrites` (`gpu.cpp:259`, `:264`) e
  nunca com a lista vazia; o que roda antes do alcance (`GatherGPUDirtyMemory`, o diagnóstico) não toca nada do R. O
  `CatchUpRenderUnlessGuarded` antigo era no-op com `render_thread=on`, então o alcance novo é mais estrito, não menos.
- **`LW-2`:** `snapshot.Build` só pede `read` das faixas de proveniência (`gpu_written_list.h:252-268`), e
  `gpu_words ⊆ covered` cobre exatamente essas; `covered` só tem palavra inteira dentro de uma peça de buffer. Mutação
  depois do produtor aparece como `copy_writes != writes` (inclusive quando o `RecordCopy` vem depois dela). O tick
  só é esperado quando já foi submetido (`TickSubmitted`), e a recusa cai no download com linha de erro.
  `ForEachListRun` é ordenado por contrato nas duas pontas, então o `lower_bound` de `list_copy_served` é válido; um
  desordenamento daria falso negativo (download a mais), não byte errado. O `EndListCopyProducer` duplicado em
  `AccelerateDMA::BufferCopy` é inócuo (`list_copy_producer` é `bool`).
- **Ferramentas:** o stub de `CacheLockMark` em `cache_hooks.cpp` é inerte, então o harness não pega o alarme de
  PD2-E4-B2 — declarado na linha do `validation-log`. A tabela do `back-stats-harness` deixou de afirmar a linha do
  BC-U1 em vez de parametrizá-la: um mutante que nunca imprima a linha sobrevive àquele harness (o `Format` tem teste
  próprio).

**Rodou:** só leitura dos 11 diffs e do código ao redor (`buffer_cache.h`, `buffer_cache_base.h`, `word_manager.h`,
`memory_tracker_base.h`, `uniform_stream_reuse.h`, `geometry_binding_memo.h`, `list_page_copies.h`,
`gpu_written_registry.h`, `gpu_written_list.h`, `vk_buffer_cache.cpp/h`, `vk_compute_pass.cpp`, `vk_rasterizer.cpp`,
`gpu.cpp`, `fence_manager.h`, `query_cache.h`). **Não rodou:** harnesses e mutantes (sem Catch2 nesta VM), `msvc-check`
(nenhum arquivo mudou), MSVC, Vulkan, Windows. Nada foi medido: os graus acima são de leitura.


<!-- moved from docs/draw-path-plan.md -->

### 32.53 Delta do Lote 4 sobre 32.50 e decisão da auditoria 32.52 (revisor no lugar do planejador, 2026-11-21; sobre `38ffe97e`)

Conferi no código os 3 [B] de 32.50 e o [B] de 32.52: os quatro procedem (`vk_rasterizer.cpp:1595-1635`,
`vk_compute_pass.cpp:486-509`, `vk_query_cache.cpp:557-564`, `buffer_cache.h:2187-2192` e `:3105-3110`). As [D] são
aceitas como escritas, salvo onde está dito.

**`L4-1` refeito (fecha L4-B1, L4-B3, L4-D1..D6, D8):**
- **Mantém a invariante de 32.7** (L4-B3): `slices`, `reports` e `bank_slots` continuam sendo gastos e recusados como
  hoje. Draw, clear e reset nunca selam no R, e o tail nunca enche no R. A única mudança é **quando um report gasta
  pacote**: só se pode cruzar, sem ser idêntico, alguma região do superconjunto (regiões do tail no `Refresh` mais as
  postadas desde então). Esse selo por cruzamento é o único que já acontece no R hoje, então a fila de descritores
  de compute do `Checkpoint` não ganha caso novo. Os passos e o "tail cheio" do 32.49 saem.
- **Prova em jogo** (troca a do alarme): contador novo `samples seals in a posted packet` por causa (`cross`, `full`,
  `slices`, `reset`), no `Checkpoint` com `RenderPages::playing_packet != 0`, como o `Drain` faz. Esperado: só `cross`
  pode ser maior que 0; os outros três são 0 por contrato.
- **`Refresh` dentro do orçamento** (L4-B1, L4-D4): `SamplesPostBudget::RefreshIfCaughtUp(bool caught_up, Pressure&&
  pressure)` refresca só se `valid` e `caught_up`. Todo `TryReserve*` recebe `caught_up` e a fonte. O rasterizador só
  repassa `render_thread->CaughtUp()` e `[&]{ return query_cache_runtime.SamplesPressure(); }`. Caso de teste: R em
  dia, ledger com selo feito por fora (o duplo selo do `PrepareCounter` de L4-D1). Ele falha sem a chamada e com
  `caught_up` fixo em `false`.
- **L4-D1 aceito como motivo:** o `L4-1` também fecha o defeito preexistente. Depois do `Refresh`, um `PrepareCounter`
  do E sela até duas vezes, e o orçamento fica superestimado em 2. O refresh com o R em dia corrige isso.
- **Regiões (L4-D5, L4-D6):** o `Ledger` ganha `ForEachTailRegion`. O `Pressure()` copia `min(n, 64)` regiões e marca
  `regions_overflow` se n > 64; com transbordo, todo report gasta 1 pacote (como hoje). Antes de ler, o `Pressure()`
  chama `ledger.Retire()` (R parado).
- **Testes (L4-D2, L4-D3):** o diferencial contra o `Ledger` real ganha:
  - anel inicial com 2 a 6 vagas, sequências longas e tails com 60+ regiões;
  - a propriedade "depois de cada operação aceita, `InFlight() < MaxPackets`";
  - uma asserção de aceitação mínima: com folga e sem cruzamento, a sequência inteira passa;
  - os mutantes de 32.49 que sobram, mais "cruzamento ignorado no superconjunto do `Refresh`".
- **L4-D8:** fica como está (preexistente, conservador; o `Refresh` por operação o apaga).

**`L4-0` refeito (fecha L4-B2, L4-D7):**
- `TryPostDraw` zera `draw_thread.last` na entrada e marca um balde novo **`post entry`** logo antes do `Configure`.
  Com isso o `setup` mede só o setup do `ConfigureSplitImpl`, e o `post entry` leva a espera de vaga, o
  `CatchUpRender(DescriptorRoom)`, o `CurrentGraphicsPipeline`, o `CaptureHandles` e a trava.
- **Interferência declarada:** as esperas aparecem também na linha por site (contagem dupla entre `post entry` e
  `E waited for R`), e `prepare draw` continua sem os draws postados (`:1073`).
- **Sites (L4-D7):** além de `CatchUpRender`, `BeginPostedPacket` e `LendDraw`, entram a vaga em `TryPostDraw`
  (`:1595`), `ProgressCap` (`:1396`) e `GuardStreamWrite` (`:1483`, `:1489`), com um **total** ao lado. O `lend`
  passa a se chamar `parked for lent body` (inclui o corpo que o R executa).

**Ordem (L4-D9):** `L4-0` primeiro (diagnóstico) e `L4-1` em seguida, pelo L4-D1.

**Auditoria 32.52:**
- **AUD-B1: opção (b).** No acerto de `GeometryBinding`, com `Settings::IsGPUFenceBehaviorAccurate()` e
  `kept->buffer_id` não nulo, chamar `SynchronizeBufferWrites(slot_buffers[kept->buffer_id])` antes de devolver. O
  id vale porque o `binding_epoch` da chave não mudou. É exato e mantém o ganho no modo padrão.
  - **Teste:** `frame-stats-harness`, caso do acerto com o modo `Accurate` que conta a espera.
  - **Mutante:** tirar a chamada.
  - **Classe:** localizada.
- **AUD-D1:** guarda em `RecordListedPageCopies` (pular e contar quando `command_stager.Open()` ou
  `RenderPages::playing_packet != 0`), mais a frase no doc.
- **AUD-D2:** comentário no header do `Table`.
- **AUD-D3:** `complete` passa a `false` quando uma peça da página não tem buffer, e o teste continua.
- **AUD-D4:** apagar o `Clear()` sem chamador das três tabelas e os comentários que prometem um ciclo de vida que
  não existe.
- **AUD-D5:** a frase da interferência no log do `verify` do BC-U1.
- **AUD-D6:** regra registrada no `tools/README.md`: mudança de padrão roda o `back-stats-harness`.
- **AUD-D7:** `ASSERT` no lugar do retorno silencioso.
- Tudo num commit mecânico, separado do AUD-B1.

**Revisão:** o delta de `L4-0`/`L4-1` volta ao revisor (32.50) em rodada única. O AUD-B1 e o lote mecânico das
`AUD-D` vão já ao codador (classe localizada/mecânica: revisão do diff).

<!-- moved from docs/draw-path-plan.md -->

### 32.54 Parecer do delta do Lote 4 (32.53) sobre `e9b1349` (revisor, 2026-11-21; rodada única)

**Veredito:** `L4-0` e `L4-1` **aprovados** — os três [B] de 32.50 (registro) estão fechados, e o item 2 de
`inbox/coder.md` fica liberado. [B] abertos: **`AUD-B1-B1`**, no fechamento do `AUD-B1`, que já está liberado no item 1
da mesma caixa: aquele commit não deve entrar antes do delta curto abaixo; o Lote 4 não espera por ele.

**Fechados**
- **`L4-B1`:** a decisão passa a ser `SamplesPostBudget::RefreshIfCaughtUp(caught_up, pressure)`, em `render_view.h`,
  que o `frame-stats-harness` compila (`src/tests/video_core/render_view.cpp`). Os dois mutantes (tirar a chamada;
  `caught_up` fixo em `false`) agora têm onde cair, e o caso com o R em dia e o ledger mexido por fora os mata, porque
  a pressão entra por um invocável que o teste controla. O que sobra em `vk_rasterizer.cpp` é repasse de um `bool` e de
  um lambda.
- **`L4-B2`:** o balde `post entry` antes do `Configure` torna verdadeira a frase de 32.49: entre ele e o
  `Mark(Setup)` (`vk_graphics_pipeline.cpp:1420`) só fica o começo do `ConfigureImpl`, e a espera de vaga, o
  `CatchUpRender(DescriptorRoom)`, o `CurrentGraphicsPipeline`, o `CaptureHandles` e a trava passam a ter dono. A
  contagem dupla com a linha por site está declarada, e o `prepare draw` está dito como segue.
- **`L4-B3`:** melhor do que as três saídas que eu pedi — a invariante de 32.7 não é mais tocada. Conferi a aritmética
  da nova regra e ela se sustenta: com `reports > Margin` e `slices > Margin` exigidos e descontados como hoje, o tail
  real fica em `MaxReports - reports_now ≤ MaxReports - 1` e `MaxSlices - slices_now ≤ MaxSlices - 1`, logo
  `ReportsFull` e `Slices() == MaxSlices` são **inalcançáveis no R** (`sample_segments.h:364-378`, `:405-417`,
  `:419-427`): draw, clear e reset nunca selam lá, e o "tail cheio" sai com razão. Sobra o cruzamento, que é o único
  selo que o R já faz hoje — então o `Checkpoint` no R, com a fila de descritores de compute compartilhada
  (`vk_compute_pass.cpp:486-509`), não ganha caso novo, como o delta diz. E todo cruzamento real é cobrado, porque o
  tail real é subconjunto do superconjunto. O contador por causa substitui a prova que não enxergava nada.

**[B] AUD-B1-B1 — o teste do `AUD-B1` não tem onde cair (mesma classe do `L4-B1`).** O delta manda
"caso no `frame-stats-harness` (acerto em modo `Accurate` conta a espera)", mas o acerto mora em
`BufferCache<P>::GeometryBinding` (`buffer_cache.h:2180-2206`), e **nenhum harness compila `buffer_cache.h`**: o
`frame-stats-harness` compila só o header puro `geometry_binding_memo.h` (`src/tests/video_core/geometry_binding_memo.cpp:10`),
que não conhece `FindBuffer`, a configuração de fences nem a espera; o único caminho que leva corpo real de
`buffer_cache.h` a um teste é o `extract_hooks.py` do `gpu-written-lists-harness`, e ele extrai seis corpos nomeados,
nenhum deles este (`tools/README.md`, linha do harness). Como está, o codador para por lacuna de contrato ou escreve um
teste do memo puro que **passa com e sem a correção** — a ressalva que `roles/reviewer.md` 2 manda rotular [B]. Fecha
com uma destas, dita no doc: (a) a decisão vira predicado puro em `geometry_binding_memo.h` (por exemplo
`NeedsWriteSync(bool accurate_fences, bool has_buffer)`, ou o `Find` devolvendo um veredito que a carrega), com caso e
mutante em `geometry_binding_memo.cpp`; (b) o corpo do `GeometryBinding` entra no `extract_hooks.py` com um
`SynchronizeBufferWrites` substituto que conta; ou (c) o delta diz que a correção fica **sem teste automático**, por
quê, e o que a partida no Windows tem de mostrar no lugar. Recomendo (a), pela simetria com o `L4-B1`.

**[D]**
- **`L4-D10` (o contador novo não cobre todo `Checkpoint`):** as quatro causas (`cross`, `full`, `slices`, `reset`)
  deixam de fora os outros dois chamadores — o `Presync` (`vk_query_cache.cpp:364-367`) e o ramo de banco
  (`:250-258`) —, então a frase "os outros três são 0 por contrato" não cobre tudo o que pode selar. Os dois são
  inalcançáveis no R hoje (o `PostsQuery` recusa postar report de fence com fences atrasados, e a folga de
  `bank_slots` impede o ramo de banco), mas é exatamente o ponto do `L4-B3`: a prova tem de ver todos os sítios. Peço
  uma quinta causa `other` por sítio, e o orçamento de log do `Drain` (`:557-564`) nas causas que valem 0 — `cross`
  não loga, que é o esperado.
- **`L4-D11` (`Pressure()` deixa de ser `const`):** o `Retire()` que o `L4-D6` pede torna `Pressure()`
  (`vk_query_cache.cpp:219`) e `QueryCacheRuntime::SamplesPressure()` (`vk_query_cache.h:63`) não-`const`; é mecânico,
  e fica dito aqui para o codador não parar nisso. `Retire()` a partir do E com o R parado é seguro (já é feito no
  `Prepare` e no `Presync`, e o que a thread de fence toca do caminho é atômico).
- **`L4-D12` (regiões copiadas onde não servem):** só o caminho do report usa o superconjunto, mas o
  `RefreshIfCaughtUp` dentro de `TryReserveDraw`/`Clear`/`Reset` copia as 64 regiões igual. Custo pequeno
  (~1 KiB por operação, ~0,02 ms/quadro na taxa de 32.48), mas é desperdício puro: copiar as regiões só quando o
  chamador for o report, ou guardá-las por referência ao ledger com o R parado.
- **`L4-D13` (o balde novo pede o nome no mesmo commit):** `DRAW_NAMES` (`back_thread_stats.cpp:57`) é
  `std::array<const char*, DrawCount>`, então um enumerador novo sem a string deixa um `nullptr` que o
  `fmt::format` da linha (`:233`) consome — e, ao contrário do `DRAIN_NAMES` (`:71`), não há `static_assert`. Com a
  regra que o próprio 32.53 registra para o `AUD-D6`, o `back-stats-harness` pega; um `static_assert` de nenhum nome
  nulo fecha de vez.

**Fora do diff:** o "Pare se" do item 1 (`slot_buffers[kept->buffer_id]` apagado com o mesmo `binding_epoch`) já está
respondido: o único `slot_buffers.erase` é o do `DeleteBuffer` (`buffer_cache.h:3521`), que faz `++binding_epoch` na
entrada (`:3451`), e todos os caminhos de apagamento passam por ele (`:153`, `:2073`, `:2963`). Acerto do memo implica
buffer vivo; o codador não precisa parar nisso.

**Rodou:** só leitura — 32.53, 32.49, o registro de 32.50 e 32.7, `render_view.h`, `sample_segments.h`,
`vk_query_cache.cpp/h`, `vk_rasterizer.cpp`, `vk_graphics_pipeline.cpp`, `back_thread_stats.cpp/h`, `buffer_cache.h`,
`geometry_binding_memo.cpp`, `tools/*/run.sh`, `extract_hooks.py` (lista de corpos). **Não rodou:** harness, mutantes,
`msvc-check` (não há código no delta); Windows. Nada medido.


<!-- moved from docs/draw-path-plan.md -->

### 32.57 Delta sobre 32.54: teste do `AUD-B1` e `L4-D10`..`D13` (revisor no lugar do planejador, 2026-11-21; sobre `f0859f64`)

Conferido: nenhum harness compila `BufferCache<P>::GeometryBinding`; o `extract_hooks.py` só leva os ganchos de
escrita da CPU (`NAMES`, :18). `AUD-B1-B1` procede.

- **`AUD-B1-B1`, saída (a):** em `geometry_binding_memo.h`, predicado puro
  `[[nodiscard]] constexpr bool NeedsWriteSync(bool accurate_fences, bool has_buffer) noexcept`
  (`accurate_fences && has_buffer`). O acerto de `GeometryBinding` faz
  `if (G::NeedsWriteSync(Settings::IsGPUFenceBehaviorAccurate(), static_cast<bool>(kept->buffer_id))) SynchronizeBufferWrites(slot_buffers[kept->buffer_id]);`.
  Caso e mutantes em `geometry_binding_memo.cpp` / `geometry-binding-memo-mutants.py`: as quatro combinações, mais os
  mutantes "sempre falso" e "ignora `has_buffer`".
  - **Resíduo declarado:** a chamada em `buffer_cache.h` fica sem teste que a derrube. Quem a prova é o `msvc-check`
    (compila) e a leitura do diff.
  - **Pare se da 32.53, respondido em 32.54:** acerto do memo implica buffer vivo. O codador não precisa parar nisso.
- **`L4-D10`:** quinta causa `other` no contador `samples seals in a posted packet`, por site (`Presync`, ramo de
  banco), e o orçamento de log do `Drain` nas causas que valem 0 (`full`, `slices`, `reset`, `other`). `cross` não
  loga.
- **`L4-D11`:** `Pressure()` e `QueryCacheRuntime::SamplesPressure()` deixam de ser `const`, por causa do `Retire()`.
- **`L4-D12`:** as regiões só são copiadas no `RefreshIfCaughtUp` chamado por `TryReserveQuery` (parâmetro
  `with_regions`). Os outros `TryReserve*` refrescam só os contadores; com isso o superconjunto marca "regiões
  desconhecidas", e o próximo report recarrega antes de reservar se o R estiver em dia, ou gasta 1 pacote se não
  estiver.
- **`L4-D13`:** nome do balde `post entry` em `DRAW_NAMES` no mesmo commit, mais
  `static_assert(std::ranges::none_of(DRAW_NAMES, [](const char* n) { return n == nullptr; }))`.


<!-- moved from docs/draw-path-plan.md -->

### 32.60 Desenho do Bloco Crítico 1 (`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) e decisão dos `[D]` de 32.58–32.59 (planejador, 2026-11-21; sobre `95a660b`, rascunho para revisão em rodada única)

**Classe:** `contrato` (`PD2-SYNC-DIRTY` e `PD2-CARRY`), `localizada` (`PD2-RT-MEMO`), `mecânica` (`BC1-0`). **Meta do bloco (`critical-path-study.md` 6):** cortar `Park` de `138 ms/s` (`6,43 ms/f`) e o imposto de pacotes/sync/RT em `E` (`-4,5 a -6,0 ms/f` em `E` + `-0,5 ms/f` em `R`), sem mudar nenhum padrão fora de `render_thread=on` (que segue padrão `off`).

#### 1. Decisão sobre os `[D]` de 32.58 e 32.59 (todos verificados no código)

| Nota | Decisão | Motivo e grau |
| --- | --- | --- |
| `L4-D14` (32.58) + `L4-D17` (32.59) | **entra em `PD2-SYNC-DIRTY` (opção (a) de `L4-D17`)** | Verificado (`render_view.h:1057-1082`, `vk_rasterizer.cpp:1345`): a alternativa de `L4-D14` é insegura após selo em `E`. Com o refresh preguiçoso de `PD2-SYNC-DIRTY` (`MarkCaughtUp`), `CatchUpRender` deixa de chamar `SamplesPressure`, e `RefreshIfCaughtUp` sempre carrega regiões (`with_regions = true`), reduzindo o total de chamadas e armando o superconjunto no padrão `Draw → Report`. Entra o contador `samples_reports_no_packet` em `FormatSamplesSeals` (`L4-D17`). |
| `L4-D15` (32.58) | **entra em `PD2-SYNC-DIRTY`** | Verificado (`render_view.h:1104`, `vk_query_cache.cpp:221`): deduplicar `{address, width}` em `regions[0..region_count)` evita `regions_overflow` em 65 reports repetidos no mesmo endereço; custo desprezível (laço já percorrido em `MayCross`). |
| `L4-D18` (32.59) | **entra em `BC1-0`** | Verificado (`vk_rasterizer.cpp:1414`, `render_view.h:1516`): o `TimedWait` é em `GateOnEngine`, não em `ProgressCap`. Renomear `OtherWait::ProgressCap` → `OtherWait::EngineGate` (`"engine gate"`). |
| `L4-D19` (32.59) | **entra em `BC1-0`** | Verificado (`render_view.h:1252-1255, 1288-1289`, `back_thread_stats.cpp:301`): mover `enum class SealCause` e `OtherWait` acima de `CheckSnapshot`/`CheckCounters`, dimensionar tudo por `Count` (zero literal `5`) e calcular `seal_alarm` via `SealOnRenderIsDefect`. |
| `AUD-D8` (32.58) | **entra em `BC1-0`** | Verificado (`buffer_cache.h:2744`): adicionar `LOG_ERROR` com orçamento (primeiros 8 / potências de 2) em `copy_skipped_unordered` mesmo sem `BackStats::Enabled()` (branch `[[unlikely]]`, custo zero no caminho comum). |
| `L4-D16` (32.58) | **aceito sem ação** | Assunto de `648b357` (153 chars) já publicado; não se reescreve histórico no `dev`. |

#### 2. Aproveitar a obra (`docs/roles/planner.md` 2)

Otimizações já documentadas para esta área (`perf-ledger.md` 6, `findings.md`, `critical-path-study.md` 4):
- **`FRITCHII_ONEF_CARRY_OPS`** (`xFritchx` `one_follower.cpp:386-469`): **entra agora** como porte próprio melhorado (`PD2-CARRY`).
- **`FRITCHII_ONEF_POST_IDLE` (`PD2-WFI`, `1,48 ms/f`)** e **`FRITCHII_ONEF_UNLEND` Mesh (`RT-M1`, `1,42 ms/f`)**: **ficam para o Bloco Crítico 2** (`critical-path-study.md` 6) para manter cada lote isolado e bissectável.
- **`LW-2b` (`-2,5 a -3,5 ms/f`)**, **`C3-E4` (`-3,0 a -4,5 ms/f`)**, **`BC-U2` (`UBO_KEEP`)**: **ficam para o Bloco Crítico 3** (fronteira `F ↔ E` e buffer cache, outra área).
- **`CounterReportAt` sem alocação `std::function` (`perf-ledger.md` 6 item 2, `0,59 ms/f` em `R`)** e **`TC-M1` (`5,14 ms/f` em `R`)**: **ficam para o Bloco Crítico 4** (`R` já faz `17,0 ms/f`, fora do gargalo até `E` cair abaixo de `18 ms/f`).
- **Itens fora do caminho crítico** (`CPUCore_0`, `VulkanWorker`, sítios de `CatchUpRender` já zerados): **não se aplicam** (Protocolo Anti-Ciclo, `critical-path-study.md` 6).

#### 3. Desenho dos 4 commits do Bloco Crítico 1

##### Commit 0 — `BC1-0` (mecânica): higiene de 32.58–32.59 (`L4-D18`, `L4-D19`, `AUD-D8`)
- `render_view.h`: declarar `enum class SealCause` e `enum class OtherWait` (com `EngineGate` / `"engine gate"` no lugar de `ProgressCap`) **antes** de `CheckSnapshot` e `CheckCounters`; substituir os 4 literais `5` por `static_cast<std::size_t>(...::Count)`.
- `back_thread_stats.cpp:301`: calcular `seal_alarm` iterando `0..SealCause::Count` com `SealOnRenderIsDefect`.
- `buffer_cache.h:2744`: emitir `LOG_ERROR` com orçamento (primeiros 8 e potências de 2) quando `RecordListedPageCopies` pular produtor sob `unordered`, independente de `BackStats::Enabled()`.
- Atualizar `src/tests/video_core/render_view.cpp` para `"engine gate"`.

##### Commit 1 — `PD2-SYNC-DIRTY` (contrato): pular `SyncViewEngine` e `SamplesPressure` redundantes em `CatchUpRender` + `L4-D14`/`L4-D15`/`L4-D17`
- **Problema verificado (`824fb44e` perfil CPU `GPUBack`, `vk_rasterizer.cpp:1339-1368`):** `AccelerateInlineToMemory` (engine `Upload`, sem tocar `Maxwell3D`) chama `CatchUpRender(BlitCopy)` em rajadas com `R` já em dia, queimando **`4,69%` de `E` (`1,70 ms/f`)**: `2,32%` em `RenderViewState::Fill` (`0,85%` em `Pack<3584>` varrendo 56 `u64` vazios), `0,85%` em `SamplesPressure(false)` e `0,81%` em `ApplyViewUpdate` (`0,55%` `memcpy`).
- **Mecanismo (exato, zero relaxamento):**
  1. **Fast-path em `RenderView::Pack` (`render_view.h:218`):** se `!seed && written.Count() == 0`, preenche `out.count = 0; out.overflow = false; out.seed = false; out.raised = {};` e retorna sem varrer nem zerar `written.bits` (448 B).
  2. **Guarda exata de `SyncViewEngine`:**
     - Em `Maxwell3D` (`maxwell_3d.h`, `maxwell_3d.cpp`): contador `u64 view_epoch{1}` incrementado em toda entrada que pode mutar qualquer campo lido por `RenderViewState::Fill` (`CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite`, `NoteHleMacroFields` e `ProcessDirtyRegisters`).
     - Em `render_view.h`: função pura `constexpr bool ShouldSyncView(bool r_was_caught_up, bool synced_at_catchup, bool same_bound, bool same_epoch, bool need_seed, bool hle_writing, std::size_t written_count, bool any_forwarded_flag) noexcept`: só retorna `false` quando **todas** as condições garantem que `bound` não mudou desde o último `SyncViewEngine()` feito com `R` em dia (`r_was_caught_up && synced_at_catchup && same_bound && same_epoch && !need_seed && !hle_writing && written_count == 0 && !any_forwarded_flag`).
     - Em `RenderViewState`: guarda `synced_at_catchup`, `synced_bound`, `synced_epoch`. Seta `synced_at_catchup = true` ao fim de `SyncViewEngine()` (com `R` em dia); limpa para `false` em `AttachViewEngine`, `TryPostDraw`, `EndPostedPacket` e `LendDraw`.
     - Em `CatchUpRender` (`vk_rasterizer.cpp:1343`): passa `was_caught_up` (medido antes do `WaitPlayedSlept`); se `ShouldSyncView(...)` for `false`, pula `SyncViewEngine()` e conta `RV::checks.sync_view_skipped` (sob `BackStats::Enabled()`). Nota: `state_tracker` já aponta para `v.engine->dirty.flags` (`vk_rasterizer.cpp:1388`), e qualquer flag encaminhada levantada em `bound->dirty.flags` é pega por `any_forwarded_flag`.
  3. **Refresh preguiçoso do `SamplesPostBudget` + `L4-D14`/`L4-D15`/`L4-D17`:**
     - `SamplesPostBudget` ganha `bool needs_refresh{false}` e `void MarkCaughtUp() noexcept { valid = true; needs_refresh = true; }`.
     - `CatchUpRender` chama `samples_budget.MarkCaughtUp()` em vez de `samples_budget.Refresh(query_cache_runtime.SamplesPressure(false))` (0 chamadas a `SamplesPressure` em rajadas de `AccelerateInlineToMemory`).
     - `RefreshIfCaughtUp(bool caught_up, Pressure&& pressure)` (sem parâmetro `with_regions` — sempre `true`, opção (a) de `L4-D17`!): se `valid && caught_up`, chama `Refresh(pressure(true))` (que limpa `needs_refresh = false`). Se `!valid || needs_refresh` (invariante defensivo caso chegue com `!caught_up`), `TryReserve*` retorna `false`.
     - Deduplicação (`L4-D15`): em `SamplesPostBudget::TryReserveQuery` (`render_view.h:1104`) e `SamplesStreamer::Pressure` (`vk_query_cache.cpp:221`), ignorar `{address, width}` já presente em `regions[0..region_count)`.
     - Contador `samples_reports_no_packet` (reports aceitos em `TryReserveQuery` sem gastar pacote) impresso em `FormatSamplesSeals` (`L4-D17`: `reports without packet X/Y`).
- **O que não muda:** nenhuma mudança fora de `render_thread=on`; invariante de `32.7`/`L4-1` preservada.
- **Testes e mutantes:** `render_view.cpp` (todos os ramos de `ShouldSyncView`, `Pack` vazio sem tocar `bits`, `MarkCaughtUp` + `needs_refresh` com `caught_up` falso, deduplicação de 65+ reports iguais, `L4-D17` `Draw → Report` sem perder regiões, teste diferencial de 40 seeds).

##### Commit 2 — `PD2-RT-MEMO` (localizada): cache por geração em `NoteRenderTargets` + `RenderTargetKey` enxuto
- **Problema verificado (`824fb44e` perfil CPU `GPUBack` + `103343` log, `vk_rasterizer.cpp:521-620`):** `NoteRenderTargets` consome **`3,38%` de `E` (`1,23 ms/f`)**: `2,55%` em `GetSubmappedRange` + `MarkRenderTarget` nos **`2.403/s` misses** (`3.462 segmentos/s`) quando o jogo alterna entre conjuntos de RTs já marcados na mesma `CommandMapGeneration()`, e `0,62%` em `memcmp` nos 8 slots de `regs.rt` durante os `~58.000/s` hits.
- **Mecanismo (exato, zero relaxamento — `Marks::MarkRenderTarget` é sticky por página de dispositivo):**
  1. Em `render_pages.h`: classe pura `MarkedRangeCache` (64 entradas, endereçamento direto por hash de `(memory, gpu_addr, size)`, ~1,5 KiB no L1) associada a `uint64_t generation`. `Prepare(generation)` zera a tabela só quando `generation` muda; `Contains(memory, addr, size)` verifica hit; `Insert(memory, addr, size)` registra faixa já marcada.
  2. Em `PostedDraws::NoteRenderTargets` (`vk_rasterizer.cpp:554`):
     - No caminho rápido (`rt_key.Matches`), `RenderTargetKey::Matches` compara primeiro `rt_control`, `zeta_enable`, `msaa`, depois só `regs.rt[0..min(rt_control.count, NumRenderTargets))` e só `zeta`/`zeta_size` se `zeta_enable != 0` (`Take` copia o mesmo conjunto ativo).
     - No miss do `rt_key`, chama `rt_cache.Prepare(generation)`. Para cada RT ativo e Zeta, se `rt_cache.Contains(&memory, addr, size)`, pula `GetSubmappedRange` e `MarkRenderTarget` (conta `rt_mark_range_hits` sob `BackStats`). Faixas traduzidas são acumuladas num array local de até 9 entradas (`pending_ranges`) e só inseridas em `rt_cache` **após** `!uncertain && RP::GuardStable(generation, memory.CommandMapGeneration())` — garantindo que nenhum remap concorrente polua o cache da geração!
- **O que não muda:** semântica de `macro_query_reads=stale` e `rt_marking_uncertain` (qualquer faixa incerta ou remap continua marcando `rt_marking_uncertain = true` sem inserir no cache).
- **Testes e mutantes:** `render_view.cpp` (`[render-pages]`): hit, miss, colisão, invalidação ao mudar `generation`, não-inserção quando `GuardStable` falha.

##### Commit 3 — `PD2-CARRY` (contrato): `CounterReset` e `CounterReport` carregados no próximo pacote (porte próprio melhorado de `xFritchx` `FRITCHII_ONEF_CARRY_OPS`)
- **Problema verificado (`103343` + perfil `824fb44e`):** `CounterReset` (`54,3k/s`) e `CounterReport` (`54,7k/s`) consomem `109k/s` dos `172,5k/s` pacotes no anel de 64 slots (`64%` do anel), causando `32,3 ms/s` (`1,52 ms/f`) de `Park` em `packet slot` + `draw slot`, mais `2,21%` de `E` em `RenderViewState::Fill` e `1,86%` de `R` em `ApplyViewUpdate`, embora nenhuma das duas operações leia `view_engine` (`query_cache.h:227-340`, verificado).
- **Melhoria sobre `xFritchx` (`one_follower.cpp:386-469`):** em vez de buffer de bytes não tipados + ponteiros de função + duplo `memcpy`, usamos fila tipada pura `RenderView::CarriedQueue<8>` em `render_view.h` com `CarriedOp { CarriedKind kind; CarriedQueryArgs query; }` por valor em `PostedSlot`.
- **Contrato completo de bordas e invariantes:**
  1. **Quem viaja:** apenas `TryPostReset` (`QueryType::ZPassPixelCount64`) e `TryPostQuery` (`ZPassPixelCount64` filtrado por `RV::PostsQuery`). Ambos continuam validando `samples_budget.TryReserve*` e (para `Query`) chamando `posted_draws->marks.MarkQuery(device_addr, has_timestamp ? 16 : sizeof(u32))` **no momento do aceite em `E`** (preserva `32.7`/`L4-1` e `PD2-E5-B1`).
  2. **`HasUnplayedWork()` (invariante crítico de `SamplesPostBudget` e `GuardStreamWrite`):**
     - Definir `bool HasUnplayedWork() const noexcept { return !render_thread->CaughtUp() || !posted_draws->pending_carried.Empty(); }`.
     - Todas as chamadas a `samples_budget.TryReserve*` passam **`!HasUnplayedWork()`** como `caught_up` (se `pending_carried` não está vazio, `query_cache` ainda não executou essas ops, logo `RefreshIfCaughtUp` **não** pode sobrescrever as reservas já descontadas no orçamento!).
     - `GuardStreamWrite` (`vk_rasterizer.cpp:1480`) testa `!HasUnplayedWork()` em vez de `render_thread->CaughtUp()`: se um `Query` está em `pending_carried` numa página em que `E` vai escrever, a guarda **não** escapa cedo; ao dar `catch_up()` ou `remap_retry()`, após `WaitPlayed(Posted())`, chama `DrainCarriedOnEngine()` para que o report seja registrado antes de a escrita aterrissar (`PD2-E5-B1`).
  3. **Transporte e ordem em `R`:**
     - `TryPostDraw` e `EndPostedPacket` transferem `pending_carried` para `slot.carried` **somente depois** de todos os retornos antecipados (`return false`), imediatamente antes de `render_thread->Post(...)`.
     - Em `PlayDraw` e `PlayOutsideDraw`: `PlayCarried(slot)` executa `slot.carried[0..carried_count)` em ordem FIFO **antes** do corpo do pacote (`PrepareCounter`, `ClearOn`, etc.), com `RP::playing_packet = slot.number` e dentro de `RenderCap::Played`.
     - Novo `PacketKind::CarriedOnly` (usado só quando `pending_carried.Full()` ou em `FlushCarriedBeforeConsumed`): **não** chama `RenderViewState::Fill` em `E` nem `ApplyViewUpdate` em `R`, mas executa `PlayCarried(slot)` e `MaybeSubmitAfterPlay(slot.number)`.
  4. **Drenagem em `E` (`DrainCarriedOnEngine()`):**
     - Em `CatchUpRender` (`vk_rasterizer.cpp:1339`), após `WaitPlayedSlept(Posted())` (agora `R` está parado): se `!pending_carried.Empty()`, `E` executa `pending_carried` em ordem FIFO diretamente em `E` (zero pacote extra, zero wakeup de `R`!) **antes** de `samples_budget.MarkCaughtUp()` e **antes** de `capped_ticks.Advance(...)`.
     - Em `GateOnEngine` (`vk_rasterizer.cpp:1412`): após `WaitPlayed` (ou se `!pending_carried.Empty()`), chama `DrainCarriedOnEngine()` antes de `FlushPending`.
     - `BindChannel` e destrutor já passam por `CatchUpRender`.
  5. **Fronteira `E → Front` (`GpuSplit::StoreConsumed`):**
     - Hook estático `RenderThread::flush_carried_hook` em `render_thread.h` (mesmo padrão de `front_drain_hook`, instalado/removido em `vk_rasterizer.cpp:748, 947`), chamado por `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`) **antes** de `consumed.store(position, std::memory_order_seq_cst)`.
     - Se `pending_carried.Empty()`, retorna em 1 ramo; senão posta `PacketKind::CarriedOnly` para `R`, garantindo que `WaitForRenderAtDrain()` (`gpu_split.cpp:345, 372, 412`) sempre execute todas as carried ops antes de retornar à Frente.
  6. **Contadores (`Render thread` line):** `carried ops` (`in draws`, `in clears`, `in other`, `alone`, `drained on E`) sob `BackStats::Enabled()`.
- **Testes e mutantes:** `render_view.cpp` (`CarriedQueue` FIFO/cheio/limpeza, `HasUnplayedWork` impedindo `RefreshIfCaughtUp` prematuro, teste diferencial estendido do `Ledger` com ops carregadas + drenagem em `E` + `CarriedOnly`), `msvc-check`.
- **Só o Windows confirma:** queda de `E waited for R` (`packet slot` + `draw slot` de `32,3 ms/s` → ~`0`), queda de `rt_mark_calls` (`2.403/s` → ~`0/s` em regime), `sync_view_skipped > 0`, `samples seals` com `full/slices/reset/other == 0`, e ganho líquido de FPS no Combo (`render_thread=on`) na sacada do Ocarina.

<!-- moved from docs/draw-path-plan.md -->

### 32.56 Relato: Lote 4, `L4-0` e `L4-1` (codador, 2026-11-21; `4cba9f81..648b357c`: L4-0 `15f27518`, L4-1 `648b357c`)

```text
Item: L4-0, L4-1 (32.49 com os deltas 32.53 e 32.57, L4-D10..D13). Commits: 2 de código (L4-0, L4-1). Relato: `draw-path-plan.md` 32.56.
Harnesses: frame-stats-harness: 455 casos / 899664 asserções, O2 + TSan + ASan/UBSan; back-stats-harness: 38 casos; query-segments-harness: 36 + 13 casos (sample_segments.h).
Mutações: render-view l40 6 de 6, l41 15 de 15 (com "cruzamento ignorado", "refresh removido", "caught_up fixo em false", "consulta sem regiões"), budget antigos 6 de 6; controle 0 de N.
msvc-check: 9 arquivos, 7 checados, 2 não checados (vk_rasterizer.{cpp,h}: libavcodec), 0 achados.
Não compilou na nuvem: vk_rasterizer.{cpp,h} (revisados à mão: aliases e ordem de declaração), vk_query_cache.cpp só por sintaxe, back_thread_stats.cpp fora do harness.
Só o Windows confirma: a linha `E waited for R (spin + sleep, ms/s) by site` e o balde `post entry`; `samples seals in a posted packet` com só `cross` acima de 0; a queda de `run on E for samples room` e do site `query`.
Custo esperado: L4-0 só com stats (dois `Stamp()` por espera); L4-1 por report postado (busca em até 64 regiões) e um refresh dos contadores quando o R está em dia (a cópia das regiões só no report, L4-D12).
Lacunas locais decididas: ver abaixo.
Parei por: fim da entrega.
```

- `L4-0`: os sites "outros" são `packet slot` (`BeginPostedPacket`), `draw slot` (`TryPostDraw`), `progress cap`, `stream guard` (as duas esperas do `GuardStreamWrite`) e `parked for lent body` (`LendDraw`, o corpo incluído). O tempo é medido por `RenderView::WaitSpan`, puro, testado com relógio de teste. A linha sai pela `FormatWaits` (frame-stats); o `back-stats-harness` ganhou o caso do balde `post entry` na linha de spans e o `static_assert` de nome não nulo (L4-D13).
- `L4-1`: os `TryReserve*` recebem `caught_up` e a fonte; o `CatchUpRender` refresca sem regiões (L4-D12), e o primeiro report com o R em dia recarrega com elas. Regiões desconhecidas ou transbordo: todo report gasta pacote, como antes. A linha `Refresh` que zerava `region_count` sem regiões saiu (código morto: a pressão sem regiões já traz 0); mutante equivalente descartado.
- Seles no R por causa (L4-D10): `CheckpointFor` nos 5 sítios (`Prepare` → `slices`, banco → `other`, `ResetTail` → `reset`, `PrepareReport` → `full` ou `cross`, `Presync` → `other`); log de até 8 nas causas que valem 0; alarme da linha `Render thread` se alguma delas passar de 0.
- O teste diferencial roda o `Ledger` real com o lado do R como o streamer o usa, sem GPU (nada retira salvo quando o teste manda): 40 seeds × 3.000 operações, anel inicial com 2 a 6 vagas, tails de até 70 regiões; nenhum drain e `InFlight() < MaxPackets` após cada operação aceita; mais de 1.000 reports aceitos sem gastar pacote.
- Falha de forma: o assunto de `648b357c` tem 153 caracteres (limite 150; `docs_check --commits` acusa); já publicado, não reescrito.
- Surpresa: `ring_publish.cpp:181` (`idle_publishes > 0`, modo `back-idle`) falhou uma vez no build ASan e passou em duas repetições; depende do agendamento das threads, preexistente.


<!-- moved from docs/draw-path-plan.md -->

### 32.62 Desenho fechado do Bloco Crítico 1 (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`) e delta de `BC1-B1` (`PD2-CARRY`) (planejador, 2026-11-21; sobre `19944ab`, substitui o rascunho `32.60` no registro)

**Estado:** `BC1-0`, `PD2-SYNC-DIRTY` e `PD2-RT-MEMO` **fechados** (aprovados em `32.61`, com todos os `[D]` incorporados); `PD2-CARRY` **delta único** sobre `BC1-B1` para o revisor confirmar antes de o lote ir ao codador. Decisões dos `[D]` de `32.58`/`32.59` e levantamento "Aproveitar a obra" mantidos conforme `32.60` (registro).

#### 1. Fechamento de `BC1-B1` e dos `[D]` de `32.61` (todos verificados no código / log `103343`)

| Item | Decisão | Motivo e grau |
| --- | --- | --- |
| **[B] `BC1-B1`** (`PD2-CARRY`) | **aceito — drenagem incondicional em `CatchUpRender`** | Verificado (`vk_rasterizer.cpp:1317, 1339`): `if (!posted_draws->pending_carried.Empty()) { DrainCarriedOnEngine(); }` roda **incondicionalmente** dentro de `if (render_thread_on)` (fora de `if (!render_thread->CaughtUp())`), **antes** de `samples_budget.MarkCaughtUp()` e de `capped_ticks.Advance(...)`. Com ou sem espera, `R` está parado ali, garantindo ordem FIFO antes de `LendDraw`/`TryPost*` recusado e evitando recusa em cascata no orçamento. **Teste + mutante obrigatórios:** op carregada aceita com `R` em dia + `LendDraw`/catch-up verificando que a op executou antes do corpo emprestado e o próximo `TryReserve*` aceita; mutante movendo a drenagem para dentro de `if (!was_caught_up)` deve falhar. |
| `BC1-D1` (`PD2-CARRY`) | **aceito** | No gancho `FlushCarriedBeforeConsumed()` antes de `GpuSplit::StoreConsumed`: se `render_thread->CaughtUp()`, chamar `DrainCarriedOnEngine()` + `samples_budget.MarkCaughtUp()` (zero pacote); só postar `CarriedOnly` se `!CaughtUp()`. Conferir o contador `alone` na próxima rodada Windows. |
| `BC1-D2` (`PD2-CARRY`) | **aceito** | Tabela explícita dos 9 leitores de `CaughtUp()` em `vk_rasterizer.cpp` fechada abaixo (seção 2.4). |
| `BC1-D3` (`PD2-SYNC-DIRTY`) | **aceito** | Medido em `103343`: `fragment barriers posted 1.611–1.652/s`, `fast end posted 0/s`. Sem refrescar antes de `BeginPostedPacket`, um `FragmentBarrier` após `CatchUpRender` deixaria `needs_refresh = true` com `!CaughtUp()`. Solução: em `BeginPostedPacket` (`vk_rasterizer.cpp:1796`), se `samples_budget.NeedsRefresh()`, chamar `samples_budget.RefreshIfCaughtUp(caught_up, SamplesPressureSource())` (custo: 1 ramo `bool` quando `false`). Teste unitário em `render_view.cpp` cobrindo `MarkCaughtUp` → pacote fora do orçamento → `TryReserve*`. |
| `BC1-D4` (`PD2-SYNC-DIRTY`) | **aceito** | Documentado no fechamento: para `regs`, `written_count == 0` já cobre `ProcessDirtyRegisters`; `view_epoch` cobre especificamente as mutações fora de `written_words` lidas por `Fill`: caminhos especiais de `CallMultiMethod` (`ProcessInlineIndexMultiData`, const buffer), `state.shader_stages` (`ProcessCBBind`), `draw_manager.draw_state`, `engine_state` (macros HLE) e `SetConditionState`. |
| `BC1-D5` (`PD2-CARRY`) | **aceito** | Justificativa de `kMaxCarried = 8`: com `~109k ops/s` (`~1,83` ops/draw), o comum entre draws é 2 ops (`Reset`+`Report`) e rajadas sem draw chegam a 4–6 ops; 8 cobre rajadas sem `CarriedOnly` e no pior caso sem draws corta `109k/s` para `≤ 13,6k/s`. Custo de memória: `~32 B × 8 = 256 B/slot` (`16 KiB` no anel de 64 slots). |
| `BC1-D6` (`PD2-RT-MEMO`) | **aceito** | `MarkedRangeCache` reporta `Hit | MissCold | MissCollision` (e `Prepare` reporta reset de geração) para contar separadamente `rt_mark_range_hits`, `rt_mark_range_gen_resets` e `rt_mark_range_collisions` (sob `BackStats::Enabled()`), permitindo calibrar 64 vs. 32/128 entradas. |

#### 2. Especificação fechada dos 4 commits (fonte única para o codador)

##### 2.1 Commit 0 — `BC1-0` (mecânica, aprovado)
- `render_view.h`: mover `enum class SealCause` e `enum class OtherWait` (renomeando `ProgressCap` → `EngineGate`, texto `"engine gate"`) acima de `CheckSnapshot`/`CheckCounters`; trocar os 4 literais `5` por `static_cast<std::size_t>(...::Count)`.
- `back_thread_stats.cpp:301`: `seal_alarm` iterando `0..SealCause::Count` com `SealOnRenderIsDefect`.
- `buffer_cache.h:2744`: `LOG_ERROR` com orçamento (primeiros 8 e potências de 2) em `copy_skipped_unordered` independente de `BackStats::Enabled()`.
- Atualizar `src/tests/video_core/render_view.cpp` para `"engine gate"`.

##### 2.2 Commit 1 — `PD2-SYNC-DIRTY` (contrato, aprovado)
- `render_view.h`: (1) fast-path em `Pack` (`!seed && written.Count() == 0` retorna sem varrer/zerar `written.bits`, preservando `note_open_writer` antes em `PackAtDraw`); (2) predicado puro `ShouldSyncView(r_was_caught_up, synced_at_catchup, same_bound, same_epoch, need_seed, hle_writing, written_count, any_forwarded_flag)`; (3) `SamplesPostBudget`: `MarkCaughtUp()` (`valid = true; needs_refresh = true;`), `NeedsRefresh()`, `RefreshIfCaughtUp(caught_up, pressure)` sempre com `with_regions = true` (`L4-D17` opção (a)), recusa conservadora se `!valid || needs_refresh`, deduplicação de `{address, width}` em `TryReserveQuery` e `SamplesStreamer::Pressure` (`L4-D15`), contador `samples_reports_no_packet` em `FormatSamplesSeals` (`L4-D17`), contador `sync_view_skipped`.
- `maxwell_3d.h`/`.cpp`: `u64 view_epoch{1}` incrementado em `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite`, `NoteHleMacroFields` e `ProcessDirtyRegisters` (papel de `BC1-D4`: cobrir mutações fora de `written_words`).
- `vk_rasterizer.cpp`: `RenderViewState` guarda `synced_at_catchup`/`synced_bound`/`synced_epoch` (limpo em `AttachViewEngine`, `TryPostDraw`, `EndPostedPacket`, `LendDraw`); `CatchUpRender` pula `SyncViewEngine()` quando `!ShouldSyncView(...)` e chama `samples_budget.MarkCaughtUp()`; `BeginPostedPacket` refresca `samples_budget` se `NeedsRefresh()` (`BC1-D3`).
- Testes + mutantes em `render_view.cpp` (`ShouldSyncView`, `Pack` vazio, `MarkCaughtUp` + `BC1-D3` pacote fora do orçamento, deduplicação `L4-D15`, `L4-D17` `Draw → Report`, diferencial 40 seeds).

##### 2.3 Commit 2 — `PD2-RT-MEMO` (localizada, aprovado)
- `render_pages.h`: classe pura `MarkedRangeCache` (64 entradas, endereçamento direto por `(memory, gpu_addr, size)`, ~1,5 KiB no L1) com `Prepare(generation)` (retorna se houve reset), `Lookup(memory, addr, size)` (`Hit | MissCold | MissCollision`) e `Insert(memory, addr, size)`.
- `vk_rasterizer.cpp`: `RenderTargetKey::Matches`/`Take` comparam `rt_control`, `zeta_enable`, `msaa`, depois só `regs.rt[0..min(rt_control.count, NumRenderTargets))` e `zeta`/`zeta_size` se `zeta_enable != 0`. Em `NoteRenderTargets`: no miss do `rt_key`, chama `rt_cache.Prepare(generation)`, pula `GetSubmappedRange`+`MarkRenderTarget` em `Hit`, acumula novas faixas num array local (até 9) e só chama `rt_cache.Insert` **depois** de `!uncertain && GuardStable(generation, memory.CommandMapGeneration())`. Contadores (`BackStats`): `rt_mark_range_hits`, `rt_mark_range_gen_resets`, `rt_mark_range_collisions` (`BC1-D6`).
- Testes + mutantes em `render_view.cpp` (`[render-pages]`: hit, miss frio, colisão, reset por geração, não-inserção sem `GuardStable`).

##### 2.4 Commit 3 — `PD2-CARRY` (contrato, **delta de `BC1-B1` para o revisor**)
- `render_view.h`: fila tipada pura `CarriedQueue<8>` (`CarriedOp { CarriedKind kind; CarriedQueryArgs query; }`; `256 B/slot`, `BC1-D5`), `PacketKind::CarriedOnly`, contadores `carried ops` (`in draws`, `in clears`, `in other`, `alone`, `drained on E`).
- `vk_rasterizer.cpp`: `TryPostReset` e `TryPostQuery` validam `samples_budget.TryReserve*` e `marks.MarkQuery` no aceite; enfileiram em `posted_draws->pending_carried` (se cheio, enviam `CarriedOnly` sem `Fill`/`ApplyViewUpdate`). `TryPostDraw` e `EndPostedPacket` movem `pending_carried` para `slot.carried` somente após todos os `return false`, imediatamente antes de `Post`. Em `R`, `PlayCarried(slot)` roda em FIFO antes do corpo do pacote (`PlayDraw`, `PlayOutsideDraw`; em `CarriedOnly` sem `ApplyViewUpdate`).
- **Tabela fechada dos leitores de `CaughtUp()` em `vk_rasterizer.cpp` (`BC1-D2`):**
  - `HasUnplayedWork()` = `!render_thread->CaughtUp() || !posted_draws->pending_carried.Empty()`.
  - `:1317` (`CatchUpRender`): `CaughtUp()` decide `WaitPlayedSlept`; **depois, incondicionalmente dentro de `if (render_thread_on)` (`BC1-B1`)**, se `!pending_carried.Empty()`, chama `DrainCarriedOnEngine()` **antes** de `samples_budget.MarkCaughtUp()` e de `capped_ticks.Advance(...)`.
  - `:1412` (`GateOnEngine`): `CaughtUp()` decide `WaitPlayed`; depois, incondicionalmente, `DrainCarriedOnEngine()` antes de `FlushPending`.
  - `:1480` (`GuardStreamWrite`): usa `!HasUnplayedWork()`; nos ramos `catch_up()` e `remap_retry()`, chama `DrainCarriedOnEngine()` após `WaitPlayed` (`PD2-E5-B1`).
  - `:1671`, `:1888`, `:1906`, `:1941` (`TryReserveDraw`/`Reset`/`Clear`/`Query`) e `BeginPostedPacket` (`BC1-D3`): passam **`!HasUnplayedWork()`** como `caught_up`.
  - `:1677`, `:1828` (`capped_ticks.Arm`): **mantêm `render_thread->CaughtUp()` cru** (ops carregadas não carimbam ticks no scheduler).
- **Fronteira `E → Front` (`BC1-D1`):** `RenderThread::flush_carried_hook` em `render_thread.h` (mesmo padrão de `front_drain_hook`), chamado em `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`) **antes** de `consumed.store(position, std::memory_order_seq_cst)`. Se `pending_carried.Empty()`, 1 ramo e sai; se `render_thread->CaughtUp()`, chama `DrainCarriedOnEngine()` + `samples_budget.MarkCaughtUp()` (zero pacote); senão posta `PacketKind::CarriedOnly` para `R`.
- **Testes + mutantes (`render_view.cpp`):** `CarriedQueue` FIFO/cheio/limpeza, `HasUnplayedWork` impedindo `RefreshIfCaughtUp`, **teste de `BC1-B1`** (op carregada aceita com `R` em dia + `LendDraw`/catch-up → op executa antes do corpo e próximo `TryReserve*` aceita, com mutante movendo a drenagem para dentro de `if (!was_caught_up)`), teste diferencial do `Ledger` com ops carregadas + drenagem em `E` + `CarriedOnly`.

<!-- moved from docs/draw-path-plan.md -->

### 32.64 Delta de `BC1-B2` (`PD2-CARRY`) sobre `32.63` (planejador, 2026-11-21; sobre `54eafaf`)

**[B] `BC1-B2` aceito e fechado** (vale para `CatchUpRender`, `GateOnEngine`, `GuardStreamWrite` e o gancho `FlushCarriedBeforeConsumed` de `BC1-D1`, pois todos passam por `DrainCarriedOnEngine()`):
1. **Guarda de reentrada + retirada antes de executar (`CarriedQueue::Drain` / `DrainCarriedOnEngine()`):**
   - Se `draining_carried == true` (membro `bool` de `E`), `DrainCarriedOnEngine()` é **no-op explícito** e incrementa `RV::checks.carried_drain_reentries` (sob `BackStats::Enabled()`, impresso junto à linha `carried ops` — nunca em silêncio, `AGENTS.md` 5.1).
   - Caso contrário, levanta `draining_carried = true` (restaurado por `SCOPE_EXIT`), **move/retira a fila inteira para uma cópia local (`const auto ops = std::exchange(pending_carried, {});`, ou retira cada op da fila antes de executá-la)** e só então executa cada op em ordem FIFO. Assim, quando `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` (ou `Drain → SignalFence`) reentra em `DrainCarriedOnEngine()`, a fila já não contém nenhuma op em curso e a guarda encerra a chamada interna imediatamente.
2. **Teste + mutantes obrigatórios (`src/tests/video_core/render_view.cpp`):**
   - Caso de teste em que uma op carregada (em um lote de ≥2 ops) reentra em `Drain(...)` durante a própria execução (simulando `CounterReportAt → SyncOperation → CatchUpRender`): verifica que cada op executa **exatamente uma vez** em ordem FIFO, `carried_drain_reentries` conta cada reentrada e a fila termina vazia.
   - **Mutantes obrigatórios (os dois têm de falhar):** (a) "limpa a fila só depois do laço" e (b) "sem a guarda `draining_carried`".


<!-- moved from docs/draw-path-plan.md -->

### 32.58 Parecer dos diffs de 2026-11-21: `AUD-B1`, `AUD-D1`..`D7`, `L4-0` e `L4-1` sobre `648b357` (revisor, 2026-11-21)

**Veredito:** `aprovado` (Item 1: `138fc34`, `9ccd881`; Item 2: `15f2751`, `648b357`). [B] abertos: nenhum.

- **Conferido (verificado no código):**
  - `AUD-B1` (`138fc34`): `GeometryBindingMemo::NeedsWriteSync` e a chamada em `BufferCache::GeometryBinding` (`buffer_cache.h`) batem com `FindBuffer`/`SynchronizeBufferWrites` (`buffer_cache.h`, `32.53` opção b e `32.57` saída a); resíduo declarado da chamada sem teste automático aceito conforme `32.57`.
  - `AUD-D1`..`D7` (`9ccd881`): todas as sete notas de `32.52`/`32.53` aplicadas; em `RecordListedPageCopies`, pular sob `unordered` após `TakePending()` mantém `entry.writes` adiantado em `ListPageCopies::Table` (`list_page_copies.h`), então `CanUseCopy` devolve `FallbackStale`/`FallbackNew` e nunca serve bytes antigos.
  - `L4-0` (`15f2751`): todos os pontos de espera de E por R em `render_thread=on` cobertos (`LendDraw`, `CatchUpRender`, `GateOnEngine`, `GuardStreamWrite`, `TryPostDraw`, `BeginPostedPacket`); `WaitSpan` não lê o relógio sem contador; `PostEntry` em `DRAW_NAMES` com `static_assert` (`L4-D13`).
  - `L4-1` (`648b357`): invariante de `32.7` preservada; `SamplesPostBudget::MayCross` e `ReportWidth` coincidem com `Ledger::TailCrosses` e `PrepareReport` (`sample_segments.h`, `vk_query_cache.cpp`); `RenderThread::CaughtUp()` usa `memory_order_acquire` (`render_thread.h`), garantindo visibilidade segura do `ledger` e do `Retire()` em `Pressure()`; todos os 5 sítios de `Checkpoint()` passam por `CheckpointFor` com log e alarme nas causas de defeito (`L4-D10`); teste diferencial cobre 40 seeds × 3.000 operações contra o `Ledger` real. A rodada Windows `824fb44` (`critical-path-study.md` 1, medido) confirmou `samples seals in a posted packet` com `full 0, slices 0, reset 0, other 0`, `skipped inside a posted packet or a draw scope` em `0/s` e queda de 57% em `run on E for samples room`.
- **[D] `L4-D14` (`L4-1`, interação de `L4-D12` com o padrão `Draw → Report`):** `TryReserveDraw`/`Clear`/`Reset` com R em dia chamam `RefreshIfCaughtUp(true, pressure, false)`, o que zera `regions_known` (`render_view.h`). Quando E posta o draw e o `CounterReport` chega em seguida com R ainda executando esse draw (`caught_up == false`), `TryReserveQuery` encontra `regions_known == false` e gasta 1 pacote conservadoramente mesmo sem cruzamento (verificado no código; hipótese de que explique parte dos ~800/s `run on E for samples room` que restaram em `824fb44` com `cross 0/s`). Alternativa: preservar o superconjunto em `Refresh(false)` quando o número de reports do tail não subiu, ou aguardar `PD2-CARRY`.
- **[D] `L4-D15` (`L4-1`, duplicatas em `room.regions`):** `TryReserveQuery` (`render_view.h`) e `Pressure(true)` (`vk_query_cache.cpp`) inserem `{address, width}` sem deduplicar; 65 reports repetidos no mesmo endereço marcam `regions_overflow = true` e fazem cada report seguinte gastar 1 pacote (conservador, sem risco de correção; verificado). Alternativa: ignorar `{address, width}` já presente em `regions[0..region_count)`.
- **[D] `AUD-D8` (`AUD-D1`, `copy_skipped_unordered` sem alarme fora de stats):** `RecordListedPageCopies` só conta `copy_skipped_unordered` com `BackStats::Enabled()` e sem `LOG_ERROR` nem alarme na `STATS_LINE` (`buffer_cache.h`, `back_thread_stats.cpp`). Hoje é 0 (`824fb44`/`103534`, medido); se compute ou mesh forem postados no futuro, um `LOG_ERROR` com orçamento ou alarme na linha evita que passe despercebido sem stats.
- **[D] `L4-D16` (forma):** o assunto de `648b357` tem 153 caracteres (limite 150; já registrado em `32.56`).
- **Fora do diff:** nada.

**Rodou:** só leitura dos 4 diffs (`138fc34`, `9ccd881`, `15f2751`, `648b357`) e do código ao redor (`buffer_cache.h`, `list_page_copies.h`, `geometry_binding_memo.h`, `uniform_stream_reuse.h`, `vk_buffer_cache.h`, `render_view.h`, `render_thread.h`, `sample_segments.h`, `vk_query_cache.cpp/h`, `vk_rasterizer.cpp/h`, `back_thread_stats.cpp/h`, `src/tests/video_core/render_view.cpp`). **Não rodou:** harnesses, mutantes e `msvc-check` (já rodados e relatados pelo codador em `32.55` e `32.56`, sem alteração de código); Windows (`824fb44` já rodou para `L4-0`/`L4-1`/`AUD-D1`, falta partida com fences `Accurate` para `AUD-B1`).

<!-- moved from docs/draw-path-plan.md -->

### 32.59 Segunda revisão independente dos diffs de 2026-11-21 (revisor adicional, 2026-11-21; sobre `4e54748`)

Releitura dos quatro diffs (`138fc34`, `9ccd881`, `15f2751`, `648b357`) feita sem partir do 32.58, a pedido do usuário.
**Veredito: concordo com o `aprovado` de 32.58** — reconferi as premissas que decidem e nenhuma caiu. Aqui fica só o
que 32.58 não tem; o que coincide está lá (um fato, um lugar), inclusive a interação de `L4-D12` que os dois acharem
por caminhos diferentes.

**Conferido por conta própria (verificado, não repete 32.58):** a aritmética que mantém a invariante de 32.7 fecha com
os números do código — exigir `reports > Margin` e `slices > Margin` deixa o tail real em `MaxReports - reports_now` e
`MaxSlices - slices_now`, logo `ReportsFull` e `Slices() == MaxSlices` são inalcançáveis no R e só o cruzamento sela
lá; o `report_width` passado em `TryPostQuery` é o `ReportWidth(HasTimeout)` que o `CounterReportAt` usa, 8 ou 4, não
os 16 da marca; o `playing_packet` é `thread_local` (`render_pages.h:158`), então a guarda do `AUD-D1` no E só vê o
`CommandsOpen()`, como pretendido; e o `NULL_BUFFER_ID{0}` é **verdadeiro** em `operator bool`
(`common/slot_vector.h:31`), então o `!= NULL_BUFFER_ID` do `AUD-B1` corrige o `static_cast<bool>` que 32.57 pedia —
fica dito para ninguém "consertar" de volta, já que o predicado puro recebe um `bool` e o teste não distingue.

**[D] `L4-D17` (a alternativa de `L4-D14` não é segura como está).** 32.58 sugere "preservar o superconjunto em
`Refresh(false)` quando o número de reports do tail não subiu". Não serve: um selo no E esvazia o tail e `n` reports
novos o devolvem à mesma contagem com **outras** regiões, e aí o superconjunto velho perde região que o tail real tem
— o cruzamento real deixa de ser cobrado, que é exatamente o que o limite superior existe para impedir. Saídas sãs:
(a) carregar as regiões em **todo** `Refresh` (o desenho original de 32.49); ou (b) o `Ledger` ganhar uma geração de
tail, subida em `AddReport` e em `Seal`, na chave do que foi preservado. Recomendo (a), e o custo é o argumento: o
`SamplesPressure` tem o `std::array<SampleRegion, 64>` por valor, então `Pressure(false)` já zera e copia ~1 KiB a
cada chamada e só poupa o laço de preenchimento — pelo meu teto de 32.50 (registro), ~0,02 ms/quadro contra os
0,8–1,2 ms que o item persegue. Com `cross 0/s` medido em `824fb44`, hoje não se distingue "o superconjunto não
ajuda" de "o superconjunto quase nunca está armado"; pedir também `reports sem pacote / reports` na linha.

**[D] `L4-D18` (`L4-0`, o sítio `progress cap` não é o `ProgressCap`).** O `TimedWait` está na espera de
`RasterizerVulkan::GateOnEngine` (`vk_rasterizer.cpp:1413`); o `ProgressCap` (`:1425`) não tem `WaitPlayed` próprio —
ele alcança por `CatchUpRender(Other)`, que a linha já conta em `catch_up_wait_ticks`. O enumerador, o comentário e o
nome impresso dizem `progress cap`, então a linha que vai escolher o próximo desenho aponta para a função errada. O
tempo medido está certo; é o rótulo. Pedir `engine gate`. **Retirada:** a origem é minha — o `L4-D7` de 32.50
(registro) citou `:1396` como `ProgressCap`, e era o `GateOnEngine`.

**[D] `L4-D19` (arranjos dimensionados por literal e alarme por índice).** `other_wait_ticks` e
`samples_seals_posted` são `std::array<..., 5>` no `CheckSnapshot` e no `CheckCounters` (`render_view.h:1253`, `:1255`,
`:1288`, `:1289`), e `OtherWaitNames`/`SealCauseNames` também usam o literal 5 — os `static_assert` comparam os nomes
com o `Count`, então acrescentar um enumerador **e** o nome passa pelos dois e transborda os contadores (escrita fora
da faixa, em silêncio). Os `enum` estão declarados depois das duas estruturas, que é o que forçou o literal: mover os
`enum` para cima e dimensionar tudo por `Count` fecha. No mesmo espírito, o `seal_alarm`
(`back_thread_stats.cpp:301`) soma os índices 1 a 4 em vez de usar o `SealOnRenderIsDefect`, então reordenar o `enum`
inverte o alarme sem avisar.

**Fora do diff:** nada além do que 32.58 lista. O quadro do topo fica como está (`aprovado` por 32.58); esta seção não
muda estado.

**Rodou:** só leitura dos quatro diffs e do código ao redor, mais os `run.sh` dos harnesses e a lista de corpos do
`extract_hooks.py`. **Não rodou:** harnesses, mutantes e `msvc-check` (rodados e relatados em 32.55 e 32.56, sem
mudança de código desde); Windows. Nada medido; os números de `824fb44` que cito são os de 32.58 e do
`critical-path-study.md`.


<!-- moved from docs/draw-path-plan.md -->

### 32.61 Parecer do desenho do Bloco Crítico 1 (32.60) sobre `d2f8bc8` (revisor, 2026-11-21; rodada única)

**Veredito:** `BC1-0`, `PD2-SYNC-DIRTY` e `PD2-RT-MEMO` **aprovados**; `PD2-CARRY` **bloqueado** por `BC1-B1`.
[B] abertos: **`BC1-B1`**. Os três pontos críticos do pedido foram conferidos no código; dois fecham, o terceiro
(ordenação da drenagem) é o [B].

**[B] `BC1-B1` (`PD2-CARRY`): a drenagem em `CatchUpRender` tem de ser incondicional, não "após o `WaitPlayedSlept`".**
O item 4 diz "em `CatchUpRender`, após `WaitPlayedSlept(Posted())` (agora `R` está parado)", e aquele `WaitPlayedSlept`
está **dentro** do `if (!render_thread->CaughtUp())` (`vk_rasterizer.cpp:1317`). Lido assim, uma entrada de catch-up com
o R **já em dia** — o caso comum logo depois de aceitar uma op carregada — não drena. Duas consequências, as duas
verificadas no código:
1. **Ordem de fluxo quebrada (imagem errada).** `LendDraw` (`:1258`) chama `CatchUpRender(LendDraw)` e em seguida roda o
   corpo no R. Com a fila carregada não vazia e o R em dia, o draw emprestado executa **antes** de um
   `CounterReport`/`CounterReset` aceito antes dele: o report passa a contar as amostras daquele draw. É o oposto do que
   o contrato de `PD2-E5-B1` protege, e o mesmo vale para as recusas de `TryPostClear`/`TryPostQuery`/`TryPostReset`, que
   caem em `CatchUpRender` e rodam no E.
2. **O orçamento recusa tudo.** Com `caught_up = !HasUnplayedWork()` (item 2), a fila não vazia mantém `caught_up`
   falso; como `MarkCaughtUp()` deixou `needs_refresh = true` e o `RefreshIfCaughtUp` só limpa com `caught_up`, todo
   `TryReserve*` cai no ramo "`!valid || needs_refresh` → `false`" até acontecer uma espera de verdade. Draw, clear,
   report e reset passam todos a empréstimo.
**Fecha quando:** o desenho disser que a drenagem roda no bloco `if (render_thread_on)` de `CatchUpRender` sempre que
`!pending_carried.Empty()`, com ou sem espera, **antes** de `MarkCaughtUp()` (o R está parado ali por construção: ou
estava em dia, ou a espera acabou); e um caso de teste em que um draw emprestado depois de uma op carregada executa a
op primeiro, com mutante que mova a drenagem para dentro do ramo da espera.

**Pontos críticos do pedido (verificado, `arquivo:linha`)**
1. **Mutação de `Maxwell3D` fora do `view_epoch` lida por `Fill`: não achei nenhuma.** O que o `Fill`
   (`vk_rasterizer.cpp:233-250`) lê é `regs.reg_array`, `dirty.tables`, `hle_writing`, `dirty.flags`,
   `state.shader_stages`, `draw_manager.draw_state`, `engine_state` e o estado de condição. Os escritores: `regs` só
   pelo funil `ProcessDirtyRegisters` (`maxwell_3d.cpp:515-527`, que já chama `written_words->Note`) e pelas exceções
   declaradas de `PD2-E3-B1` (`NoteDirectWrite`, `:464`, usado em `vk_rasterizer.cpp:4007`; `ApplyQuietMacroWrite`,
   `:458`); `state.shader_stages` só por `ProcessCBBind` (`:873`, despachado em `:587-595`); `engine_state` só pelas
   macros HLE (`macro.cpp:88, 95, 102, 118`), que rodam sob `CallMethod`; `draw_state` só dentro de `draw_manager.cpp`,
   e os índices inline por `ProcessInlineIndexMultiData`, que o `CallMultiMethod` chama **fora** do funil
   (`maxwell_3d.cpp:694-699`) — é exatamente por isso que o `CallMultiMethod` precisa estar na lista. `dirty.tables` é
   escrito em `vk_state_tracker.cpp:243` (montagem do canal), e não importa quando `written_count == 0`, porque só o
   `Pack` o consome. `dirty.flags` e `need_seed` não dependem do epoch: entram como entrada direta do
   `ShouldSyncView`, e como `r_only ⊆ Forwarded`, pular nunca deixa bandeira sem mover.
2. **`Pack` vazio no lugar certo.** O `PackAtDraw` chama `note_open_writer(written)` **antes** do `Pack`
   (`render_view.h:~196`), então avaliar `written.Count() == 0` dentro do `Pack` já vê os campos que
   `NoteHleMacroFields` acabou de anotar. Se o atalho estivesse no `PackAtDraw`, uma macro HLE perderia seus campos.
3. **`HasUnplayedWork()` nos sítios certos, e os que ficam de fora estão corretos.** Varri os nove usos de
   `CaughtUp()` em `vk_rasterizer.cpp`: `:1317` (catch-up, o [B]), `:1412` (`GateOnEngine`), `:1480` (guarda) e os
   quatro `TryReserve*` são os que o desenho troca; sobram `:1677` e `:1828`, os dois `capped_ticks.Arm`. Esses dois
   podem ficar com o `CaughtUp()` cru: o cap fala de selos de tick do E, e uma op carregada não carimba tick nenhum (o
   `MarkQuery` é marca de página). Mas isso tem de estar escrito: ver `BC1-D2`.
4. **`FlushCarriedBeforeConsumed` ordena certo.** O `StoreConsumed` roda no laço da trás, ou seja no E
   (`gpu_split.cpp:723, 727`), então o gancho pode postar; e como ele posta **antes** do `consumed.store(seq_cst)`, a
   Frente só vê `consumed >= position` (`:338, :366`) com o pacote já postado, e o `WaitForRenderAtDrain` seguinte o
   espera. Prender o flush ao `front_waiting` **não** funcionaria (a Frente pode marcar depois do teste), então o
   gancho em todo `StoreConsumed` é a forma certa — com o custo de `BC1-D1`.
5. **`PD2-RT-MEMO` é exato.** `Marks::MarkRenderTarget` é `fetch_or` e nunca limpa (`render_pages.h:81-86`): "a página
   que um dia teve um alvo sempre pede o R em dia". Logo o cache só evita **retraduzir**, e a inserção condicionada a
   `!uncertain && GuardStable` não pode gravar tradução de outra geração. No `RenderTargetKey`, `rt_control` (que
   carrega o `count`) fica no cabeçalho comparado, então encurtar a comparação aos RTs ativos não cria acerto falso.

**[D]**
- **`BC1-D1` (`PD2-CARRY`, o gancho devolve parte do ganho):** com `109k ops/s`, a fila raramente está vazia num
  `StoreConsumed`, e ele é chamado a cada 4096 palavras do anel **e** no fim de cada lote (`gpu_split.cpp:721-727`):
  cada um vira um pacote `CarriedOnly`. Pedir: no gancho, se `render_thread->CaughtUp()`, drenar no E em vez de postar
  (ordem preservada, zero pacote), e postar só com o R atrasado; e ler o contador `alone` antes de fechar o bloco — se
  não for pequeno, o item devolveu o que economizou.
- **`BC1-D2` (`PD2-CARRY`, "em dia" passa a ter dois sentidos):** o desenho troca quatro sítios e deixa dois
  (`capped_ticks.Arm`) sem dizer por quê. Escrever a lista completa dos leitores de `CaughtUp()` com a forma de cada um,
  como o item 2 faz para o orçamento; é o que impede o próximo item de trocar o sítio errado.
- **`BC1-D3` (`PD2-SYNC-DIRTY`, o `needs_refresh` tem um penhasco):** `AcrPath::FastPostEnd`
  (`vk_rasterizer.cpp:3572`) e o `PacketKind::FragmentBarrier` (`:3460`) **postam pacote sem tocar o orçamento**. Depois
  de um catch-up (`MarkCaughtUp`, `needs_refresh = true`), um deles posta, o R fica atrasado, e o próximo `TryReserve*`
  chega com `caught_up == false` e `needs_refresh` ainda em pé: recusa, com `samples_budget_refused` e um catch-up por
  operação até o próximo alcance — o custo que o bloco quer cortar. Pedir: `if (needs_refresh && CaughtUp())` refrescar
  no `BeginPostedPacket`, ou as duas vias refrescarem; e as taxas de `acr_fast_posted` e `posted_fragment_barriers` do
  log que já existe, antes de o codador começar. Não é [B] porque a recusa é conservadora e se cura no alcance
  seguinte.
- **`BC1-D4` (`PD2-SYNC-DIRTY`, o que o epoch realmente carrega):** para `regs` o epoch é redundante — o
  `written_count == 0` do próprio `ShouldSyncView` já cobre o funil. O epoch só é indispensável onde o `written` não
  chega: os caminhos especiais do `CallMultiMethod` (índice inline, const buffer) e o `engine_state` das macros HLE.
  Dizer isso no desenho, senão o próximo leitor apaga os `bump` "redundantes" ou acrescenta outros sem critério.
- **`BC1-D5` (`PD2-CARRY`, por que 8):** `CarriedQueue<8>` não traz justificativa. Com `109k ops/s` e 8 por pacote são
  ~13,6k pacotes/s no lugar de 109k; dizer isso e o custo do slot, para o A/B ter alvo.
- **`BC1-D6` (`PD2-RT-MEMO`, o cache sem medida própria):** `rt_mark_range_hits` só conta acerto. Pedir também o miss
  por colisão, separado do miss por geração nova: sem isso, 64 entradas com endereçamento direto não se justificam
  contra 32 ou 128.

**Fora do diff:** nada. **Classes:** confiro as de 32.60 (`BC1-0` mecânica, `PD2-RT-MEMO` localizada, as outras duas
contrato).

**Rodou:** só leitura — 32.60, `vk_rasterizer.cpp` (`Fill`, `ApplyViewUpdate`, `SyncViewEngine`, `CatchUpRender`,
`GateOnEngine`, `GuardStreamWrite`, `TryPost*`, ACR), `render_view.h` (`Pack`, `PackAtDraw`, `SamplesPostBudget`),
`render_pages.h` (`Marks`, `PoolMarks`), `maxwell_3d.cpp/h` (funil, `CallMultiMethod`, `ProcessCBBind`), `macro.cpp`,
`draw_manager.cpp`, `gpu_split.cpp` (`StoreConsumed`, os drenos), `vk_state_tracker.cpp`. **Não rodou:** harness,
mutantes, `msvc-check` (não há código); Windows. Nada medido: os números de 32.60 são do perfil de `824fb44e`, que não
reconferi.


<!-- moved from docs/draw-path-plan.md -->

### 32.63 Parecer do delta de `BC1-B1` (32.62) sobre `bb3a10c` (revisor, 2026-11-21; rodada única)

**Veredito:** **`BC1-B1` fechado.** Mas o próprio mecanismo que o fecha abre um [B] novo no mesmo item, achado nesta
leitura: **`BC1-B2`** (tardio, mesmo ciclo de delta). **Liberados ao codador agora: commits 0, 1 e 2** (`BC1-0`,
`PD2-SYNC-DIRTY`, `PD2-RT-MEMO`), aprovados em 32.61 e inalterados no fechamento, com os `[D]` incorporados.
**Commit 3 (`PD2-CARRY`) espera um delta de uma linha.** [B] abertos: `BC1-B2`.

**`BC1-B1`: fechado.** As duas coisas que pedi estão lá, nos dois lugares (seção 1 e 2.4): a drenagem roda
incondicionalmente dentro do `if (render_thread_on)`, fora do `if (!CaughtUp())`, antes do `MarkCaughtUp()` e do
`capped_ticks.Advance(...)`; e o teste cobre as duas consequências que motivaram o [B] — a op executa antes do corpo
emprestado e o `TryReserve*` seguinte aceita —, com o mutante que move a drenagem para dentro do ramo da espera. A
ordem escolhida (drenar **antes** do `MarkCaughtUp`) é a certa, e não só aceitável: a drenagem mexe no ledger, então o
`needs_refresh` tem de ser levantado depois dela. O `GateOnEngine` recebeu a mesma forma incondicional, que eu não
havia pedido e é coerente.

**[B] `BC1-B2` (tardio): `DrainCarriedOnEngine()` é reentrante, e como está executaria a mesma op duas vezes.**
Tornar a drenagem incondicional em `CatchUpRender` fecha o `BC1-B1` e, ao mesmo tempo, põe a drenagem no caminho de
volta de toda op carregada. A cadeia, verificada no código:
- `DrainCarriedOnEngine()` → `CounterReportAt` → `impl->rasterizer.SyncOperation(...)` (`query_cache.h:385`) →
  `RasterizerVulkan::SyncOperation` (`vk_rasterizer.cpp:3419-3420`) → `CatchUpRender(SignalFence)` → **drenagem de
  novo**. Em `CatchUpRender` nada barra a reentrada: no E, `OnLender()` é verdadeiro e `CaughtUp()` também (estamos num
  alcance), então o fluxo cai direto no `if (render_thread_on)`.
- O mesmo por outro caminho quando o anel está cheio: `PrepareReport`/`ResetTail` → `Drain()` →
  `rasterizer->SignalFence([]{})` (`vk_query_cache.cpp:600`) → `RasterizerVulkan::SignalFence` (`:3404`) →
  `CatchUpRender(SignalFence)`.
Não é canto raro: **todo** `CounterReport` carregado passa pelo `SyncOperation` no fim do `CounterReportAt`, e o
`CounterReset` passa quando drena. Se a op ainda estiver na fila quando a reentrada acontece, ela executa outra vez —
dois `query id` para um report do jogo, um report a mais no tail (`AddReport`), e o valor que o jogo lê sai errado; no
limite, recursão sem fundo. O desenho não diz nada sobre isso: "`PlayCarried`/`DrainCarriedOnEngine` executa em FIFO"
não fixa se a op sai da fila antes ou depois de executar.
**Fecha quando o desenho disser as duas coisas:** (1) a drenagem **retira a op da fila antes de executá-la**
(`pop`-então-executa, não iterar e limpar no fim); e (2) uma drenagem aninhada é no-op explícito — uma guarda
(`bool draining_carried`, do E) que faz a chamada interna sair sem executar nada, contada sob `BackStats` (nunca em
silêncio, `AGENTS.md` 5.1). Com as duas, a reentrada encontra a fila sem a op em curso e sai. **Teste + mutante:** uma
op carregada cuja execução reentra em `CatchUpRender` (basta o `SyncOperation` do caminho real, ou um `rasterizer`
substituto no harness que chame a drenagem de volta) executa **exatamente uma vez**; mutantes "limpa a fila só no fim"
e "sem a guarda de aninhamento" têm de falhar. Grau: verificado no código (as duas cadeias), sem caso em jogo porque
o código não existe ainda.

**Fora do delta:** nada. Não reconferi o resto de 32.62 — seções 1 (os seis `[D]`) e 2.1 a 2.3 foram aprovadas em
32.61 e o fechamento as transcreve; a `BC1-D1` manda a mesma drenagem para o gancho do `StoreConsumed`, então a guarda
do `BC1-B2` vale lá também.

**Rodou:** só leitura — 32.62, `query_cache.h` (`CounterReportAt`), `vk_query_cache.cpp` (`Drain`), `vk_rasterizer.cpp`
(`CatchUpRender`, `SyncOperation`, `SignalFence`). **Não rodou:** harness, mutantes, `msvc-check` (não há código);
Windows. Nada medido.


<!-- moved from docs/draw-path-plan.md -->

### 32.66 Parecer do fechamento corrigido do Bloco Crítico 1 (32.65) sobre `6bfa777` (revisor, 2026-11-21; rodada única)

**Veredito:** `BC1-B2` **fechado**; `BC1-TRAP-1`, `-2` e `-5` conferem. **Liberados ao codador: commits 0 (`BC1-0`) e 2
(`PD2-RT-MEMO`)**, sem mudança desde 32.63. **Commits 1 (`PD2-SYNC-DIRTY`) e 3 (`PD2-CARRY`) bloqueados** por um [B]
que nasce de `BC1-TRAP-3` com `BC1-TRAP-4`. [B] abertos: **`BC1-B3`**.

**[B] `BC1-B3`: com o TRAP-3, a solidez do orçamento passa a depender de alguém levantar `needs_refresh`, e três
mutações do ledger não levantam.** Até aqui (`L4-1`, no `dev`), o `RefreshIfCaughtUp` reancorava o `room` em toda
operação com o R em dia; era isso que corrigia o defeito preexistente `L4-D1` (selos fora do orçamento deixam
`packets` superestimado), e 32.53 aceitou o `L4-1` por esse motivo. O TRAP-3 troca a reancoragem por "só quando
`needs_refresh`, ou quando a reserva pareceria falhar/gastar pacote" — e o segundo gatilho só dispara quando o `room`
está **baixo**, nunca quando está alto demais. A frase "`room` segue limite inferior matemático estrito do `Ledger`"
vale só se toda mutação do ledger que consome espaço for cobrada pelo orçamento **ou** seguida de `needs_refresh` antes
da próxima reserva. O desenho não enumera essas mutações, e achei três que escapam (verificado):
1. **A Frente sela no ledger do E.** `DmaPusher` faz `split.Drain(DrainSignalSync)` e `rasterizer->SignalFence(...)`
   (`dma_pusher.cpp:372-373`). O `CatchUpRender(SignalFence)` da Frente cai no ramo `!OnLender()` (espera o R e
   **retorna**, `vk_rasterizer.cpp:1295-1302`) e nunca chega ao `MarkCaughtUp`; o `fence_manager.SignalFence` faz
   `CommitAsyncFlushes` → `NotifyWFI` → `Presync`, que sela o tail com report — um pacote que o orçamento do E não
   viu. Quando o E volta, a primeira entrada pode ser um `TryPostDraw` direto, com `needs_refresh` já consumido.
2. **Drenagens de `GateOnEngine` e de `GuardStreamWrite`** (2.4, tabela dos leitores) executam `CounterReportAt`/
   `CounterReset` no E sem `MarkCaughtUp` depois; só a de `CatchUpRender` e a do `FlushCarriedOnBack` têm.
3. **Cercas aninhadas numa drenagem**: com o TRAP-2, o `CatchUpRender` reentrante retorna no topo, então um
   `Drain → SignalFence → Presync` dentro da drenagem também não levanta nada; só fica coberto se a drenagem externa
   veio de `CatchUpRender` ou do `FlushCarriedOnBack`.
**Consequência:** `room.packets` superestimado em um por selo não visto; um report ou draw postado pode achar o anel
cheio no R e **drenar dentro de um pacote postado** — o alarme `samples drains in a posted packet` e o risco de
`PD2-E5-B2` (cerca no buffer cache com o E rodando). O TRAP-4 agrava: restaurar `room.slices = MaxSlices` quando
`!room.tail_has_report` é uma previsão **exata** que sobe o limite (o oposto do "só limites que crescem" de 32.49), e um
`room.tail_has_report` velho faz o R chegar a `Slices() == MaxSlices` e selar por `slices`.
**Fecha com uma destas, dita no desenho:**
- **(a) recomendada, estrutural:** o `SamplesStreamer` conta as mutações do ledger feitas **fora de um pacote postado**
  (`RenderPages::playing_packet == 0`, que já é `thread_local`): `Begin`, `AddZeroing`, `AddReport`, `Seal` e `Reset`
  em `PrepareCounter`/`WriteCounter`/`ResetCounter`/`Presync`. As de pacote postado já estão cobradas e não contam, então
  o ganho do TRAP-3 fica. O `SamplesPressure` leva o valor; o orçamento reancora quando `caught_up` e o contador lido
  (um `u64` atômico relaxado, sem `Retire` nem regiões) difere do da última reancoragem. Cobre a Frente, as três
  drenagens, as cercas aninhadas, os corpos emprestados e o que vier depois, sem lista para manter.
- **(b)** enumerar no desenho todo sítio que muda o ledger fora do orçamento e pôr `MarkCaughtUp` nos três acima, com
  um teste por sítio.
Em qualquer das duas: o diferencial de 40 seeds passa a **injetar mutações estrangeiras** entre as operações (selo de
`Presync`, `AddReport` no E, `Reset` emprestado) e mantém `drains == 0` e `InFlight() < MaxPackets`; mutante que tire a
reancoragem por contador (ou um dos `MarkCaughtUp`) tem de falhar.

**Conferido e fechado (verificado)**
- **`BC1-B2` + TRAP-2:** `Drain` retira tudo para uma cópia local **antes** da primeira op, com guarda restaurada no
  destrutor, e o `CatchUpRender` reentrante sai no topo. As duas cadeias de 32.63 (`SyncOperation` e `Drain →
  SignalFence`) ficam sem dupla execução. Durante a drenagem o R está parado por construção (todo iniciador drena
  depois de uma espera ou com `CaughtUp()`), então pular o corpo do `CatchUpRender` reentrante não deixa o E tocar nada
  do R; o `SyncViewEngine` pulado é seguro porque as duas ops não leem `view_engine` (32.61, item 2 do pedido).
- **TRAP-1 corrige o que eu havia aceitado errado.** Em 32.61 aprovei o gancho em todo `StoreConsumed` como a forma
  certa; a conta de 38.907 lotes/s mostra que ele devolveria o ganho. A troca se sustenta: o `has_pending_carried` é
  gravado com `release` **antes** do `consumed.store(seq_cst)` do lote que o aceitou, e a Frente o lê com `acquire` em
  `WaitForRenderAtDrain` **depois** de ver `consumed >= target`, então não há janela em que a Frente passe com op na
  fila. O E sempre drena ao esvaziar o anel, antes de dormir, então a espera da Frente termina no máximo no próximo
  `StoreConsumed` (4.096 palavras) ou no fim do lote. **Retirada:** a frase de 32.61 (registro) "o gancho em todo
  `StoreConsumed` é a forma certa" caiu pela taxa.
- **TRAP-5:** o funil já alimenta `written_words`, então o `++view_epoch` em `ProcessDirtyRegisters` era redundante.

**[D]**
- **`BC1-D7` (`PD2-CARRY`, a rede de segurança da Frente não vê a fila):** o ramo `!OnLender()` do `CatchUpRender`
  (`:1298`) — a guarda para uma entrada da Frente sem dreno — só faz `WaitForAllPosted()`. Acrescentar o mesmo teste
  de `has_pending_carried` do `WaitForRenderAtDrain`, ou ao menos contá-lo; hoje uma entrada assim passaria com
  report carregado não registrado.
- **`BC1-D8` (`PD2-SYNC-DIRTY`, o TRAP-4 muda o princípio do orçamento):** dizer no desenho que `slices` deixa de ser
  limite que só cresce e por que a previsão de `Discard`/`AlreadyZero` é exata (o `room.tail_has_report` é superconjunto
  do real enquanto o `BC1-B3` valer). O `last_is_zeroing` do `room` cai a `false` num report, e o real não
  (`Ledger::AddReport` não o toca): isso é conservador, e convém o teste afirmá-lo.

**Rodou:** só leitura — 32.65, `critical-path-study.md` 7, `dma_pusher.cpp` (fim de lista, `signal_sync`),
`vk_rasterizer.cpp` (`CatchUpRender`, `SignalFence`, `SyncOperation`), `gpu_split.cpp` (`StoreConsumed`, drenos),
`sample_segments.h` (`ResetTail`, `AddReport`). **Não rodou:** harness, mutantes, `msvc-check` (não há código);
Windows. Nada medido; as taxas citadas são as de 32.65.


<!-- moved from docs/draw-path-plan.md -->

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

<!-- moved from docs/draw-path-plan.md -->

## 29. PD-2 pela fronteira do Fritchii v6: uma thread de render alimentada por draw (planejador, 2026-11-18; desenho por etapas; classe contrato)

**Evidência.** Mesma máquina, sacada: Fritchii `v6.0` 50 FPS com três threads de GPU sobrepostas (frente 18,8 ms, trás
19,3, render 19,3 por quadro); nós 22 a 24 com duas que se revezam (`performance-roadmap.md` 1). Levantamento por
subagente no `xFritchx` `fritchii-v6` (`c36d853`), lido e não rodado; relato em `.git/fritchii-v6-survey.md`, não
versionado. As estimativas de ganho abaixo saem do perfil do v5.8.4 (26.3) e são **hipótese**.

**O que o v6 fez (`one_follower.*`, `vk_one_follower_draw.*`, `vk_mem_stage.*`).** Um estágio novo, `GPURender`, entre a
trás e o worker do Vulkan (que não mudou). **Um pacote por draw** num anel de um produtor e um consumidor; **a trás
corre à frente sem junta por draw**. A trás fica com `FlushCaching`, a busca do pipeline, o lado dos buffers (binds,
uploads e cópias gravados **por valor** num segundo anel) e as palavras de handle de textura. A de render roda o lado
das texturas, o `Configure` (descritores), alvos de render, estado dinâmico, queries e todo `scheduler.Record`, sobre
uma cópia própria dos registradores, conferida contra a engine real. Quando a trás precisa de algo que é da de
render (leitura de volta, invalidação de textura, fence), ela "empresta": estaciona, a de render alcança e roda o
código da trás. Geral, sem teste de título. **Por que PD-1b deu ~1 ms (26.2):** juntava a cada draw.

**Etapas, cada uma desligável e com portão.**

| Etapa | O que entra | Portão |
| --- | --- | --- |
| E1 | lado dos buffers **por valor**, ainda na mesma thread: os `scheduler.Record` do `vk_buffer_cache.cpp` viram comandos num pacote, reproduzidos em ordem logo depois | neutro: imagem igual e quadro dentro de ±1 ms; conferência do pacote contra o caminho direto |
| E2 | a thread de render, com **todo** draw emprestado | mede o preço do salto; nenhum ganho esperado |
| E3 | cópia de registradores da de render, deltas por pacote, conferências que têm de dar 0 | 0 diferenças nos quatro jogos |
| E4 | draws indexados e de arrays deixam de ser emprestados; a trás corre à frente | ganho: 8 a 11 ms da trás (hipótese); se < 3 ms, parar e ler os contadores de empréstimo |
| E5 | clear, query, fence, `wait_for_idle` e dispatch como operações postadas | 2 a 5 ms (hipótese) |

**Contratos.** Produtor único do scheduler (a de render, a partir de E2); dono dos caches: buffers na trás, texturas,
pipelines e queries na de render; W1 por gerenciador, com as invalidações de textura emprestadas até existir carimbo
de página; vida dos buffers presa ao tick do pacote que os usou, não só aos 8 quadros; a frente continua sem
consultar cache. `draw_sides=split` (24.3) já separa os dois lados e é a base; `parallel` (26) sai quando E4 entrar.

**Não se porta:** o remendo "sombras em degraus" (código do jogo, por título). **À parte, exatos e pequenos, depois de
E1:** download da corrida inteira escrita pela GPU numa leitura do jogo (`EXP112`), leitura do relógio sem sair do
código compilado, leituras de volta em fila própria, build por perfil no MSVC.

<!-- moved from docs/draw-path-plan.md -->

### 32.70 Desenho do Bloco Crítico 2 (`RT-M1` e `PD2-WFI`) (planejador, 2026-11-21; sobre `208caa3`, rascunho para revisão em rodada única; rótulo `32.69` reservado ao relato do Bloco Crítico 1)

**Classe:** `RT-M1` `localizada`; `PD2-WFI` `contrato`. **Meta (`critical-path-study.md` 4 e 6):** zerar os dois maiores sítios de `Park` em `E → R` que sobram após o Bloco Crítico 1 — `wait for idle` (`31,6 ms/s` = `1,48 ms/f`, `1.724/s`) e `parked for lent body` / Mesh (`30,2 ms/s` = `1,42 ms/f`, `1.406/s`), somando **`~2,90 ms/f`** de `Park` direto e liberando a sobreposição real `E ‖ R`. Sem mudar nenhum padrão fora de `render_thread=on` (que segue `off`).

**Aproveitar a obra (`docs/roles/planner.md` 2):**
- `FRITCHII_ONEF_UNLEND` Mesh (`RT-M1`) e `FRITCHII_ONEF_POST_IDLE` (`PD2-WFI`): **entram agora** (2 commits independentes).
- `LW-2b`, `C3-E4`, `BC-U2` (`UBO_KEEP`): **ficam para o Bloco Crítico 3** (fronteira `F ↔ E` e `buffer_cache`, outra área).
- `CounterReportAt` sem heap alloc e `TC-M1` (em `R`), `OP_DISPATCH` (compute em `R`): **ficam para o Bloco Crítico 4** (`R` em `17,0 ms/f` só vira gargalo quando `E` cair abaixo de `18 ms/f`).

#### 1. Commit 1 — `RT-M1` (localizada): postar `DrawMesh` em `TryPostDraw`
- **Verificado no código (`vk_graphics_pipeline.cpp:408-457, 2721-2733`):** `is_mesh_pipeline` já configura `split_body = draw_sides_split && ranges_agree && !texture_buffers`, `CaptureHandles` já cobre os estágios Task/Mesh e `ConfigureSplitImpl` já trata `const bool geometry{!is_mesh_pipeline}` (pula `BindHostGeometryBuffers` e vértices/índices/TFB, executa stage buffers em `EHalf` e texturas + replay em `RHalf`). O único bloqueio era `facts.mesh = pipeline->IsMeshPipeline()` em `vk_rasterizer.cpp:1643`.
- **Mecanismo (exato, ~50 linhas):**
  1. `render_view.h` (`DrawFacts` / `Classify`): remover o empréstimo por `facts.mesh` (ou manter `LendReason::Mesh` só para quando o draw de mesh for recusado/não suportado — ver abaixo; manter o enumerador no `LendReason` para compatibilidade de estatísticas).
  2. `vk_rasterizer.cpp` (`TryPostDraw`, `:1610-1656`):
     - `const bool mesh = pipeline->IsMeshPipeline();`
     - Se `mesh`, **zerar `facts.index_conversion = false`** (Mesh não faz conversão de quads nem de 8-bit indices, `vk_rasterizer.cpp:1247`) e **pular** o teste `IsIndirectResetShader()` (como `PrepareDraw:1173`).
     - Calcular `mesh_launch = VideoCommon::MeshDraw::LaunchOf(...)` e `MeshDraw::CheckDraw(device.MeshLimits(), mesh_draw)` exatamente como `PrepareDraw:1143-1158`. Se `refusal != DrawRefusal::None`, retornar `false` (deixa o caminho legado em `PrepareDraw` logar/contar a recusa uma única vez, sem duplicar lógica).
     - No `PostedSlot`: adicionar `bool is_mesh{}; u32 mesh_groups{};`. Gravar `slot.is_mesh = mesh; slot.mesh_groups = mesh_launch.groups;`.
     - Emitir os 3 avisos únicos (`warned_first`, `warned_instanced`, `warned_quads`) e `MeshStats::NoteDraw` em `E` (sob `BackStats::Enabled()`), idêntico a `PrepareDraw:1234-1254`.
  3. `vk_rasterizer.cpp` (`PlayDraw`, `:2033`): quando `slot.is_mesh`, gravar `scheduler.Record([groups = slot.mesh_groups](vk::CommandBuffer cmdbuf) { cmdbuf.DrawMeshTasksEXT(groups, 1, 1); });` no lugar de `Draw`/`DrawIndexed`.
- **O que não muda:** pipelines Mesh sem `UsesSplitBody()` ou com `HasTexelBuffers()` ou com `transform_feedback_enabled` continuam sendo emprestados por `Classify`.
- **Testes e mutantes (`render_view.cpp`):** `Classify` aceita `facts.mesh = true` (inclusive com `quads`/`byte_indices` quando `mesh == true`), mas ainda empresta `mesh + transform_feedback` e `mesh + texel_buffers`.

#### 2. Commit 2 — `PD2-WFI` (contrato): postar `WaitForIdle` com destinos de `SyncWrites` pré-resolvidos em `E` (porte próprio de `FRITCHII_ONEF_POST_IDLE`)
- **Verificado no código (`vk_rasterizer.cpp:3454-3494`, `query_cache.h:443-455`, `fence_manager.h:62-68`, `vk_query_cache.cpp:373-418, 1640-1725`):**
  - `WaitForIdle()` faz apenas: (1) `query_cache.NotifyWFI()`, (2) `RequestOutsideRenderPassOperationContext` + barreira WFI no `scheduler`, (3) `fence_manager.SignalOrdering()` — que no Vulkan (`can_async_check == true`) é **apenas** `std::scoped_lock lock{buffer_cache.mutex}; buffer_cache.AccumulateFlushes();` (pertence a `E`!).
  - O obstáculo de contrato é `QueryCacheRuntime::SyncValues` (`vk_query_cache.cpp:1681`), que trava `buffer_cache.mutex` para chamar `ObtainCPUBuffer` por página de 4 KiB (`DEVICE_PAGESIZE`) sob `FullSynchronize`, e `SamplesStreamer::PresyncWrites()` (`:381`), que sela o tail via `CheckpointFor(SealCause::Other)` se `TailHasReport()`.
- **Mecanismo e invariantes de contrato:**
  1. **Rastreio de páginas pendentes em `E`:** `PostedDraws` guarda `std::vector<DAddr> pending_sync_pages` (páginas de 4 KiB alinhadas dos reports `ZPassPixelCount64` aceitos desde o último `NotifyWFI`, adicionadas **tanto** em `TryPostQuery` **quanto** no caminho legado de `Query` em `E` para `ZPassPixelCount64`; limpas quando `NotifyWFI` roda em `E` ou quando `TryPostWaitForIdle` posta).
  2. **Helper puro `CoalesceSyncPages` (`render_view.h`):** agrupa páginas contíguas `[base, base_end)` exatamente como `vk_query_cache.cpp:1651-1677` (unit-testado e mutado).
  3. **Guarda de elegibilidade em `TryPostWaitForIdle()` (`vk_rasterizer.cpp:3454`):** só posta se **todas** valerem (senão cai no `CatchUpRender(WaitForIdle)` legado):
     - `render_thread_on && render_thread->OnLender() && !render_thread->OnRender()`
     - `!Settings::IsGPUFenceBehaviorAccurate()` (`PD2-E4-B2`: `ObtainCPUBuffer`/`FullSynchronize` não pode esperar `R` sob `buffer_cache.mutex`)
     - `!query_cache_runtime.SamplesCpuOnly()` (evita `scheduler.Finish()` dentro de `PresyncWrites`)
     - `!query_cache_runtime.OtherStreamersHavePendingSync()` (checa `HasPendingSync()` em `Payload`, `TFB`, `PrimitivesSucceeded`, `PrimitivesNeededMinusSucceeded` — todos escritos só em `E`, sem corrida com `R`)
     - `samples_budget.TryReserveWfi(!HasUnplayedWork(), query_cache_runtime.UnbudgetedLedgerMutations(), SamplesPressureSource())`: exige `valid && !needs_refresh && room.packets > Margin`; se `room.tail_has_report`, desconta `--room.packets` (conservador: mantém `slices`/`reports`/`regions` sem subir).
  4. **Resolução dos buffers destino e `SignalOrdering` em `E` (mesma disciplina de `TryPostDraw`, `PD2-E4-B2`/`B3`):**
     - `if (render_thread->CaughtUp()) capped_ticks.Arm(scheduler.CurrentTick());`
     - Abre `submit_gate.BeginPrepare()` (`PrepareScope`) e `slot.cont.commands.Begin(number)`.
     - Sob `std::scoped_lock lock{buffer_cache.mutex}` + `CacheLockMark` + `SetDeferRetireWaits(true)` + `BufferCacheRuntime::DrawCommandsScope`:
       - Se `!pending_sync_pages.empty()`: coalesciona em intervalos `[first, second)` via `CoalesceSyncPages`, chama `buffer_cache.BufferOperations([&] { ... ObtainCPUBuffer(first, size, FullSynchronize, DoNothing) ... })` e grava `{first, second, buffer->Handle(), offset}` em `slot.wfi_targets` (limpando `pending_sync_pages`).
       - Chama `buffer_cache.AccumulateFlushes()` (a metade de buffer do `SignalOrdering`).
     - Posta `PacketKind::WaitForIdle` (transferindo `pending_carried` do Bloco 1 antes de `Post`, **sem** `RenderViewState::Fill`), encerra `PrepareScope` e conta `posted_wfis`.
  5. **Execução em `R` (`PlayOutsideDraw`, `PacketKind::WaitForIdle`):**
     - **Sem** `ApplyViewUpdate`. Dentro de `RP::playing_packet = slot.number` e `RenderCap::Played`:
     - Primeiro roda `PlayCarried(slot)` (ordem FIFO dos reports anteriores ao WFI!), depois `buffer_cache.runtime.ReplayDetached(slot.cont.commands.For(slot.number))` (sobe/prepara os buffers destino antes da cópia!).
     - Instala `thread_local` `t_wfi_sync_targets = slot.wfi_targets` (com `SCOPE_EXIT` limpando) e chama `query_cache.NotifyWFI()`:
       - Em `SamplesStreamer::PresyncWrites()` (`vk_query_cache.cpp:383`): usa `SealCause::Sync` (novo enumerador antes de `Count`, com `SealOnRenderIsDefect(SealCause::Sync) == false` **somente** enquanto `t_wfi_sync_targets` estiver ativo — fora de WFI postado continua defeito!).
       - Em `QueryCacheRuntime::SyncValues` (`vk_query_cache.cpp:1680`): quando `t_wfi_sync_targets` está ativo, resolve cada `[base, base_end)` de `impl->little_cache` pela busca em `t_wfi_sync_targets` **sem travar `buffer_cache.mutex`**. Se algum intervalo não estiver em `t_wfi_sync_targets` (invariante: deve ser 0), emite `LOG_ERROR` com orçamento, incrementa `RV::checks.wfi_sync_target_misses` (alarme na linha `Render thread`) e pula aquela cópia em vez de travar o mutex em `R`.
     - Grava `RequestOutsideRenderPassOperationContext()` + barreira WFI (`SetEvent`/`WaitEvents` ou `PipelineBarrier`), chama `played.Done()` e `MaybeSubmitAfterPlay(slot.number)`. Não chama `SignalOrdering()` (já feito em `E`).
- **Testes e mutantes (`render_view.cpp`):** `CoalesceSyncPages` (contíguo, sobreposto, separado, fora de ordem), `TryReserveWfi` (recusa sem pacote livre; desconta 1 pacote quando `tail_has_report`; aceita sem descontar quando `!tail_has_report`; diferencial de 40 seeds com `WFI` intercalado), `SealOnRenderIsDefect` com `SealCause::Sync`, busca em `PreResolvedSyncTargets` (acerto, sub-faixa contida, miss contado).
- **Só o Windows confirma:** `wait for idle` em `E waited for R` caindo de `31,6 ms/s` → ~`0`, `parked for lent body` (Mesh) caindo de `30,2 ms/s` → ~`0`, `wfi_sync_target_misses == 0`, imagem limpa no Ocarina (sem flash escuro) e ganho líquido de FPS no Combo.


<!-- moved from docs/draw-path-plan.md -->

### 32.71 Parecer do desenho do Bloco Crítico 2 (32.70) sobre `08483bd` (revisor, 2026-11-21)

**Veredito** — `RT-M1` e `PD2-WFI` bloqueados. [B] abertos — `BC2-B1` a `BC2-B5`.

- **[B] `BC2-B1` (`RT-M1`)** — a primeira chamada a `Classify` em `TryPostDraw` (`vk_rasterizer.cpp:1614–1623`)
  recusa quads e índices de 8 bits antes de descobrir se o pipeline é Mesh (`:1640–1643`). O teste isolado de
  `Classify` pode passar com esse desvio ainda ativo. Fecha com a classificação em duas etapas cobrindo arrays com
  quads e índices de 8 bits em Mesh, o empréstimo correspondente para vértices e os limites de Task/Mesh. O teste
  deve falhar se a recusa antecipada voltar e conferir o número de grupos original, sem conversão.
- **[B] `BC2-B2` (`PD2-WFI`)** — falta destacar os comandos para o slot. O destrutor de `DrawCommandsScope`
  chama `EndDrawCommands` (`vk_buffer_cache.cpp:465–488`), e `PlayOutsideDraw` hoje chama `Played::Done()` antes do
  switch (`vk_rasterizer.cpp:1836–1857`). Fecha com slot livre e canal válido antes de preparar, `Detach` explícito,
  descarte seguro na recusa e `Done()` só após replay, cópias e barreira do WFI. Testar slot reciclado e upload
  necessário no WFI, com mutante sem `Detach` e mutante que publica o teto antes da gravação.
- **[B] `BC2-B3` (`PD2-WFI`)** — `ObtainCPUBuffer` entrega a alocação corrente (`buffer_cache.h:472–501`). Uma
  resolução posterior do mesmo WFI pode juntar outra faixa, copiar o buffer antigo e trocar o dono antes de
  `SyncValues`. `BufferOperations` repete a resolução quando há remoção (`buffer_cache_base.h:485–489`), e
  `SyncValues` legado limpa a lista a cada tentativa (`vk_query_cache.cpp:1682–1690`). Fecha publicando só os
  destinos da tentativa estável, preservando ordem e offsets numa junção posterior e garantindo retenção até a
  conclusão Vulkan do uso. `SubmitGate` e `RenderCap` guardam o tick, e a fila de destruição avança por quadro.
  Testar junção na preparação, junção no pacote seguinte e conclusão atrasada.
- **[B] `BC2-B4` (`PD2-WFI`)** — `NotifyWFI` percorre todos os streamers (`query_cache.h:443–454`). Com só
  samples pendentes, `TFBCounterStreamer::SyncWrites` ainda chama `CloseCounter` e limpa `pending_sync`
  (`vk_query_cache.cpp:758–799`). O próximo WFI pode consultar esse vetor em E enquanto R roda o anterior.
  `CloseCounter` lê `transform_feedback_enabled` da view, também ao fechar o render pass (`vk_scheduler.cpp:585–596`).
  Fecha com protocolo sem acesso concorrente ao vetor e estado TFB do ponto certo do stream, inclusive quando
  E muda o registrador entre o último draw e o WFI. Testar dois WFIs com R atrasada e a transição de TFB.
- **[B] `BC2-B5` (`PD2-WFI`)** — a trilha de páginas proposta cobre `Query` legado, mas a outra entrada
  `QueryAtDevice` também chama `CounterReportAt` na recusa (`vk_rasterizer.cpp:2785–2792`). Os chamadores atuais
  dessa entrada passam `Payload`. O contrato deve cobrir toda admissão de samples, inclusive carry drenado em E,
  e a faixa inteira da cópia de 4 ou 8 B (`sample_segments.h:50`). Fecha com cobertura demonstrada antes de postar
  ou caminho legado para a faixa incerta. O miss proposto pula a cópia depois de marcar o report `IsHostSynced`
  (`vk_query_cache.cpp:404–415`). O contador sozinho deixa o consumidor ver o valor velho. Testar mistura de
  report postado e legado, faixa na borda da página e miss injetado sem perda silenciosa do valor.
- **[D] `BC2-D1` (`PD2-WFI`)** — a reserva de um pacote é conservadora se `tail_has_report` continua
  superconjunto e a reancoragem de 32.67 usa `!HasUnplayedWork()`. No diferencial, cobrar o selo real após carry,
  incluindo WFIs consecutivos junto ao limite, e restringir `SealCause::Sync` ao `Presync` do WFI postado.
  Medir recusas de reserva e custo das páginas excedentes por report, além de `Park`, imagem, misses e FPS no
  A/B do Combo contra a base com o Bloco 1. Os números de 32.70 são da rodada anterior ao Bloco 1.

**Rodou** — leitura de 32.70, 32.65/32.67 e dos caminhos citados. **Não rodou** — harnesses, mutantes e
`msvc-check` por ser revisão de desenho. Medida e imagem em jogo dependem do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.73 Parecer do delta de `BC2-B1` a `BC2-B5` (32.72) sobre `3ae999d` (revisor, 2026-11-21)

**Veredito** — `RT-M1` aprovado para o codador. `PD2-WFI` bloqueado. [B] abertos — `BC2-B2`, `BC2-B3`, `BC2-B5`.

- **`BC2-B1` fechado.** As duas etapas em `TryPostDraw` preservam a recusa de vértices e deixam Mesh chegar a
  `LaunchOf` e `CheckDraw` com a contagem original. O teste e o mutante devem passar pela classificação de produção
  nas duas etapas, como pede 32.71 (`vk_rasterizer.cpp:1614–1656`, `mesh_draw.h:219–244`).
- **[B] `BC2-B2` segue aberto pela recuperação após preparar.** Slot, `Detach` e `Played::Done()` foram endereçados.
  `FullSynchronize` consome a marca de CPU suja para gravar o upload (`buffer_cache.h:3125–3161`,
  `memory_tracker_base.h:185–189`), e `CreateBuffer` registra o novo dono após encadear clear e junção
  (`buffer_cache.h:3010–3020`). Descartar comandos depois dessas mutações deixa o caminho legado com um cache que
  já se considera atualizado. Antes do `Detach`, o destrutor do escopo ainda pode tentar replay em E
  (`vk_buffer_cache.cpp:483–490`). Fecha definindo o ponto sem retorno da preparação e o caminho de erro que
  preserva ou restaura os efeitos antes de continuar. Injetar falha após consumir a marca suja e antes de `Post`,
  incluindo antes de `Detach`. Conferir bytes, replay único e ausência de espera por R sob a trava.
- **[B] `BC2-B3` segue aberto pelo último uso do buffer.** Limpar os alvos por tentativa fecha o retry. Para a junção
  posterior, N pode gravar WFI e submeter antes de N+1 ser postado (`vk_rasterizer.cpp:1765–1785`). N+1 grava
  `CopyBuffer(B1 → B2)` em outro tick e retira B1 do cache (`buffer_cache.h:2968–2988`). Liberar B1 quando terminar
  só o tick de N pode destruí-lo enquanto a GPU ainda precisa lê-lo no tick de N+1. Fecha quando a retenção inclui o
  tick real da cópia de junção e todos os WFIs que ainda referenciam a alocação. Testar N e N+1 em submissões
  distintas, conclusão apenas da primeira, e dois WFIs compartilhando o mesmo handle.
- **`BC2-B4` fechado no desenho.** `NotifyWFISamplesOnly` elimina a travessia de `pending_sync` de TFB em R. A
  guarda de atividade cobre o outro caminho, `EndRenderPass → CounterClose(StreamingByteCount)`
  (`vk_scheduler.cpp:585–596`). O teste da transição deve executar esse fechamento com a view defasada e verificar
  que o WFI usa o legado após sincronizá-la. Canal válido deve ser confirmado antes de ler seus registradores.
- **[B] `BC2-B5` segue aberto pela ordem do miss.** O funil e a faixa de 4/8 B fecham a cobertura das admissões.
  Recolocar o report na fila e gravar a barreira permite que o consumidor seguinte em R leia bytes antigos antes
  da próxima sincronização em E. Guardar `shared_ptr<Packet>` também não reserva o slot do snapshot. `Ledger::Retire`
  devolve o índice quando `cpu_done`, `gpu_done` e `published` são verdadeiros (`sample_segments.h:92–94,215–220`),
  e `Checkpoint` reescreve o snapshot desse índice (`vk_query_cache.cpp:491–515`). Fecha com recusa antes da
  publicação quando a cobertura é incerta e tratamento do miss inesperado que impede o avanço com valor antigo.
  Se houver recuperação, preservar snapshot e ordem até concluir o WFI. Injetar miss com consumidor já enfileirado
  e tentativa de reúso do slot. Conferir o valor observado ou interrupção explícita antes do consumidor.

`BC2-D1` incorporado no desenho. A conferência do diferencial e dos contadores fica para a revisão do diff e o A/B.

**Rodou** — leitura do delta e dos caminhos citados. **Não rodou** — harnesses, mutantes e `msvc-check` por ser revisão
de desenho. Jogo e A/B dependem do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.74 Delta final de `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`) sobre `32.73` (planejador, 2026-11-21; sobre `416872f`)

`RT-M1` aprovado em `32.73` (nota de teste de `BC2-B1` e verificação de canal válido de `BC2-B4` incorporadas no pedido ao codador). Abaixo o fechamento dos três `[B]` restantes de `PD2-WFI`:

1. **[B] `BC2-B2` (ponto sem retorno + recuperação sem perda de mutação e sem espera por `R` sob a trava):**
   - **Ponto sem retorno:** todas as checagens de elegibilidade (canal/view válidos, `!Accurate`, `!SamplesCpuOnly`, `!OtherStreamersHavePendingSync`, `!tfb_active`, `!wfi_sync_pages_uncertain`, `TryReserveWfi`, `BeginPostedPacket` com slot livre) terminam **antes** de abrir `DrawCommandsScope` sob `buffer_cache.mutex`. Depois desse ponto não há recusa normal — apenas exceção inesperada.
   - **Caminho de erro (igual à disciplina de `TryPostDraw` `vk_rasterizer.cpp:1722–1732`):** um `SCOPE_EXIT` declarado **dentro** de `DrawCommandsScope` chama `buffer_cache.runtime.DetachDrawCommands(slot.cont.commands)` e marca o escopo como destacado antes do destrutor de `DrawCommandsScope` rodar (impedindo `EndDrawCommands()` em `E` sob a trava). Se `ObtainCPUBuffer` lançar exceção (mesmo após `FullSynchronize` consumir a marca de CPU suja ou `CreateBuffer` registrar novo dono): marca `slot.wfi_prepared = false`, limpa `slot.wfi_targets`, solta `buffer_cache.mutex`, **posta o pacote `PacketKind::WaitForIdle` mesmo assim** (com `slot.wfi_prepared = false`: `R` executa apenas `PlayCarried(slot)` + `ReplayDetached(slot.cont.commands.For(slot.number))` + `played.Done()`, preservando todos os uploads/junções em ordem única sem gravar o WFI), encerra `PrepareScope` e retorna `false` → `WaitForIdle()` chama `CatchUpRender(WaitForIdle)` (destravado!) e executa o WFI legado.
   - **Teste obrigatório (`render_view.cpp`):** injetar falha após consumir a marca de CPU suja e antes de `Post` (inclusive antes do `Detach` normal): conferir bytes preservados, replay único em `R`, e zero espera por `R` sob `CacheLockMark`.
2. **[B] `BC2-B3` (retenção pelo último uso real — tick de `N+1` e todos os WFIs que referenciam o handle):**
   - Em `WfiTargetRetention` (`render_view.h`, ligado a `BufferCacheRuntime::RetainCommandBuffer` em `buffer_cache.h:3538`): cada `VkBuffer` pinado guarda `{ u32 active_wfi_refs; u64 pending_delete_packet; u64 max_gpu_tick; std::optional<Buffer> deleted_buffer; }`.
   - `TryPostWaitForIdle` incrementa `active_wfi_refs` para cada handle em `slot[N].wfi_targets`.
   - Quando `DeleteBuffer` apaga um buffer cujo handle está pinado (`active_wfi_refs > 0`) durante o pacote postado `M` (ex.: junção `CopyBuffer(B1 → B2)` em `N+1`), `RetainCommandBuffer` move o `Buffer` para `deleted_buffer` e registra `pending_delete_packet = M` (ou `0` se apagado em `E` com `R` em dia).
   - Em `R`: ao concluir `SyncValues` do WFI `N`, decrementa `active_wfi_refs` e atualiza `max_gpu_tick = max(max_gpu_tick, scheduler.CurrentTick())`. Ao concluir `ReplayDetached` de qualquer pacote `M` que tinha `pending_delete_packet == M`, zera `pending_delete_packet = 0` e atualiza `max_gpu_tick = max(max_gpu_tick, scheduler.CurrentTick())` (capturando o tick Vulkan real da cópia de junção em `N+1`).
   - `BufferCacheRuntime::TickFrame` só destrói `deleted_buffer` quando **`active_wfi_refs == 0 && pending_delete_packet == 0 && scheduler.IsFree(max_gpu_tick)`**.
   - **Testes obrigatórios:** `N` e `N+1` em submissões Vulkan distintas com conclusão apenas da primeira (`B1` permanece vivo até o tick de `N+1` concluir), dois WFIs compartilhando o mesmo handle (`active_wfi_refs == 2`), e junção durante a preparação.
3. **[B] `BC2-B5` (cobertura incerta recusa antes de postar + interrupção explícita antes de consumidor em miss inesperado):**
   - **Antes de postar:** qualquer admissão de `ZPassPixelCount64` com endereço não mapeado/incerto ou estouro do limite de `pending_sync_pages` levanta `wfi_sync_pages_uncertain = true` (limpo só após `NotifyWFI` legado em `E`); `TryPostWaitForIdle` recusa e vai ao legado enquanto `wfi_sync_pages_uncertain` estiver ativo.
   - **Miss inesperado em `R` (invariante: 0; se ocorrer, nunca avança com valor antigo nem reutiliza o snapshot):**
     - Em `SamplesStreamer::SyncWrites` sob `t_wfi_sync_targets`, se faltar destino: (i) **não** marca `IsHostSynced`; (ii) seta `packet->sync_missed_pin = true` (verificado em `Ledger::Retire`: impede que `Retire` devolva o índice do snapshot para `Checkpoint` sobrescrever!); (iii) emite `LOG_ERROR` com orçamento, incrementa `RV::checks.wfi_sync_target_misses` e levanta `posted_draws->wfi_sync_miss_halt.store(true, release)`; (iv) não grava a barreira WFI.
     - Em `R`, enquanto `wfi_sync_miss_halt` estiver `true`, qualquer pacote consumidor já enfileirado (`PlayDraw` / `PlayOutsideDraw`) **não** grava o consumidor (apenas repete `slot.cont.commands` para não perder uploads e marca `played_failed` / `native_failures`).
     - Em `E`, `TryPostDraw` / `TryPostWaitForIdle` / `TryPostClear` / `TryPostQuery` checam `wfi_sync_miss_halt.load(acquire)`: se `true`, recusam postar e caem em `CatchUpRender`; com `R` parado, `E` executa `query_cache.NotifyWFI()` legado (com o snapshot ainda intacto por `sync_missed_pin`), libera `sync_missed_pin` e limpa `wfi_sync_miss_halt`.
   - **Teste obrigatório:** injetar miss com consumidor já enfileirado + tentativa de `Ledger::Retire`/reúso do slot de snapshot: verificar que o slot do snapshot não é reciclado, o consumidor é interrompido explicitamente antes de ler bytes antigos, e a recuperação em `E` conclui a cópia.


<!-- moved from docs/draw-path-plan.md -->

### 32.75 Parecer do delta de PD2-WFI (32.74) sobre `1a80278` (revisor, 2026-11-21)

**Veredito** — PD2-WFI bloqueado. [B] abertos — `BC2-B2`, `BC2-B3`, `BC2-B5`. RT-M1 segue aprovado em 32.73.

- **[B] `BC2-B2` segue aberto.** Destacar e reproduzir o prefixo preserva as cópias já codificadas. Ainda há
  uma janela entre consumir a marca suja e codificar o upload. `SynchronizeBuffer` consome as marcas antes de
  `UploadMemory` (`buffer_cache.h:3148–3161`, `memory_tracker_base.h:185–189`).
  `RunMappedUpload` pede staging antes de `RecordCopy` (`upload_reorder_flow.h:220–231`). Se a alocação
  falha, o prefixo que R recebe não contém essa cópia e o legado pode encontrar a página limpa. Fecha com
  recuperação também dos efeitos sem comando correspondente, ou interrupção explícita antes da retomada.
  A injeção deve cair entre consumir a marca e gravar a cópia, incluindo falha no staging.
- **[B] `BC2-B3` segue aberto.** Marcar o tick da junção cobre o caso em que ela encontra um ref de WFI ativo.
  Se R gravar N e decrementar o último ref antes de E preparar N+1, `active_wfi_refs == 0` enquanto o tick
  de N segue pendente na GPU. A condição de `RetainCommandBuffer` em 32.74 ignora B1 nesse caso. A junção
  grava a leitura de B1 e o retira, deixando a vida útil a cargo da fila por quadro
  (`buffer_cache.h:2968–2988,3535–3546`). Fecha quando o gancho retém também o handle com tick pendente
  e publica o último uso real com acesso sincronizado entre E e R. Testar N já gravado, GPU atrasada e N+1
  apagando B1 com zero refs ativos, além dos casos de 32.74.
- **[B] `BC2-B5` segue aberto.** A recusa por cobertura incerta e o pin do snapshot cobrem as duas lacunas
  locais. O halt ainda deixa caminhos de consumo abertos. `DrawIndirect` vai direto a `LendDraw`, cujo
  `CatchUpRender` espera R e depois empresta o corpo (`vk_rasterizer.cpp:1266–1283,2231–2247`), sem passar
  pelas quatro entradas que consultam o halt no delta. Em R, repetir só `cont.commands` também pode ler o
  valor antigo, por exemplo numa cópia de junção (`buffer_cache.h:2968–2988`). Pular o corpo de um draw,
  clear ou report e retomar após o `NotifyWFI` deixa esse trabalho perdido. Fecha com interrupção terminal
  explícita antes de qualquer consumidor, ou recuperação ordenada que retenha todo o trabalho dependente,
  conclua o WFI no ponto original e só então permita progredir. Injetar miss com draw indireto emprestado
  e com cópia da faixa afetada em pacote já enfileirado.

**Rodou** — leitura de 32.74 e dos caminhos citados. Sonda C++ com `RunMappedUpload` de produção e staging
simulado, 2 cenários (controle com 1 cópia, falha antes de gravar com 0). **Não rodou** — harnesses, mutantes e
`msvc-check` por ser revisão de desenho. Jogo e A/B dependem do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.77 Parecer do delta de PD2-WFI (32.76) sobre `6d25a7c` (revisor, 2026-11-21)

**Veredito** — PD2-WFI bloqueado. [B] abertos — `BC2-B2` e `BC2-B5`. `BC2-B3` fechado. RT-M1 segue aprovado.

- **[B] `BC2-B2` segue aberto pelo alcance da restauração.** `MarkRegionAsCpuModified` marca todas as páginas do
  intervalo (`memory_tracker_base.h:93–98`), inclusive as que já estavam limpas. Contraexemplo por leitura: um
  WFI anterior gravou A no buffer Vulkan. A publicação de A na memória do jogo ainda depende da cerca, e o report
  já saiu de `pending_sync` (`vk_query_cache.cpp:393–417,424–435`). Uma segunda preparação para B na mesma página
  falha e marca a página inteira. O legado pode subir os bytes antigos de A junto com os de B. A cópia de query usa
  `ObtainCPUBuffer(..., DoNothing)` e grava direto (`vk_query_cache.cpp:1680–1690,1727–1731`), portanto A pode estar
  fora de `gpu_modified_ranges`, a proteção do upload (`buffer_cache.h:3148–3155`). Fecha restaurando apenas a
  sujeira realmente consumida e ainda sem cópia, com teste de A já sincronizado na GPU e B pendente, ou encerrando
  explicitamente o caminho na falha inesperada antes de retomar o stream.
- **`BC2-B3` fechado no desenho.** A entrada fica viva mesmo com zero refs enquanto o tick for pendente. A
  consulta e a transferência no apagamento compartilham a trava com a atualização do tick em R. A condição tem
  como fonte a presença da entrada até a coleta. `pending_delete_packet` também impede a coleta até a gravação
  da junção, quando o tick máximo é atualizado. Conferir no diff o caso em que N já gravou e a GPU ainda o executa
  quando E prepara N+1 (`buffer_cache.h:2968–2988,3535–3546`, `vk_scheduler.h:249–257`).
- **[B] `BC2-B5` segue aberto pela Frente.** O teste no topo de `PlayPosted` fecha o replay de R e a checagem
  após o catch-up de E fecha o empréstimo de `DrawIndirect`. A Frente, porém, pode sair de `GpuSplit::Drain`
  após `WaitForRenderAtDrain` e ler o semáforo diretamente (`gpu_split.cpp:332–351`, `puller.cpp:540–549`).
  A espera observa pacotes retirados, inclusive os que `PlayPosted` descartou. Essa leitura pode acontecer
  enquanto E está ociosa, sem passar por `CatchUpRender` nem `TryPost*`. Fecha quando a falha terminal também
  impede que esse dreno autorize o consumo, ou quando a execução é interrompida na origem do miss.
  Injetar o miss com E ociosa e a Frente esperando pelo dreno, além dos casos de R e `DrawIndirect`.

**Rodou** — leitura de 32.76 e das rotas citadas. **Não rodou** — harnesses, mutantes e `msvc-check` por ser
revisão de desenho. Jogo e A/B dependem do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.68 Parecer do delta de `BC1-B3` (32.67) sobre `ea37607` (revisor, 2026-11-21; rodada única)

**Veredito:** **`BC1-B3` fechado.** [B] abertos: nenhum. **O Bloco Crítico 1 inteiro (commits 0 a 3) está liberado ao
codador**, com 32.65 e 32.67 como especificação (32.67 vence onde diverge). Os dois [D] abaixo são de uma linha cada e
cabem no pedido ao codador sem voltar ao revisor.

**Fechamento conferido (verificado em `vk_query_cache.cpp`):** as mutações do ledger que consomem espaço são
exatamente as que o delta lista — `ledger.Begin` (`:289`), `ledger.Reset` (`:335`), `ledger.AddReport` (`:367`),
`ledger.Seal` (`:492`, dentro de `Checkpoint()`, cujo único chamador é `CheckpointFor`, `:489`, presente nos cinco
sítios de selo) e o `AddZeroing` que o `ResetTail` faz por dentro (`sample_segments.h:417`), visto pelo desfecho
`Zeroed`. `Retire` e `Pause` não consomem espaço e ficam de fora com razão. O contador ignora o que roda em pacote
postado (`playing_packet` é `thread_local`), que já está cobrado pelo orçamento, então o ganho do TRAP-3 fica. E ele
cobre os três buracos do [B] sem lista: a cerca da Frente (`dma_pusher.cpp:372-373`), as drenagens de
`GateOnEngine`/`GuardStreamWrite` e as cercas aninhadas — todas rodam com `playing_packet == 0`. Leitor e escritores
não se cruzam: o E lê nas reservas; a Frente escreve só no intervalo drenado, com o E parado; o R fora de pacote só
escreve em corpo emprestado, com o E estacionado. As ops carregadas que o E drena contam e forçam a reancoragem, mas
ela só acontece com `caught_up = !HasUnplayedWork()`, isto é, depois de a fila esvaziar — então o `Refresh` nunca lê um
ledger sem elas. O teste com mutações estrangeiras injetadas e o mutante que remove a comparação são os que pedi.

**[D]**
- **`BC1-D9` (o `BeginPostedPacket` precisa ver o contador):** pelo 32.65, ele só reancora `if (NeedsRefresh())`.
  Depois de uma mutação estrangeira **sem** `MarkCaughtUp` — justamente os casos do `BC1-B3` —, o `needs_refresh`
  ainda está em `false`. Um `FragmentBarrier` (1.611 a 1.652/s em `103343`) posta com o R em dia sem reancorar, o R
  atrasa, e a próxima reserva vê o contador diferente com `!caught_up` → `needs_refresh = true` → recusa e catch-up.
  É conservador, por isso não é [B], mas recoloca o penhasco do `BC1-D3` na taxa das barreiras. Basta o
  `BeginPostedPacket` chamar o `RefreshIfNeeded` com o contador, sem a guarda `NeedsRefresh()`: é uma comparação de
  `u64`.
- **`BC1-D10` (contar o selo dentro de `Checkpoint`):** o delta põe a contagem "em `CheckpointFor`" e cita a linha do
  `ledger.Seal()` (`:492`), que fica em `Checkpoint()`. Fixar no `Checkpoint()`, junto do `ledger.Seal()`, para que um
  chamador direto futuro não escape.

**`BC1-D7` e `BC1-D8`:** aceitos como escrevi; nada a acrescentar.

**Rodou:** só leitura — 32.67, `vk_query_cache.cpp` (todos os `ledger.*` e `Checkpoint`), `sample_segments.h`
(`ResetTail`). **Não rodou:** harness, mutantes, `msvc-check` (não há código); Windows. Nada medido.


<!-- moved from docs/draw-path-plan.md -->

### 32.79 Parecer do delta de PD2-WFI (32.78) sobre `61f23b4` (revisor, 2026-11-21)

**Veredito** — PD2-WFI bloqueado. [B] aberto — `BC2-B5`. `BC2-B2` fechado. RT-M1 segue aprovado.

- **`BC2-B2` fechado no desenho.** O `Detach` encerra a captura e entrega o prefixo sem replay
  (`buffer_commands.h:777–790`, `vk_buffer_cache.cpp:277–290,470–488`). O delta descarta o slot e propaga
  a falha de preparação. Sai assim do caminho que promovia páginas limpas a sujas e retomava pelo legado.
  A injeção continua entre consumir a marca e codificar o upload. Na revisão do diff, conferir a publicação
  do halt e a liberação da trava e de `PrepareScope` antes de propagar a falha.
- **[B] `BC2-B5` segue aberto no corte de command lists.** O hook pós-`WaitForAllPosted` fecha `Drain` e
  `WaitUntil` com o split ativo (`gpu_split.cpp:332–375`), inclusive a leitura direta de semáforo apontada em
  32.77. Já `WaitListCut` só chama a variante lenta quando `cut_target > consumed_cache` (`gpu_split.h:284–287`).
  A variante lenta também retorna cedo se o novo load já alcançou o alvo (`gpu_split.cpp:404–414`). Em ambos
  os retornos a Frente pode estar vendo E em dia com o halt já publicado por R, e `DmaPusher` segue para
  classificar e ler a entrada (`dma_pusher.cpp:190–237`). No ramo que espera, o hook roda no destrutor
  implícito `noexcept` de `RenderToo`. Lançar dali aciona `std::terminate` em vez de propagar a falha pelo
  caminho descrito no delta. Fecha quando o halt impede o consumo também nos dois retornos rápidos e o
  ramo que espera propaga a falha fora do destrutor, ou quando a execução é encerrada na origem do miss.
  Injetar o halt nos três ramos do corte. Verificar que a entrada não é lida nem processada e que o caso
  sem halt preserva a saída rápida.

**Rodou** — leitura de 32.78 e das rotas citadas. **Não rodou** — harnesses, mutantes e `msvc-check` por ser
revisão de desenho. Jogo e A/B dependem do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.65 Revisão crítica do Bloco Crítico 1 contra o estudo de caminho crítico e fechamento corrigido (`BC1-B2` + `BC1-TRAP-1..5`) (planejador, 2026-11-21; sobre `fb404cc`, substitui `32.62` e `32.64` no registro)

A pedido do usuário, auditei no código real e contra `docs/critical-path-study.md` todo o desenho do Bloco Crítico 1 (`32.60`, `32.62`, `32.64`) feito pelo modelo mais barato. Além de fechar **`BC1-B2`** (`32.63`), encontrei **cinco armadilhas graves (`BC1-TRAP-1` a `BC1-TRAP-5`)** que fariam o Bloco Crítico 1 **cair exatamente no mesmo erro estudado em `critical-path-study.md`** (devolver o ganho de `PD2-CARRY` e `PD2-SYNC-DIRTY` em dezenas de milhares de pacotes avulsos, chamadas a `SamplesPressure(true)` e `SyncViewEngine()` reentrantes, ou deixar de eliminar o maior sítio de `Park` em `query`).

#### 1. As 5 armadilhas encontradas e suas correções (análise completa em `docs/critical-path-study.md` 7.1–7.5)

| Armadilha | Onde falhava em `32.60`/`32.62`/`32.64` | Correção fechada aqui (`critical-path-study.md` 7) |
| --- | --- | --- |
| **`[B]` `BC1-TRAP-1`** (`PD2-CARRY`) | Gancho em todo `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`) rodaria nos `38.907` lotes/s da Frente (`124,2` palavras/lote, `103343`) com `R` ocupado, emitindo ~20–35 mil `PacketKind::CarriedOnly` avulsos/s e devolvendo os pacotes que `PD2-CARRY` existe para cortar (no Vibeden não há `WAITS_E`: `PostsQuery` só aceita `ZPassPixelCount64` e todo dreno da Frente passa por `WaitForRenderAtDrain`). | **Zero flush nos `StoreConsumed` comuns.** `FlushCarriedOnBack()` só roda quando o anel de comandos de `E` esvazia (`available == read_position` em `BackLoopImpl`, `gpu_split.cpp:638`) ou quando a Frente está esperando (`front_waiting` / `front_asks_carried` em `StoreConsumed` + `has_pending_carried` verificado em `WaitForRenderAtDrain`). |
| **`[B]` `BC1-TRAP-2`** (`PD2-CARRY` + `BC1-B2`) | `32.64` pôs `if (draining_carried) return;` só em `DrainCarriedOnEngine()`, mas quando `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` reentra em `CatchUpRender` (`vk_rasterizer.cpp:1339-1351`), o `CatchUpRender` interno continua rodando `SyncViewEngine()`, `MarkCaughtUp()` e `capped_ticks.Advance()` para cada report drenado (inclusive quando a drenagem partiu de `GateOnEngine` ou `GuardStreamWrite`, que não queriam chamar `SyncViewEngine()`). | Além de `CarriedQueue::Drain` retirar toda a fila para uma cópia local antes da 1ª op e levantar `draining_carried = true` (`BC1-B2`), **`CatchUpRender` retorna no topo quando `render_thread_on && posted_draws->draining_carried`** (incrementando `RV::checks.carried_drain_reentries` sob `BackStats`). |
| **`[B]` `BC1-TRAP-3`** (`PD2-SYNC-DIRTY`) | `RefreshIfCaughtUp` chamava `Refresh(pressure(true))` em **toda** operação (`172.000/s`) em que `valid && caught_up` fosse verdadeiro. Como `R` fica `63,4%` ocioso, `E` chamaria `SamplesPressure(true)` (`ledger.Retire()` + varredura do tail + cópia > 1 KiB) dezenas de milhares de vezes/s mesmo com ampla folga local. | `SamplesPostBudget` só chama `pressure(true)` com `caught_up == true` quando **`needs_refresh == true`** (pós-`CatchUpRender` / `DrainCarriedOnEngine`) **ou sob demanda** quando a reserva atual falharia com a folga local atual ou (em `TryReserveQuery`) gastaria um pacote (`may_seal`). `room` segue limite inferior matemático estrito do `Ledger`. |
| **`[B]` `BC1-TRAP-4`** (`PD2-SYNC-DIRTY` + `PD2-CARRY`) | Em `103343`, `query` foi o maior sítio de `Park` de `E` (`42,2 ms/s`, `951/s`, sendo `2,60%` de `E` em `ResetCounter → CatchUpRender` e `796/s` por `samples room` apesar de `cross 0/s`). Além de `L4-D14`, `SamplesPostBudget` descontava `--room.slices` em todo draw (`59,8k/s`) e em todo reset (`54,7k/s`), esgotando `254` slices ~450 vezes/s, enquanto `ResetTail` no `Ledger` real (`sample_segments.h:411-419`) zera `slices = 0` quando `!TailHasReport()` (`Discard`) e não gasta slice quando `LastStepIsZeroing()` (`AlreadyZero`). | `SamplesPressure` carrega `tail_has_report` e `last_is_zeroing` do `Ledger` ($O(1)$). Em `TryReserveReset()`: se `!room.tail_has_report` (superconjunto estrito → `Discard`), restaura `room.slices = MaxSlices` sem gastar slice; se `room.last_is_zeroing` (`AlreadyZero`), aceita sem gastar slice; só desconta `--room.slices` quando `tail_has_report && !last_is_zeroing`. |
| **`[D]` `BC1-TRAP-5`** (`PD2-SYNC-DIRTY`) | `32.60`/`32.62` incrementavam `view_epoch` em `CallMethod` **e** em `ProcessDirtyRegisters` (duplicado no funil, que já alimenta `written_words`). | Incrementar `++view_epoch` uma vez na entrada de `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite` e `NoteHleMacroFields`. |

---

#### 2. Especificação fechada e unificada dos 4 commits do Bloco Crítico 1 (fonte única para o revisor e o codador)

**Classes:** Commit 0 (`BC1-0`): `mecânica`; Commit 1 (`PD2-SYNC-DIRTY`): `contrato`; Commit 2 (`PD2-RT-MEMO`): `localizada`; Commit 3 (`PD2-CARRY`): `contrato`.

##### 2.1 Commit 0 — `BC1-0` (mecânica): higiene de 32.58–32.59 (`L4-D18`, `L4-D19`, `AUD-D8`)
- `src/video_core/render_view.h`: declarar `enum class SealCause : std::uint8_t` e `enum class OtherWait : std::uint8_t` (renomeando `ProgressCap` → `EngineGate`, texto `"engine gate"`) **antes** de `CheckSnapshot` e `CheckCounters`; substituir os 4 literais `5` em `other_wait_ticks` e `samples_seals_posted` por `static_cast<std::size_t>(OtherWait::Count)` e `static_cast<std::size_t>(SealCause::Count)`.
- `src/video_core/back_thread_stats.cpp:301`: calcular `seal_alarm` iterando `0..SealCause::Count` com `VideoCommon::RenderView::SealOnRenderIsDefect(static_cast<SealCause>(i))`.
- `src/video_core/buffer_cache/buffer_cache.h:2744`: em `RecordListedPageCopies`, quando pular por `unordered`, emitir `LOG_ERROR(HW_GPU, ...)` com orçamento (primeiros 8 e potências de 2), independente de `BackStats::Enabled()`.
- `src/tests/video_core/render_view.cpp`: atualizar o texto esperado de `"progress cap"` para `"engine gate"`.

##### 2.2 Commit 1 — `PD2-SYNC-DIRTY` (contrato): pular `SyncViewEngine` e `SamplesPressure` redundantes + `BC1-TRAP-3/4/5` + `L4-D14/D15/D17`
- **`src/video_core/render_view.h`:**
  1. **Fast-path em `RenderView::Pack` (`:218`):** se `!seed && written.Count() == 0`, preenche `out.count = 0; out.overflow = false; out.seed = false; out.raised = {};` e retorna imediatamente sem varrer nem zerar `written.bits` (`PackAtDraw` continua chamando `note_open_writer(written)` **antes** de `Pack`).
  2. **Predicado puro `ShouldSyncView`:**
     ```cpp
     [[nodiscard]] constexpr bool ShouldSyncView(bool r_was_caught_up, bool synced_at_catchup, bool same_bound,
                                                 bool same_epoch, bool need_seed, bool hle_writing,
                                                 std::size_t written_count, bool any_forwarded_flag) noexcept {
         return !(r_was_caught_up && synced_at_catchup && same_bound && same_epoch && !need_seed && !hle_writing &&
                  written_count == 0 && !any_forwarded_flag);
     }
     ```
  3. **`SamplesPressure` e `SamplesPostBudget` (`BC1-TRAP-3`, `BC1-TRAP-4`, `L4-D14`, `L4-D15`, `L4-D17`, `BC1-D3`):**
     - `SamplesPressure` ganha `bool tail_has_report{};` e `bool last_is_zeroing{};`.
     - `SamplesPostBudget` ganha `bool needs_refresh{false};`, `void MarkCaughtUp() noexcept { valid = true; needs_refresh = true; }` e `[[nodiscard]] bool NeedsRefresh() const noexcept { return needs_refresh; }`.
     - `Refresh(const SamplesPressure& pressure)` copia `room = pressure; valid = true; needs_refresh = false;`.
     - **Refresh sob demanda (`BC1-TRAP-3`):**
       - `RefreshIfNeeded(bool caught_up, Pressure&& pressure)`: se `valid && caught_up && needs_refresh`, chama `Refresh(pressure(true))`.
       - Em `TryReserveDraw(caught_up, pressure)` e `TryReserveClear(caught_up, pressure)`: primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Se `!HasStepRoom()` (`!valid || needs_refresh || room.packets <= Margin || room.slices <= Margin || room.bank_slots <= Margin`) e `valid && caught_up`, chama `Refresh(pressure(true))` para recuperar recursos aposentados por `R`; em seguida executa `TryReserveStep()` (que exige `HasStepRoom()`, faz `--room.slices; --room.bank_slots; room.last_is_zeroing = false;`).
       - Em `TryReserveReset(caught_up, pressure)` (`BC1-TRAP-4`): primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Se a reserva precisaria falhar (`!valid || needs_refresh || room.packets <= Margin || (room.tail_has_report && !room.last_is_zeroing && room.slices <= Margin)`) e `valid && caught_up`, chama `Refresh(pressure(true))`. Em seguida:
         - Se `!valid || needs_refresh || room.packets <= Margin`, retorna `false`.
         - Se `!room.tail_has_report`: `room.slices = VideoCommon::Samples::MaxSlices; room.last_is_zeroing = false; return true;` (`ResetOutcome::Discard` em `sample_segments.h:414` descarta o tail sem report e zera `slices = 0`).
         - Se `room.last_is_zeroing`: `return true;` (`ResetOutcome::AlreadyZero` em `:415` não gasta slice).
         - Caso contrário: se `room.slices <= Margin` retorna `false`; `--room.slices; room.last_is_zeroing = true; return true;`.
       - Em `TryReserveQuery(address, width, caught_up, pressure)` (`BC1-TRAP-3`, `L4-D15`, `L4-D17`): primeiro chama `RefreshIfNeeded(caught_up, pressure)`. Calcula `may_seal = !room.regions_known || room.regions_overflow || MayCross(address, width)`. Se `(!valid || needs_refresh || room.packets <= Margin || room.reports <= Margin || may_seal)` e `valid && caught_up`, chama `Refresh(pressure(true))` e recalcula `may_seal`. Em seguida:
         - Se `!valid || needs_refresh || room.packets <= Margin || room.reports <= Margin`, retorna `false`.
         - Se `may_seal`, faz `--room.packets;` (senão incrementa `samples_reports_no_packet` no chamador / retorno).
         - Faz `--room.reports; room.tail_has_report = true; room.last_is_zeroing = false;`.
         - Deduplicação (`L4-D15`): só anexa `{address, width}` em `room.regions` se ainda não existir em `room.regions[0..room.region_count)` (se `region_count == MaxSampleRegions` e não existir, marca `room.regions_overflow = true`).
     - Contadores em `CheckCounters`/`CheckSnapshot`: `sync_view_skipped` (impresso na linha `Render thread`) e `samples_reports_no_packet` (impresso em `FormatSamplesSeals`: `reports without packet X/s`).
- **`src/video_core/renderer_vulkan/vk_query_cache.cpp` (`SamplesStreamer::Pressure`, `:221`):**
  - Preenche `pressure.tail_has_report = ledger.TailHasReport();` e `pressure.last_is_zeroing = ledger.LastStepIsZeroing();`.
  - Em `with_regions`, deduplica `{address, width}` ao popular `pressure.regions` (`L4-D15`).
- **`src/video_core/engines/maxwell_3d.h` e `maxwell_3d.cpp` (`BC1-TRAP-5`, `BC1-D4`):**
  - `u64 view_epoch{1};` com getter `u64 ViewEpoch() const noexcept { return view_epoch; }`.
  - Incrementar `++view_epoch;` em `CallMethod`, `CallMultiMethod`, `ApplyQuietMacroWrite`, `SetConditionState`, `NoteDirectWrite` e `NoteHleMacroFields` (cobrindo toda mutação fora de `written_words` lida por `Fill`).
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp`:**
  - `RenderViewState` guarda `bool synced_at_catchup{false}; const Tegra::Engines::Maxwell3D* synced_bound{nullptr}; u64 synced_epoch{0};`.
  - `SyncViewEngine()` atualiza `v.synced_at_catchup = true; v.synced_bound = maxwell3d; v.synced_epoch = maxwell3d->ViewEpoch();`.
  - `AttachViewEngine`, `TryPostDraw`, `EndPostedPacket` e `LendDraw` limpam `render_view->synced_at_catchup = false;`.
  - Em `CatchUpRender` (`:1317-1352`): guarda `const bool was_caught_up = render_thread->CaughtUp();` antes do `if (!was_caught_up)`. Dentro de `if (render_thread_on)`: avalia `ShouldSyncView(was_caught_up, render_view->synced_at_catchup, render_view->synced_bound == maxwell3d, maxwell3d != nullptr && render_view->synced_epoch == maxwell3d->ViewEpoch(), render_view->need_seed, maxwell3d != nullptr && maxwell3d->hle_writing, render_view->written.Count(), (maxwell3d->dirty.flags & render_view->forwarded_bits).any())`; se `true`, chama `SyncViewEngine()`, senão incrementa `RV::checks.sync_view_skipped`. Em seguida chama `samples_budget.MarkCaughtUp()` (zero chamada a `SamplesPressure` em `CatchUpRender`).
  - Em `BeginPostedPacket` (`:1796`, `BC1-D3`): se `samples_budget.NeedsRefresh()`, chama `samples_budget.RefreshIfNeeded(render_thread->CaughtUp(), SamplesPressureSource())` antes de postar pacotes que não passam por `TryReserve*` (`FragmentBarrier`, `EndConditionalRendering`).
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):** `ShouldSyncView` (todos os 8 argumentos), `Pack` vazio sem tocar `bits`, `MarkCaughtUp` + `BC1-D3`, `BC1-TRAP-3` (não chama `pressure` quando `needs_refresh == false` e há folga sem cruzamento; chama quando `needs_refresh == true` ou na baixa / cruzamento), `BC1-TRAP-4` (`Reset` sem report recupera `MaxSlices` e `Reset` duplicado não gasta slice; diferencial de 40 seeds × 3.000 ops contra o `Ledger` real confirmando 0 drains e `InFlight() < MaxPackets`).

##### 2.3 Commit 2 — `PD2-RT-MEMO` (localizada): cache por geração em `NoteRenderTargets` + `RenderTargetKey` enxuto (`BC1-D6`)
- **`src/video_core/render_pages.h`:**
  - Classe pura `MarkedRangeCache` (64 entradas, endereçamento direto por hash de `(memory, gpu_addr, size)`, ~1,5 KiB no L1) com `enum class LookupOutcome : std::uint8_t { Hit, MissCold, MissCollision }`:
    - `[[nodiscard]] bool Prepare(std::uint64_t generation) noexcept`: se `generation != current_generation`, zera as entradas, atualiza `current_generation = generation` e retorna `true` (houve reset de geração); senão retorna `false`.
    - `[[nodiscard]] LookupOutcome Lookup(const void* memory, std::uint64_t gpu_addr, std::uint64_t size) const noexcept`: retorna `Hit`, `MissCold` (slot vazio) ou `MissCollision` (slot ocupado por outra tupla).
    - `void Insert(const void* memory, std::uint64_t gpu_addr, std::uint64_t size) noexcept`: escreve a tupla no slot.
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp` (`PostedDraws::NoteRenderTargets`, `:521-620`):**
  - `RenderTargetKey::Matches` e `Take` comparam/copiam primeiro `rt_control`, `zeta_enable`, `msaa`, depois só `regs.rt[0..min(rt_control.count, NumRenderTargets))` e só `zeta`/`zeta_size` quando `zeta_enable != 0`.
  - No miss de `rt_key`, chama `if (rt_cache.Prepare(generation) && BackStats::Enabled()) RV::CheckCounters::Add(RV::checks.rt_mark_range_gen_resets, 1);`.
  - Para cada alvo ativo (cor e zeta), consulta `rt_cache.Lookup(&memory, addr, size)`: em `Hit`, pula `GetSubmappedRange` + `MarkRenderTarget` (contando `rt_mark_range_hits`); em `MissCollision`, conta `rt_mark_range_collisions`, traduz e empilha `{addr, size}` num array local `pending_ranges` (até 9 entradas).
  - **Somente após** `!uncertain && RP::GuardStable(generation, memory.CommandMapGeneration())`, insere `pending_ranges` em `rt_cache.Insert(...)`.
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):** `[render-pages]` cobrindo `Hit`, `MissCold`, `MissCollision`, reset em `Prepare(new_gen)` e não-inserção quando `GuardStable` falha.

##### 2.4 Commit 3 — `PD2-CARRY` (contrato): `CounterReset` e `CounterReport` carregados no próximo pacote (`BC1-B1`, `BC1-B2`, `BC1-TRAP-1`, `BC1-TRAP-2`)
- **`src/video_core/render_view.h`:**
  - `enum class CarriedKind : std::uint8_t { ResetCounter, Query };`
  - `struct CarriedQueryArgs { std::uint64_t address{}; QueryType type{}; QueryPropertiesFlags flags{}; std::uint32_t payload{}; std::uint32_t subreport{}; };`
  - `struct CarriedOp { CarriedKind kind{CarriedKind::ResetCounter}; CarriedQueryArgs query{}; };`
  - `CarriedQueue<std::size_t Capacity = 8>` (`256 B`, `BC1-D5`) com `Empty()`, `Full()`, `Size()`, `TryPush(const CarriedOp&)`, `TakeAll(CarriedQueue& out)` (copia os elementos ativos e zera a fila de origem antes de retornar) e `template <class Fn> std::size_t Drain(bool& draining_guard, std::atomic<std::uint64_t>& reentry_counter, Fn&& execute)`:
    - **Contrato de reentrância (`BC1-B2` + `BC1-TRAP-2`):** se `draining_guard` já é `true`, incrementa `reentry_counter` e retorna `0` imediatamente. Caso contrário, se `Empty()`, retorna `0`. Senão, seta `draining_guard = true` (restaurado por guard no destrutor), **retira toda a fila para uma cópia local (`CarriedQueue local; TakeAll(local);`) antes de executar a primeira op**, executa `execute(local.ops[i])` para `i = 0..local.count - 1` em ordem FIFO e retorna `local.count`.
  - `PacketKind::CarriedOnly` adicionado a `enum class PacketKind`.
  - Contadores em `CheckCounters`/`CheckSnapshot`: `carried_in_draws`, `carried_in_clears`, `carried_in_other`, `carried_alone`, `carried_drained_on_e`, `carried_drain_reentries` (impressos na linha `Render thread`).
- **`src/video_core/renderer_vulkan/vk_rasterizer.cpp`:**
  - `PostedSlot` ganha `VideoCommon::RenderView::CarriedQueue<> carried{};`.
  - `PostedDraws` ganha `VideoCommon::RenderView::CarriedQueue<> pending_carried{};`, `bool draining_carried{false};` e `std::atomic<bool> has_pending_carried{false};` (atualizado com `memory_order_release` sempre que `pending_carried` transita entre vazio e não-vazio).
  - `TryPostReset` e `TryPostQuery`: validam `samples_budget.TryReserve*(!HasUnplayedWork(), SamplesPressureSource())` e (para `Query`) `posted_draws->marks.MarkQuery(...)` no aceite. Se `pending_carried.Full()`, primeiro emitem um pacote `PacketKind::CarriedOnly` (`FlushPendingCarriedAsPacket()`, que usa `BeginPostedPacket()`, move `pending_carried` para `slot->carried`, **não** chama `render_view->Fill`, posta para `R` e conta `carried_alone`). Em seguida dão `pending_carried.TryPush(...)` e setam `has_pending_carried.store(true, release)`.
  - `TryPostDraw` e `EndPostedPacket`: **somente após** todos os retornos antecipados (`return false`), imediatamente antes de `render_thread->Post(...)`, movem `posted_draws->pending_carried.TakeAll(slot.carried)` (limpando `has_pending_carried.store(false, release)`) e contam `carried_in_draws` / `carried_in_clears` / `carried_in_other`.
  - Em `R` (`PlayDraw` e `PlayOutsideDraw`): `PlayCarried(slot)` executa `slot.carried` em ordem FIFO no início do pacote (dentro de `RP::playing_packet = slot.number` e `RenderCap::Played`). Quando `slot.kind == PacketKind::CarriedOnly`, `PlayOutsideDraw` **não** chama `ApplyViewUpdate(slot.update, engine)`: apenas roda `PlayCarried(slot)` e `MaybeSubmitAfterPlay(slot.number)`.
  - **`DrainCarriedOnEngine()` (`BC1-B1`, `BC1-B2`, `BC1-TRAP-2`):**
    - Usa `posted_draws->pending_carried.Drain(posted_draws->draining_carried, RV::checks.carried_drain_reentries, [&](const RV::CarriedOp& op) { ... })`, limpa `has_pending_carried.store(false, release)` logo após o `TakeAll`, executa `query_cache.CounterReset` ou `query_cache.CounterReportAt` em `E`, e soma o número de ops em `RV::checks.carried_drained_on_e`.
    - **Bloqueio de reentrância em `CatchUpRender` (`BC1-TRAP-2`):** no topo de `CatchUpRender`, logo após `if (!render_thread->OnLender()) { ... return; }`, se `render_thread_on && posted_draws->draining_carried`, incrementa `RV::checks.carried_drain_reentries` (sob `BackStats::Enabled()`) e **retorna imediatamente**! Isso impede que `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)` (ou `Drain → SignalFence`) dispare `SyncViewEngine()`, `MarkCaughtUp()` ou `capped_ticks.Advance()` no meio da drenagem!
  - **Tabela fechada dos 9 leitores de `CaughtUp()` em `vk_rasterizer.cpp` (`BC1-D2`):**
    - `HasUnplayedWork()` = `!render_thread->CaughtUp() || !posted_draws->pending_carried.Empty()`.
    - `:1317` (`CatchUpRender`): `render_thread->CaughtUp()` decide `WaitPlayedSlept`; **depois, incondicionalmente dentro de `if (render_thread_on)` (`BC1-B1`)**, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` **antes** de `ShouldSyncView`/`SyncViewEngine()`, **antes** de `samples_budget.MarkCaughtUp()` e **antes** de `capped_ticks.Advance(...)`.
    - `:1412` (`GateOnEngine`): `render_thread->CaughtUp()` decide `WaitPlayed`; depois, incondicionalmente, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` antes de `FlushPending`.
    - `:1480` (`GuardStreamWrite`): testa `!HasUnplayedWork()` no topo; nos ramos `catch_up()` e `remap_retry()`, após `WaitPlayed(Posted())`, se `!posted_draws->pending_carried.Empty()`, chama `DrainCarriedOnEngine()` (`PD2-E5-B1`).
    - `:1671`, `:1888`, `:1906`, `:1941` (`TryReserveDraw`/`Reset`/`Clear`/`Query`) e `:1796` (`BeginPostedPacket`, `BC1-D3`): passam **`!HasUnplayedWork()`** como `caught_up`.
    - `:1677`, `:1828` (`capped_ticks.Arm`): **mantêm `render_thread->CaughtUp()` cru** (ops carregadas não carimbam ticks no scheduler).
  - **Fronteira `E → Front` e ociosidade de `E` sem explosão de pacotes (`BC1-TRAP-1`):**
    - Em `render_thread.h`: `FlushCarriedHook flush_carried_hook;` (`RenderThread::FlushCarriedOnBack()`).
    - Onde `E` chama `RenderThread::FlushCarriedOnBack()`:
      1. Em `GpuSplit::BackLoopImpl` (`gpu_split.cpp:638`), quando o anel de comandos de `E` esvazia (`available == read_position`, antes do spin de ociosidade);
      2. Em `GpuSplit::StoreConsumed` (`gpu_split.cpp:292`), **exclusivamente dentro de `if (front_waiting.load(std::memory_order_seq_cst))` antes de `consumed.notify_one()`** (ou antes do `consumed.store` quando `front_waiting` já está ativo).
    - E para cobrir a Frente quando `WaitUntil(target)` / `Drain` / `WaitListCutSlow` vê `consumed_cache >= target` antes de `E` chegar ao fim do lote: `front_drain_hook` (`WaitForRenderAtDrain()`, chamado na Frente em `gpu_split.cpp:345, 372, 412`) espera `render_thread->WaitForAllPosted()` **e**, se `posted_draws->has_pending_carried.load(std::memory_order_acquire)` ainda for `true`, seta `front_asks_carried.store(true, release)` (que `StoreConsumed` checa junto com `front_waiting`) ou espera até `E` drenar/postar `pending_carried` no fim do lote atual e `R` terminar (`WaitForAllPosted()`).
    - O que `FlushCarriedOnBack()` faz em `E` quando `!pending_carried.Empty()`: se `render_thread->CaughtUp()`, chama `DrainCarriedOnEngine()` + `samples_budget.MarkCaughtUp()` (zero pacote); senão chama `FlushPendingCarriedAsPacket()` (`PacketKind::CarriedOnly`).
- **Testes e mutantes (`src/tests/video_core/render_view.cpp`):**
  - `CarriedQueue`: FIFO, limite de 8, `TakeAll`.
  - `BC1-B1`: op carregada aceita com `R` em dia + catch-up/empréstimo sem espera → op drena antes do corpo emprestado e próximo `TryReserve*` aceita (mutante que move a drenagem para dentro de `if (!was_caught_up)` falha).
  - `BC1-B2` + `BC1-TRAP-2`: lote de ≥2 ops carregadas cuja execução reentra em `CatchUpRender` / `Drain` (simulando `CounterReportAt → SyncOperation → CatchUpRender(SignalFence)`): cada op executa **exatamente uma vez**, o `CatchUpRender` reentrante retorna no topo sem rodar `SyncViewEngine` nem reentrar na fila, `carried_drain_reentries` conta cada reentrada, e os dois mutantes ("limpa a fila só no fim" e "sem a guarda `draining_carried`") falham.
  - Teste diferencial estendido do `Ledger` (40 seeds × 3.000 ops) exercitando `CarriedQueue` + `DrainCarriedOnEngine` + `CarriedOnly` + `BC1-TRAP-3` + `BC1-TRAP-4`.

<!-- moved from docs/draw-path-plan.md -->

### 32.67 Delta de `BC1-B3` (opção (a) estrutural) e decisão de `BC1-D7`/`BC1-D8` sobre `32.66` (planejador, 2026-11-21; sobre `8ddbf2d`)

1. **[B] `BC1-B3` aceito e fechado pela opção (a) estrutural (`PD2-SYNC-DIRTY` e `PD2-CARRY`):**
   - Em `SamplesStreamer` (`src/video_core/renderer_vulkan/vk_query_cache.cpp`): contador `std::atomic<std::uint64_t> unbudgeted_ledger_mutations{0};` e helper `NoteUnbudgetedMutation()` que executa `if (VideoCommon::RenderPages::playing_packet == 0) { unbudgeted_ledger_mutations.fetch_add(1, std::memory_order_relaxed); }`.
   - Chamado em **todas** as mutações do `ledger` em `SamplesStreamer` (verificado em `vk_query_cache.cpp`): `ledger.Begin(...)` (`:289`), `ResetTail` quando `ResetOutcome::Zeroed` (`:324`, que chama `ledger.AddZeroing()`) e `ledger.Reset()` (`:335`), `ledger.AddReport(...)` (`:367`) e `ledger.Seal()` em `CheckpointFor` (`:492`, cobrindo `PrepareCounter`, `WriteCounter`, `ResetCounter`, `Presync` e selo de banco). Em pacote postado (`playing_packet != 0`), é no-op em 1 ramo (o ganho do `BC1-TRAP-3` fica intacto).
   - `SamplesStreamer` e `QueryCacheRuntime` expõem `UnbudgetedLedgerMutations()` (1 `load(relaxed)`, sem `Retire` nem regiões); `SamplesPressure` carrega `std::uint64_t unbudgeted_mutations{};` preenchido em `Pressure(...)`.
   - Em `SamplesPostBudget` (`render_view.h`): `RefreshIfNeeded(bool caught_up, std::uint64_t unbudgeted_mutations, Pressure&& pressure)` reancora (`Refresh(pressure(true))`) quando `valid && (needs_refresh || unbudgeted_mutations != room.unbudgeted_mutations)` e `caught_up == true` (e se `!caught_up` com `unbudgeted_mutations != room.unbudgeted_mutations`, levanta `needs_refresh = true` para recusar conservadoramente até o próximo `caught_up`). Isso cobre automaticamente a Frente (`DmaPusher → SignalFence → Presync`), as drenagens de `GateOnEngine`/`GuardStreamWrite`, cercas aninhadas em `DrainCarriedOnEngine()`, corpos emprestados e qualquer mutação futura fora de pacote postado, sem lista manual de `MarkCaughtUp`.
   - **Teste diferencial + mutante obrigatórios (`src/tests/video_core/render_view.cpp`):** estender o diferencial de 40 seeds × 3.000 ops para **injetar mutações estrangeiras** no `Ledger` (selo de `Presync`, `AddReport` no `E`, `Reset` emprestado, `Begin` emprestado) entre as operações postadas, verificando `drains == 0` e `InFlight() < MaxPackets`; o mutante que remove a checagem `unbudgeted_mutations != room.unbudgeted_mutations` tem de falhar.
2. **[D] `BC1-D7` (`PD2-CARRY`):** **aceito.** No ramo `!OnLender()` de `CatchUpRender` (`vk_rasterizer.cpp:1308`), além de `WaitForAllPosted()`, executar a mesma guarda/espera de `has_pending_carried` de `WaitForRenderAtDrain` (com contagem em `front_catch_ups`), para que nenhuma entrada da Frente sem dreno passe com report carregado pendente.
3. **[D] `BC1-D8` (`PD2-SYNC-DIRTY`):** **aceito.** Documentado no contrato: com `BC1-TRAP-4`, `room.slices` deixa de ser estritamente decrescente; a previsão de `Discard`/`AlreadyZero` é exata porque `room.tail_has_report` é superconjunto estrito do real enquanto a reancoragem por `unbudgeted_mutations` (`BC1-B3`) valer; e zerar `room.last_is_zeroing = false` em `TryReserveQuery` é conservador (pois `Ledger::AddReport` não altera `last_is_zeroing`), afirmado em caso de teste em `render_view.cpp`.

<!-- moved from docs/draw-path-plan.md -->

### 32.84 Relato: delta do Bloco Crítico 1 (codador, 2026-11-21; `bbcd995..c61e87b0`)

```text
Item: BC1-B4, BC1-B5, BC1-D11 e BC1-D12. Commits: `2c320df8` e `c61e87b0` (2 de código). Relato: `draw-path-plan.md` 32.84.
Harnesses: FrameStats O2, TSan e ASan/UBSan: 472 casos e 1.293.278 asserções por build. BackStats: 38/1.104 em O2 e ASan/UBSan, três ordens. Asserções de tempo e taxa oscilaram no ASan/UBSan e passaram na repetição. Query Segments: 36/1.412.666 e progresso 13/96 em três ordens. Command lists O2 em três ordens: receita 20/243, integração 15/151 e fences idle 2/24.
Mutações: 47/47 derrubadas por asserção (12 render-pages, 27 render-view, 4 halt, 4 command lists). Controles: 0 falhas em 60, 60, 3 e 37 casos.
msvc-check sobre 81d1568: 9/9 arquivos, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Rasterizador Vulkan conferido por sintaxe.
Só o Windows confirma: build e A/B na sacada (imagem, cauda, E + Park e CarriedOnly <500/s).
Custo esperado: loads acquire nos pontos de entrada, espera e execução de pacotes, com uma publicação de pendência por fila e sem o incremento extra de epoch no ramo genérico. Falta o A/B.
Lacunas locais decididas: cortes sobre GpuSplit e DmaPusher no harness de command lists. Fixture do Kepler atualizado para usar os helpers reais de QMD.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.85 Parecer do delta do Bloco Crítico 1 (32.84) sobre `81d1568..c61e87b0` (revisor, 2026-11-21)

**Veredito** — lote bloqueado. [B] aberto — `BC1-B5`. `BC1-B4` fechado.

- **`BC1-B4` fechado (`2c320df8`).** O ID de instância entra tanto no memo de faixas quanto no atalho da chave
  de alvos. O teste troca a identidade na mesma geração e mantém o hit após a primeira marcação do novo espaço
  (`render_pages.h:178–224`, `vk_rasterizer.cpp:578–679`). O endereço reciclado deixa de ser uma identidade.
- **[B] `BC1-B5` segue aberto na leitura de macro.** O delta interrompe o restante do pacote e retira os
  seguintes sem executar seus corpos. Também propaga o halt pelo dreno, pelos cortes e pelas esperas cobertas.
  Em E, `Maxwell3D::ReadMacroMemory` arma `MacroQueryReadScope` e lê via `ReadBlock`
  (`maxwell_3d.cpp:367–375`). `FlushRegion` retorna cedo no `StaleHit`, antes de `CatchUpRender`,
  que é onde a checagem do halt está (`vk_rasterizer.cpp:3147–3177`, `:1399–1420`).
  `MemoryManager::ReadBlockImpl` então copia a palavra do report da memória do jogo
  (`memory_manager.cpp:488–508`). Um carry de report aceito marca a página antes de tocar
  (`vk_rasterizer.cpp:2261–2275`), portanto um carry que falhou em R pode deixar a página elegível para essa
  leitura. O modo relaxado admite atraso em execução normal. O estado terminal precisa impedir o consumo.
  Fecha com a checagem antes do retorno rápido, ou com uma fronteira comum que impeça esse consumidor de
  chegar à leitura depois de publicado o halt. Injetar falha com a política `macro_query_reads=stale` ativa
  e um report marcado elegível. Conferir que a leitura aborta antes da cópia, e que sem halt o caminho
  mantém zero novas esperas. O teste atual de dreno não passa por `FlushRegion`.
- **`BC1-D11` e `BC1-D12` atendidos no diff.** `StoreConsumed` acorda a espera por espaço sem pedir carry
  e registra os pacotes avulsos por motivo. `CarryOp` só publica pendência na transição e o ramo genérico
  de `CallMultiMethod` deixa o incremento por método a cargo de `CallMethod`
  (`gpu_split.cpp:248–304`, `vk_rasterizer.cpp:2012–2075`, `maxwell_3d.cpp:660–711`). Preservar os caminhos
  sem espera conforme o estudo 7 e o A/B de 32.83. A taxa de `CarriedOnly` e o total de trabalho de E mais
  `Park` ainda dependem da medição na sacada.

**Rodou** — leitura dos dois commits e dos testes. Sonda C++ do predicado de produção: com halt publicado,
`DecideMacroQueryRead` ainda devolve `StaleHit`; `ThrowIfFatalHalt` lança quando chamado. A sonda não executa
Vulkan. **Não rodou** — harnesses, mutantes e `msvc-check` já relatados em 32.84. Windows e A/B pendentes.


<!-- moved from docs/draw-path-plan.md -->

### 32.86 Relato: halt na leitura de report pela macro (codador, 2026-11-21; `e5f4847..53a880fd`)

```text
Item: BC1-B5 (micro-delta). Commit: `53a880fd`. Relato: `draw-path-plan.md` 32.86.
Harnesses: FrameStats O2, TSan e ASan/UBSan: 473 casos e 1.293.288 asserções por build. O primeiro O2 oscilou em render_thread.cpp:1042 e passou com o mesmo binário e seed.
Mutações: 18/18 de macro_query_reads derrubadas por asserção. Controle: 0 falhas em 61 casos. O mutante sem a guarda de halt falhou em dois casos.
msvc-check sobre acfaf46: 3/3 arquivos, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Rasterizador Vulkan conferido por sintaxe.
Só o Windows confirma: build, reprodução em jogo e A/B na sacada de 32.83.
Custo esperado: dois loads acquire no hit elegível com stale ativo, um no predicado e outro no retorno, com zero novas esperas. Falta medir em jogo.
Lacunas locais decididas: o teste modela a borda flush → cópia com os helpers reais. A sonda C++ extraiu o trecho de produção de FlushRegion e verificou os três cenários com colaboradores de teste. O mutante da sonda sem a checagem final falhou na asserção do halt tardio.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.69 Relato: Bloco Crítico 1 implementado e verificado (codador, 2026-11-21; `666d4d1..cd3d735`)

```text
Item: BC1 (BC1-0, PD2-SYNC-DIRTY, PD2-RT-MEMO, PD2-CARRY). Commits: `666d4d1..cd3d735` (5 commits: os 4 do pedido e `a5a8a4e`, só testes). Relato: `draw-path-plan.md` 32.69.
Harnesses: frame-stats-harness 468 casos / 1.293.248 asserções em `O2`, `TSan` e `ASan/UBSan` (os 3 verdes; 1 falha isolada em `ring_publish.cpp:181` no primeiro `ASan`, passou na repetição, ver abaixo); back-stats-harness 38 casos / 1.104 asserções (6 execuções); query-segments-harness `run.sh` 36 casos / 1.412.666 asserções e 13 casos de progresso / 96 asserções, nas 3 builds (ledger não tocado).
Mutações: 101 mutantes de `render_view.h` e `render_pages.h`, todos derrubados por asserção (controle 0 de 47..56 casos): BC1-0 sem mutante próprio (1 CHECK novo do nome); SYNC-DIRTY 65 (`budget-*`, `l41-*`, `sd-*`); RT-MEMO 14 (`rt-memo-*`; 11 em `render-pages-mutants.py`); CARRY 20 + 2 dos existentes (`packet-end-merged`, `b5-kind-aliased`, com a enumeração nova). Varredura final dos 68 de `budget-*`/`l41-*`/`sd-*`/`rt-memo-*` de `render-view-mutants.py` sobre o HEAD, depois de todos os commits de código: 68 de 68.
msvc-check: `208caa3`: 13 arquivos, 13 verificados, 0 parciais, 0 não verificados, 0 achados.
Não compilou na nuvem: nenhum no `msvc-check` (checa por sintaxe); o link e a execução de `vk_rasterizer.cpp`, `vk_query_cache.cpp`, `back_thread_stats.cpp`, `buffer_cache.h` e `gpu_split.cpp` são do Windows. `cloud_compile.sh` não rodou.
Só o Windows confirma: `samples drains in a posted packet` = 0, `reports without packet`, `sync view skipped`, `carried ops ...` na linha `Render thread`; que a Frente não trava em `WaitRenderAtFrontDrain`; o `Park` de `query` (42 ms/s) cai; `rt_mark_range_*`; Ocarina na sacada e os 3 outros jogos de referência (FE, Pokopia, Bananza) sem regressão.
Custo esperado: por draw/clear: 1 `load` relaxado (`UnbudgetedLedgerMutations`) por reserva e `view_epoch` (+1) por método; por report/reset: nenhum pacote; por catch-up: `SyncViewEngine` e `SamplesPressure` só sob demanda. Nenhum A/B medido (nuvem não roda o jogo); orçamento de `perf-ledger.md` não lançado.
Lacunas locais decididas: abaixo (6).
Parei por: fim da entrega.
```

- **Desvios de 32.65/32.67 (e o motivo):**
  - `CarriedQueryArgs` guarda `type` e `flags` como `uint32_t` (o header puro não conhece `QueryType`); o rasterizador converte (`RunCarried`).
  - `has_pending_carried` desce **depois** do `Post` (pacote com as ops) e **depois** do dreno em `E` (`DrainCarriedOnEngine`, também com exceção), não "logo após o `TakeAll`": a Frente não pode passar com `E` ainda executando nem com o pacote ainda não postado. `WaitRenderAtFrontDrain` lê o flag **antes** de `WaitForAllPosted()` e repete até ver o flag baixo.
  - `CatchUpSteps` (template puro em `render_view.h`) fixa a ordem espera → dreno → sync → marca, para o mutante de `BC1-B1` existir; `CatchUpRender` o usa.
- **Lacunas locais decididas:** (1) `GateOnEngine` e `FlushCarriedOnBack` não drenam com `CacheLockMark::Held()` (E dentro da metade de um draw): a lista espera a próxima entrada; (2) `CanPostPacket()` é consultado antes de reservar (`TryPostReset`/`TryPostQuery` não passam mais por `BeginPostedPacket`); (3) a Frente espera as carregadas com `yield` e depois `sleep` de 50 µs, sem limite, com `LOG_ERROR` após 2 s; (4) `StoreConsumed` só chama o dreno com `front_waiting` ou `front_asks_carried`; (5) `PacketKind::Query`/`ResetCounter` e seus casos em `PlayOutsideDraw` ficam sem emissor (remover pede outro commit); (6) o texto `"progress cap"` não era afirmado por nenhum teste (o caso itera `OtherWaitNames`): acrescentei 1 CHECK do nome novo.
- **Sobreviventes achados e corrigidos antes de entregar:** `sd-needs-refresh-ignored`, `sd-query-tail-not-set`, `sd-reset-no-read-when-failing`, `sd-skipped-not-taken`, `sd-no-packet-not-printed`, `rt-memo-lookup-ignores-size`, `rt-memo-empty-inserted`; `sd-foreign-ignored` só morria no teste unitário e o diferencial de `BC1-B3` foi reforçado (R termina sozinho; relatos estrangeiros duplos) até derrubá-lo; 6 mutantes novos não compilavam (parâmetro sem uso) e foram refeitos.
- **Surpresa:** `ring_publish.cpp:181` (`idle_publishes > 0`, modelo de tempo isolado, não toca o código mudado) falhou 1 vez no `ASan` com a máquina carregada; a repetição e a rodada seguinte passaram (hipótese: sensível a carga).
- **Hipótese a medir:** `view_epoch` sobe em todo `CallMethod`, então `SyncViewEngine` só é pulado entre dois catch-ups sem nenhum método; a taxa de `sync view skipped` pode ser baixa em jogo com muito método (conferir no Windows antes de contar o ganho).
- **Não testado:** `SamplesStreamer::Pressure` (dedução de regiões, `L4-D15`) e o `NoteUnbudgetedMutation` dos 5 sítios (`vk_query_cache.cpp`) não compilam na nuvem; o modelo do teste os imita, e o `msvc-check` só os confere por sintaxe. As hooks de `gpu_split.cpp` (`StoreConsumed`, fim de anel) também.


<!-- moved from docs/draw-path-plan.md -->

### 32.83 Parecer do diff do Bloco Crítico 1 (32.69) sobre `666d4d1..cd3d735` (revisor, 2026-11-21)

**Veredito** — lote bloqueado. [B] abertos — `BC1-B4` e `BC1-B5`. BC1-0 e PD2-SYNC-DIRTY conferidos no
escopo deste diff. As duas correções abaixo são de PD2-RT-MEMO e PD2-CARRY.

- **[B] `BC1-B4` (PD2-RT-MEMO)** — a identidade do memo é o endereço do `MemoryManager`. O cache vive no
  rasterizador, `Prepare` só limpa quando muda a geração, e `BindChannel` limpa apenas `rt_marked_memory`
  (`render_pages.h:156–224`, `vk_rasterizer.cpp:578–600,613–618,5226–5229`). A geração começa em 1 em cada
  espaço (`map_generation.h`), e `MemoryManager` já tem um identificador de instância (`memory_manager.cpp:38–45`).
  Após reciclar o endereço da instância, o primeiro draw no espaço novo pode pular a tradução do mesmo
  endereço GPU e deixar de marcar páginas físicas diferentes. Com `macro_query_reads=stale`, essa marca
  participa da decisão de ler um report sem alcançar R (`vk_rasterizer.cpp:3143–3159`). A sonda reproduziu
  o hit com o cache real, duas instâncias lógicas no mesmo armazenamento e a mesma geração. Fecha quando
  a troca de instância impedir esse hit. Testar reutilização do endereço do objeto com nova identidade,
  mesma geração e tradução distinta, e preservar hit entre draws do mesmo espaço.
- **[B] `BC1-B5` (PD2-CARRY)** — uma exceção no primeiro carry aborta o restante do trailer e o corpo do
  pacote (`vk_rasterizer.cpp:2080–2085,2157–2163,2298–2306`). `Channel::Loop` guarda a exceção, avança
  `played` e toca o próximo pacote. `WaitRenderAtFrontDrain` só espera `WaitForAllPosted`, que não observa
  a falha (`render_thread.h:304–321,525–550`, `vk_rasterizer.cpp:2104–2135`). No caminho de E, uma falha
  também pode deixar parte da fila local sem executar e o sinal de pendência descer no desenrolamento
  (`render_view.h:1006–1028`, `vk_rasterizer.cpp:2058–2077`). São novos pontos de perda de trabalho já
  aceito na mesma unidade, mesmo com a exceção do canal tratada em um empréstimo futuro. Fecha com
  protocolo que preserve a ordem de todo trabalho aceito ou interrompa explicitamente os consumidores
  dependentes em E, R e na Frente. Injetar falha no primeiro de dois carries em R, com draw no mesmo
  pacote, pacote seguinte enfileirado e dreno da Frente. Cobrir também a falha durante o dreno em E.
- **[D] `BC1-D11` (estudo 7.1)** — `front_waiting` também sinaliza `WaitForSpace`, que só precisa de
  vaga no anel da Frente. `StoreConsumed` pode esperar slot em R ao postar `CarriedOnly` antes de avisar
  a Frente que já há vaga em E (`gpu_split.cpp:248–305`, `vk_rasterizer.cpp:1930–1951,2035–2055`).
  Separar espera por espaço do pedido de drenar carry. Medir pacotes avulsos por motivo (fila cheia,
  ociosidade ou dreno), além de ops avulsas: `carried_alone` soma `slot.carried.Size()`, e a meta <500/s
  do estudo é de pacotes. Conferir `StoreConsumed` sem dreno sob pressão do anel e o dreno já em dia.
- **[D] `BC1-D12` (estudo 7.3–7.5)** — confirmar custo com stats desligadas. `CarryOp` publica
  `has_pending_carried=true` a cada aceite, inclusive dentro de um trailer já pendente
  (`vk_rasterizer.cpp:1997–2019`). `CallMultiMethod` incrementa o epoch na entrada e volta a incrementá-lo
  em cada `CallMethod` do ramo genérico (`maxwell_3d.cpp:641–707`). Preservar publicação por transição
  e conferir as entradas que se delegam ao mesmo funil. O contador de mutações cobre os cinco sítios
  do ledger e `Pressure(true)` fica sob demanda. Medir releituras por motivo, recusas de samples e
  `sync_view_skipped`, porque uma queda de `Park` sozinha não comprova queda do custo de E.
- **A/B do Bloco 1.** Comparar Combo antes e depois do lote na mesma cena e política, pelo método de
  `measurement.md`. Conferir queda de trabalho de E mais `Park`, com `query`, `packet slot`, `draw slot`,
  taxa de pacotes e drenos/espera por espaço da Frente discriminados. Usar as metas do estudo 4, 6 e 7
  como referências, com imagem, cauda e zero alarmes de correção. WFI e Mesh são alvos do Bloco 2.
  Publicar o custo medido antes de atribuir ao lote o ganho de FPS.

**Rodou** — leitura dos cinco commits e do estudo, duas sondas C++ com os helpers de produção: hit após
reciclar o endereço e avanço do canal após falha injetada no carry. As sondas não executam o rasterizador.
**Não rodou** — harnesses, mutantes e `msvc-check` já relatados em 32.69. Build/jogo no Windows e A/B pendentes.


<!-- moved from docs/draw-path-plan.md -->

### 32.87 Parecer do micro-delta de BC1-B5 (32.86) sobre `53a880fd` (revisor, 2026-11-21)

**Veredito** — BC1-B5 fechado e diff do Bloco Crítico 1 aprovado. [B] abertos — nenhum.
Validação em jogo e A/B pendentes (32.83).

- **BC1-B5.** `MacroQueryReadIsStale` inclui o halt no predicado. Se E observa o halt na decisão,
  `FlushRegion` segue para `CatchUpRender` e lança. Se a decisão já aceitou o hit, a checagem antes
  do retorno intercepta o halt publicado entre as duas leituras. Isso impede o retorno ao
  `ReadBlockImpl` para a cópia do report nos dois casos
  (`render_view.h:1114–1134`, `vk_rasterizer.cpp:1399–1420,3147–3180`, `memory_manager.cpp:488–508`).
  Com o halt desligado, o hit elegível acrescenta duas leituras acquire e nenhuma espera por R.
- **Cobertura e medição.** O teste modela a borda da cópia nos três casos e a sonda de 32.86 exercitou
  o trecho de produção, inclusive o mutante da checagem final. Permanecem os critérios de 32.83 para
  `E + Park`, `CarriedOnly` por motivo, espera da Frente, imagem e cauda.

**Rodou** — leitura do diff de `53a880fd`, do teste e do relato 32.86, sem repetir as suítes, os mutantes
e o `msvc-check` já relatados. **Não rodou** — build completo, jogo e A/B no Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.90 Parecer do desenho do Bloco Crítico 3 (32.89) sobre `8f8d0ce` (revisor, 2026-11-21)

**Veredito:** bloqueado. [B] abertos: BC3-B1, BC3-B2, BC3-B3, BC3-B4. A retirada de `C3-E4` está confirmada
(`maxwell_3d.cpp:773–777`, `acquire_answer.h:536–540,599–618`). Nenhuma armadilha de `critical-path-study.md` 7 é
tocada. `LW-2b` está exato nos quatro casos, e conferi `list_page_copies.h:65–132`, `gpu_written_list.h:240–275` e
`buffer_cache.h:2467–2490,2623–2720`. Os [B] estão em `FM-1` (vida e alcance) e em `BC-U2`, que repete a forma de `BC-U1`.

- **[B] BC3-B1 (`FM-1`, vida da view):** `MemoryRead` é o alias de quatro sítios que fazem
  `const MemoryRead memory_read = [&]...`: `maxwell_3d.cpp:1396,1618,1785` e `macro.cpp:1357`. Com uma view não-dona, a
  view guarda o endereço de um lambda temporário, que morre ao fim da declaração. A view fica pendurada no hit de
  memória da macro. O desenho cita `kepler_compute.cpp`, que não constrói `MemoryRead`, e omite `macro.cpp`. Fecha
  quando: o construtor a partir de rvalue é `= delete`. Os quatro sítios passam a usar lambda nomeado + view.
  `macro.cpp` entra na lista de arquivos. Um `static_assert(!std::is_constructible_v<MemoryReadView, L&&>)` entra no teste.
- **[B] BC3-B2 (`FM-1`, span 1-shot):** `FrontRunMacro` lê `fs.parameters` também depois da execução.
  `consumed` (`maxwell_3d.cpp:1424`), a rota `macro_on_back` (`MOB::Decide`, `:1519`), `DeferWords` (`:1560`),
  `FrontVerifyAfter` (`:1565`) e `clear` (`:1567`) dependem dele. Se um deles ficar em `fs.parameters` com o span direto,
  a macro vai ao back sem parâmetros e a imagem sai errada, sem erro. Fecha quando: o desenho diz que `FrontRunMacro`
  recebe `std::span<const u32>` e lista todo uso acima como lido dele. O teste cobre o 1-shot com
  `macro_on_back=on` e `verify`.
- **[B] BC3-B3 (`BC-U2`, cobertura não fechada):** o caminho rápido de hoje lê a memória do jogo a cada bind
  (`buffer_cache.h:1394–1396`). Por isso ele é imune a escritas que o rastreador não vê. `keep` troca essa base pela
  confiança no rastreador, mas a lista de escritores termina em "ex.:". Há escritores fora dela sem
  `MarkRegionAsCpuModified`. O download de buffer do cache de texturas usa `WriteBlockUnsafe`
  (`texture_cache.h:1355`). O preenchimento `remap_const` de 1 ou 2 bytes em `maxwell_dma.cpp:107` escreve sem aviso
  algum. Sem um inventário fechado, a afirmação "Cobertura completa" fica como hipótese (5.4). Um escritor esquecido gera
  uniforme velho sem contador (5.1). Fecha quando: há um inventário fechado das escritas na memória do jogo em
  `src/video_core` e nos serviços (`WriteBlockUnsafe`, `Write<T>`, `device_memory.Write*`). Cada escritor sobe a geração
  ou tem prova e contador de que não cai em página de UBO, com um teste por subida nova. A alternativa é declarar `keep`
  como mitigação relaxada (4.1), que só é selecionável enquanto o inventário não fecha.
- **[B] BC3-B4 (`BC-U2`, a armadilha de `BC-U1`, `32.35`):** `keep` acrescenta `IsRegionCpuModified` +
  `DirtyGenerationSum` em cada bind (~15 mil por quadro: 2.902 draws × 5,34 UBOs). O hit exige `tracked`. Toda página de
  UBO que o motor escreve por CB data vira `CpuModified`, pelo caminho `WriteBlockCached(Memo)` → `FlushCaching` →
  `WriteMemory`, e o caminho rápido nunca a limpa, porque não chama `SynchronizeBuffer` (`buffer_cache.h:1376–1396`).
  A taxa de hit é então uma premissa não medida, num custo por draw em `E`. É a forma exata que regrediu em `BC-U1`. A
  estrutura ampliada já tem `MissStreakLimit`/`BypassBinds` (`uniform_stream_reuse.h:28–30`), mas o desenho não os leva
  para `keep`. Fecha quando: `keep` e `keep-verify` usam o bypass por sequência de misses e não tocam a tabela de 2,46 MiB.
  `keep-verify` conta as recusas por causa (`untracked`, geração, tick, endereço/tamanho). A rodada no Windows tem uma
  condição de parada escrita: com `provable/s` abaixo do limiar que o planejador fixar, não há A/B de `keep`.
- **[D] BC3-D1 (`LW-2b`, premissa do ganho):** `Finish()` é por corte. Uma única página do corte que caia por `Upload`,
  `Clear` ou `Inline` (~200/s) ou por `Incomplete` mantém o `Finish`. `stale_kind` guarda a última mutação, então a
  página `Cpu` que depois recebe `Upload` continua stale. Alternativa: na rodada, contar os cortes cujo único motivo de
  queda era `Cpu`, e acompanhar `FallbackIncomplete` e `Upload` depois de `LW-2b`.
- **[D] BC3-D2 (`LW-2b`):** mais hits geram mais espera de tick de cópia com o mutex preso
  (`ServeListPagesFromCopies`, hoje 42–70 ms/s). O ganho é `Finish` menos essa espera. Medir `copy_wait_ticks` junto.
- **[D] BC3-D3 (metas):** os −2,5 a −3,5 ms de `LW-2b` no estudo (`critical-path-study.md` 4, 1.1 ii) incluíam cortar o
  `split.Drain()`, que o desenho preserva. A meta conjunta de −5,5 a −8,0 ms fica, portanto, otimista. Com a saída de
  `C3-E4`, o maior item de `F ↔ E` (1.2, acquires `equal`, 686 + 1.052/s) fica sem dono. Alternativa: registrá-lo em
  `plan.md` ou `backlog.md`.
- **[D] BC3-D4 (`FM-1`, diagnóstico):** o estudo atribui o `new`/`free` a `std::vector`, mas `fs.parameters` usa
  `clear()` e mantém a capacidade (`maxwell_3d.cpp:1425`). A causa via `std::function` é plausível, mas é hipótese. O SBO
  do `std::function` do MSVC x64 é de 56 B, não de 32 B (hipótese, não conferida aqui), e com 9 refs (72 B) a alocação
  continua. Pare se: o perfil depois de `FM-1` ainda mostrar `operator new` sob `FrontRunMacro`. O contador de alocações
  do teste fica num TU próprio.
- **[D] BC3-D5 (`FM-1`, Fenômeno 2):** cortar tempo de `F` só rende se `E` espera `F`. Medir o `back not busy` e o
  `drain end to next publish`, não só a fatia de `FrontRunMacro`.
- **[D] BC3-D6 (`BC-U2`):** `StreamEpoch()` é `scheduler.CurrentTick()` (`vk_buffer_cache.cpp:1289`), lido em `E`. Com
  `render_thread=on`, R grava o draw postado depois. Rodar `keep-verify` também no Combo. O `FlushCaching` antes de todo
  bind (`vk_rasterizer.cpp:1173,1770,2228`) é o que torna a escrita de CB data visível ao rastreador. Escrever isso como
  invariante, com teste.
- **[D] BC3-D7 (circuit breaker):** `LW-2b` é a 3ª tentativa nas listas e `BC-U2` é a 2ª nos UBOs. As duas miram causas
  medidas, então não recomendo parar. Cada uma ganha um "Pare se" no desenho fechado.
- **Fora do diff:** nada.

**Rodou:** só leitura (desenho, estudo e código citado). **Não rodou:** harnesses e mutantes (desenho, sem código);
logs `103726`/`103343` não estão no repositório, e os números do estudo foram aceitos como relatados.


<!-- moved from docs/draw-path-plan.md -->

### 32.80 Auditoria do Bloco Crítico 2 contra o caminho crítico (revisor, 2026-11-21, sobre `e1ea2111`)

RT-M1 segue aprovado. PD2-WFI segue bloqueado por `BC2-B5` (32.79). A queda de espera é meta a medir no
Combo com o Bloco 1 implementado. As condições a seguir preservam o mecanismo de 32.65 e 32.67.

- **Frente e carry (estudo 4, 7.1 e 7.2).** Fechar `BC2-B5` com uma checagem do estado fatal nos retornos
  rápidos de corte, sem introduzir espera por R, consulta aos caches ou envio de carry nesses retornos.
  O ramo que já espera verifica o halt fora do destrutor. Preservar o pedido de carry e a verificação final
  no dreno que já espera, inclusive se o carry for publicado após a primeira espera. WFI aceito leva o carry
  no próprio slot em FIFO, sem `Fill`/`ApplyViewUpdate`. O caminho comum de `StoreConsumed` continua sem
  publicar pacote. A recusa legada drena o carry uma vez e preserva a guarda de reentrada antes de sincronizar
  a view. Testar lote comum, dreno e corte em dia, com e sem halt, contando esperas e pacotes `CarriedOnly`.
- **[D] `BC2-D1`, reserva (estudo 7.3 e 7.4).** Em 32.72, debitar pelo superconjunto `tail_has_report`
  sem atualizar a previsão após WFI aceito pode recolocar `query` e `wait for idle` em `Park`. Na sonda
  com o `Ledger` real, início com quatro vagas, margem de uma, um report e quatro WFIs sem report novo,
  houve um selo real. Aplicar literalmente só o débito de 32.72 deixou a previsão em uma vaga contra três
  reais e recusou o quarto WFI. Após aceitar, o orçamento pode marcar a previsão do tail sem report para a
  próxima operação em FIFO. Preservar os limites inferiores de slices e reports quando não houver prova
  para devolvê-los. Manter o contador de mutações e `!HasUnplayedWork()` de 32.67 e reancorar só sob demanda.
  O diferencial deve conferir também a recusa falsa desse caso e o reset após WFI, além de impedir estouro.
- **[D] Custo por report, replay e lookup (estudo 3.3, 4 e 7.5).** Medir o custo com stats desligadas.
  Registrar cada página distinta uma vez por janela de sincronização, cobrindo as duas páginas quando um
  report cruza a borda. A drenagem de carry não deve repetir a inserção nem consumir o limite por duplicata.
  Concentrar coalescência, resolução e pinagem nos WFIs que têm destinos. No replay de pacote sem alvos nem
  junções retidas, evitar varrer a tabela ou tomar `retention_mutex` só para descobrir que não há trabalho.
  Em RT-M1, contar os casos que antes recusavam conversão de índice antes do lookup (32.72). A classificação
  em duas etapas pode mover custo de volta para E se consultar ou construir um pipeline duas vezes no legado.
- **A/B do lote na sacada (estudo 2, 4 e 6).** Comparar Combo com Bloco 1 contra Combo com Blocos 1+2, mesma
  política, cena e dia, pelo método de `measurement.md`. A meta histórica é tirar até ~2,9 ms/quadro de
  `Park` em WFI e Mesh. Conferir que cai o total de trabalho de E mais `Park`, sem deslocar espera para
  `query`, `packet slot`, `draw slot` ou drenos da Frente. Ler `CarriedOnly`, taxa de pacotes, recusas por
  causa, selos cobrados e reais, páginas distintas/excedentes e alarmes de correção. Conferir imagem, tempo
  de quadro e cauda. Comparar perfis também sem estatísticas quando a atribuição do custo for ambígua. Se
  cai uma espera e o custo reaparece em outra, localizar o sítio antes de considerar o ganho atingido.

**Rodou** — leitura do desenho, do estudo e do código. Sonda C++ de `Samples::Presync` com quatro WFIs e
um selo real, comparada ao débito descrito em 32.72. **Não rodou** — harnesses, mutantes e `msvc-check`
(revisão de desenho). O A/B depende da implementação e do Windows.


<!-- moved from docs/draw-path-plan.md -->

### 32.91 Complemento do parecer 32.90: o Bloco Crítico 3 contra os Blocos 1 e 2 (revisor, 2026-11-21, sobre `08dbb74`)

**Veredito:** continua bloqueado por BC3-B1–B4. Nenhum [B] novo. O cruzamento foi feito com o Bloco 1 entregue
(`52015f3`, `63d6a6c`, `cd3d735`, `c61e87b`, `53a880f`) e com o desenho fechado do Bloco 2 (`32.72`, `32.76`, `32.78`,
`32.81`), que ainda está em implementação.

- **[D] BC3-D8 (`BC-U2`, thread):** "roda inteiramente em `E`" (32.89, 3.4) é falso. Nos corpos emprestados, R roda o
  draw inteiro: `LendDraw`, `vk_rasterizer.cpp:1337–1356`, para `DrawIndirect`, `DrawTexture` e o que o `RT-M1` ainda
  devolve ao legado. O bind de UBO roda então em R, sob `buffer_cache.mutex`. A tabela fica serializada pelo mutex, mas o
  contrato tem de dizer "E ou R, sob o mutex", sem assert de thread. O `keep-verify` também roda em R.
- **[D] BC3-D9 (`BC-U2`, vida da região reusada):** o hit com `slot.tick == StreamEpoch()` é seguro sob
  `render_thread=on` por causa do `CappedTicks` do Bloco 1 (`PD2-E4-B3`, `render_thread.h:832–872`,
  `vk_scheduler.h:249–256`). `Free(T)` exige um cap `C > T` completo. Quando um cap desses é publicado, o tick aberto já é
  maior que `T`, e o reuso seguinte erra o tick. Logo, todo reuso com tick `T` é gravado num tick que esse cap cobre. A
  prova depende de `StreamEpoch()` e do cap lerem a mesma fonte (`master_semaphore->CurrentTick()`,
  `vk_buffer_cache.cpp:1289`). Alternativa: o desenho fechado cita essa dependência no lugar de "já validados em `BC-U1`".
  Um teste prova que o reuso depois da publicação de um cap maior que `T` dá miss.
- **[D] BC3-D10 (`BC-U2`, `keep-verify`):** a comparação contra `slot.ref.mapped` lê memória de GPU write-combined. Foi
  isso que tornou lento o `verify` de `BC-U1` (registro, `ARGON-D1`). Ela distorce o tempo da rodada de `provable/s` e
  também roda em R (D8). Alternativa: só em `keep-verify`, guardar por slot um hash dos bytes em RAM no miss e comparar o
  hash dos bytes do jogo no hit.
- **[D] BC3-D11 (`BC-U2` com `PD2-WFI`):** com o WFI postado, R copia os valores de query para destinos que E obteve.
  O hit do `keep` (e o caminho rápido de hoje) só fica certo se E marcar esses destinos como `GpuModified` na obtenção,
  antes do próximo bind, e não quando R toca. Alternativa: o desenho fechado do Bloco 3 cita isso como dependência do
  Bloco 2, e o `keep-verify` roda no Combo com o WFI postado.
- **[D] BC3-D12 (`LW-2b` no Combo):** a cópia do produtor não é gravada com pacote em jogo ou comandos abertos (AUD-D1,
  `RecordListedPageCopies`, contador `copy_skipped_unordered`, log em `c204388`). Um tick não submetido também recusa
  (`copy_fallbacks_tick`). O `RT-M1` e o `PD2-WFI` aumentam o trabalho postado. O ganho de `LW-2b` no Combo fica limitado
  por esses dois contadores, que entram na rodada ao lado de `FallbackStale(Cpu)`. A preservação do `split.Drain()` e do
  `ThrowIfFatalHalt` nos três ramos de `WaitListCut` (32.81) não muda: `ServeListPagesFromCopies` roda depois.
- **[D] BC3-D13 (`FM-1` com o Bloco 1):** não há conflito. O `++view_epoch` de `PD2-SYNC-DIRTY` fica no `CallMultiMethod`
  e no `ProcessMacro` do lado de trás (`c61e87b`). O `FrontCallMultiMethod` não o toca, e o corpo do lambda de leitura,
  incluindo o caminho do halt de `BC1-B5` via `FlushRegion`, só passa a ser chamado pela view. O sítio de
  `maxwell_3d.cpp:1618` roda em E (`macro_on_back`), então o `FM-1` também tira alocação de E, desde que BC3-B1 feche.
  Tanto `task` quanto `mesh` (`RT-M1`) ocupam os slots de estágio de vértice e de tesselação (`vk_graphics_pipeline.cpp:165`). Os misses
  entre draws de mesh e de vértice são esperados e corretos, porque a chave tem endereço, tamanho e geração.
- **[D] BC3-D14 (ordem):** o Bloco 2 edita `buffer_cache.h` (gancho de `RetainCommandBuffer` em `DeleteBuffer`) e o
  `BufferOperations` do WFI, e o Bloco 3 edita o mesmo arquivo (`BC-U2`, as subidas de geração e `LW-2b`). Por
  `AGENTS.md` 2, o Bloco 3 só vai ao codador depois que o relato 32.88 entrar no `dev`, e sobre ele.

**Rodou:** só leitura (os commits do Bloco 1 citados, o código e as seções do Bloco 2). **Não rodou:** o código do
Bloco 2, que não está no `dev`; harnesses e mutantes (desenho).


<!-- moved from docs/draw-path-plan.md -->

### 32.93 Parecer do delta do Bloco Crítico 3 (32.92) sobre `8ca18eb` (revisor, 2026-11-21)

**Veredito:** bloqueado. [B] abertos: BC3-B5 e BC3-B6, os dois nascidos no delta. BC3-B1, BC3-B2 e BC3-B4 estão
fechados. BC3-B3 fecha na parte da declaração e da cobertura nomeada, mas a forma das duas subidas novas abre o
BC3-B5. Os [D] de 32.90 e 32.91 foram incorporados.

- **BC3-B1, fechado.** O overload `const F&&` deletado pega o rvalue. O lambda nomeado nos quatro sítios cobre a vida da
  view durante `Execute`/`ExecuteDecoded`, que são síncronos.
- **BC3-B2, fechado.** Todo uso listado (`maxwell_3d.cpp:1417–1425,1519–1567`) lê de `params`. O chamador por palavra
  (`:1159–1161`) passa `std::span{fs.parameters}`, e a troca de assinatura obriga isso na compilação.
- **BC3-B4, fechado.** O bypass vem antes das consultas ao rastreador, a arena de `BC-U1` não é instanciada, o verify usa
  hash em RAM, as recusas são contadas por causa e há um "Pare se" para cada item.
- **[B] BC3-B5 (subidas de geração fora do buffer cache, sem trava):** `dirty_gen` e `top_tier` são estado do buffer
  cache sem atomicidade de leitura e escrita (`word_manager.h:445–447`, `memory_tracker_base.h:162–181`). Eles só são
  coerentes sob `buffer_cache.mutex`. O `remap_const` de `maxwell_dma.cpp:107` roda em E sem trava nenhuma. O download
  de `texture_cache.h:1355` roda em `PopAsyncFlushes`, na thread de fences, com as duas travas
  (`fence_manager.h:327–332`), mas o cache de texturas não alcança o rastreador do buffer cache. "Chamar
  `MemoryTracker::RaiseDirtyGenerationRange`" nesses dois sítios vira corrida de dados (`AGENTS.md` 5.2) ou acoplamento
  novo entre os caches. Fecha quando: o desenho diz por qual entrada cada sítio sobe a geração. Por exemplo, um
  `BufferCache::NoteGuestWrite(addr, size)` que exige a trava, chamado em `maxwell_dma` por um método do rasterizador que
  toma `buffer_cache.mutex` com `CacheLockMark` (`PD2-E4-B2`), e no download do cache de texturas por um gancho chamado
  dentro do `PopAsyncFlushes` do `fence_manager`, onde a trava já está tomada. Fecha também quando o desenho diz que
  thread chama cada um e tem um teste sob TSan no `frame-stats-harness`.
- **[B] BC3-B6 (obrigações de 4.1 da mitigação `keep`, `planner.md` 5):** a linha do log com o valor efetivo falta.
  Hoje o construtor imprime `verify` para `Verify` e `on` para qualquer outro modo diferente de `Off`
  (`buffer_cache.h:79–96`), então `keep` sairia no log como `on` (`AGENTS.md` 5.6). Faltam também, escritos na
  declaração, o que fica relaxado e para quem e a evidência de que cabe. Por exemplo: "bytes de UBO podem ficar velhos
  se um escritor não inventariado tocar a página; o exato (`off`) custa os ~2 ms/f medidos em `stage buffers`" (32.35).
  Fecha quando: a linha do log nomeia `keep` e `keep-verify`, diz que é relaxado e aponta para 32.92, e a declaração em
  32.92 traz esses dois itens.
- **[D] BC3-D15 (`FM-1`):** `template <class F> MemoryReadView(F&)` também vence o construtor de cópia quando a origem é
  uma view lvalue não-const, porque `F` é deduzido como `MemoryReadView`. A view passa a apontar para outra view local.
  Hoje ainda funciona, porque o uso é síncrono, mas é um nível de indireção a mais e fica frágil. Alternativa: restringir
  com `requires (!std::is_same_v<std::remove_cvref_t<F>, MemoryReadView>)`.
- **[D] BC3-D16 (`BC3-D11`):** marcar os destinos do WFI como `GpuModified` em E é uma obrigação do código do Bloco 2,
  não do Bloco 3. Eu confiro na revisão do diff do Bloco 2 (32.88). Se o código só marcar em R, o `keep` não entra no
  Combo até que isso seja corrigido.

**Rodou:** só leitura (32.92 e o código citado). **Não rodou:** harnesses e mutantes (desenho).


<!-- moved from docs/draw-path-plan.md -->

### 32.72 Fechamento corrigido do Bloco Crítico 2 (`RT-M1` e `PD2-WFI`) — delta sobre `BC2-B1`..`BC2-B5` e `BC2-D1` (planejador, 2026-11-21; sobre `434431e`, substitui `32.70` no registro)

Todos os cinco `[B]` (`BC2-B1`..`BC2-B5`) e o `[D]` (`BC2-D1`) de `32.71` aceitos e fechados abaixo; rótulo `32.69` segue reservado ao relato do Bloco Crítico 1.

#### 1. Commit 1 — `RT-M1` (localizada): fecha `BC2-B1`
- **Classificação em duas etapas (`BC2-B1`, `vk_rasterizer.cpp:1610–1656`):**
  1. **Etapa 1 (pré-lookup de pipeline):** calcula `const bool raw_index_conversion = quads || byte_indices;`, mas deixa `facts.index_conversion = false` na primeira chamada a `RV::Classify(facts)` (mantendo `posting`, `view_seeded`, `diagnostic`, `inline_index`, `condition`, `transform_feedback`, `buffer_sync`). Assim, um draw de Mesh com quads ou índices de 8 bits **não** é recusado antes de `CurrentGraphicsPipeline()`.
  2. **Etapa 2 (pós-lookup de pipeline):** após `pipeline = CurrentGraphicsPipeline()`, lê `const bool mesh = pipeline->IsMeshPipeline();`, atribui `facts.index_conversion = !mesh && raw_index_conversion;` (vértices continuam sendo emprestados em `IndexConversion`; Mesh não), pula `IsIndirectResetShader()` para Mesh, e roda a segunda `RV::Classify(facts)` (onde `facts.mesh` não gera mais empréstimo; `transform_feedback` e `texel_buffers` continuam emprestando).
  3. **Limites de Task/Mesh e emissão:** para `mesh`, roda `MeshDraw::LaunchOf` + `MeshDraw::CheckDraw(device.MeshLimits(), mesh_draw)` exatamente como `PrepareDraw:1143–1158` (na recusa retorna `false` ao legado); grava `slot.is_mesh = true; slot.mesh_groups = mesh_launch.groups;` (sem conversão), emite os avisos únicos + `MeshStats::NoteDraw` em `E`, e em `PlayDraw` (`:2033`) chama `cmdbuf.DrawMeshTasksEXT(slot.mesh_groups, 1, 1)`.
- **Teste + mutante obrigatórios (`render_view.cpp`):** função pura `ClassifyTwoStage` cobrindo Mesh + quads/8-bit indices (postado, `mesh_launch.groups` original preservado), vértices + quads/8-bit indices (emprestado `IndexConversion`), Mesh + limites Task/Mesh excedidos (recusado) e Mesh + TFB/texel buffers (emprestado); mutante recolocando `raw_index_conversion` na Etapa 1 tem de falhar.

#### 2. Commit 2 — `PD2-WFI` (contrato): fecha `BC2-B2`, `BC2-B3`, `BC2-B4`, `BC2-B5` e `BC2-D1`
- **Ordem de slot, `Detach` e `Played::Done()` (`BC2-B2`):**
  1. Em `TryPostWaitForIdle()`: verificar elegibilidade (abaixo) e **chamar `BeginPostedPacket()` primeiro** (valida `OnLender()`, `!OnRender()`, `render_view->engine != nullptr`, `maxwell3d != nullptr`, aguarda slot livre e atribui `slot.number`) **antes** de `capped_ticks.Arm`, `submit_gate.BeginPrepare()` e `DrawCommandsScope`.
  2. Sob `buffer_cache.mutex` + `CacheLockMark` + `SetDeferRetireWaits(true)` + `DrawCommandsScope`: após resolver destinos e `AccumulateFlushes()`, chamar explicitamente `buffer_cache.runtime.DetachDrawCommands(slot.cont.commands)` (e marcar `scope` como destacado). Em qualquer recusa ou exceção antes de `Post`, descartar `slot.cont.commands` de forma segura (sem deixar comandos pendentes em `buffer_cache.runtime`).
  3. Em `PlayOutsideDraw` (`vk_rasterizer.cpp:1851`): para `PacketKind::WaitForIdle`, **não** chamar `played.Done()` antes do `switch`; chamar `played.Done()` **somente depois** de `PlayCarried(slot)` + `ReplayDetached(slot.cont.commands.For(slot.number))` + `NotifyWFISamplesOnly()` + barreira WFI.
  - **Teste + mutantes:** slot reciclado + upload necessário no WFI; mutante sem `Detach` e mutante publicando `played.Done()` antes da gravação têm de falhar.
- **Tentativa estável de `BufferOperations`, junção posterior e retenção por tick Vulkan (`BC2-B3`):**
  1. Dentro de `buffer_cache.BufferOperations([&] { slot.wfi_targets.clear(); ... })`, limpar `slot.wfi_targets` no **topo** da lambda (como `vk_query_cache.cpp:1683`), publicando apenas os destinos da tentativa estável final.
  2. **Retenção até conclusão Vulkan (`WfiTargetRetention`, cabeçalho puro em `render_view.h` + gancho em `BufferCacheRuntime::RetainCommandBuffer` chamado por `BufferCache::DeleteBuffer`, `buffer_cache.h:3538`):** `TryPostWaitForIdle` registra os `VkBuffer` de `slot.wfi_targets` como pinados para o pacote `slot.number`. Se um `DeleteBuffer` (em junção durante a preparação, em pacote posterior `N+1` ou em GC) apagar um buffer cujo handle esteja pinado por WFI não concluído, `RetainCommandBuffer` move o `Buffer` para `wfi_retained` (em vez de `delayed_destruction_ring`, que avança por quadro). Em `R`, logo após `SyncValues` gravar as cópias do pacote `N`, marca o tick Vulkan real (`scheduler.CurrentTick()`) nos pinos daquele pacote; `BufferCacheRuntime::TickFrame` só destrói entradas de `wfi_retained` quando `scheduler.IsFree(gpu_tick)` for `true`. E numa junção no pacote `N+1`, o `CopyBuffer(B_1 → B_2)` de `slot[N+1].cont.commands` repete **depois** do `SyncValues` do pacote `N` em `B_1`, preservando ordem e offsets.
  - **Testes:** junção na preparação (retry de `BufferOperations`), junção no pacote seguinte (`N+1`) e conclusão Vulkan atrasada (não destrói enquanto `!IsFree(gpu_tick)`).
- **Isolamento de `TFB` e demais streamers (`BC2-B4`):**
  1. Em `R`, `PacketKind::WaitForIdle` **não** chama `query_cache.NotifyWFI()` sobre todos os streamers: chama **`query_cache.NotifyWFISamplesOnly()`**, que só consulta/presynca/sincroniza `SamplesStreamer` — **nunca** entra em `TFBCounterStreamer::SyncWrites`/`CloseCounter`/`pending_sync` nem em `Payload`/`Primitives`.
  2. Em `TryPostWaitForIdle()`: além de `!OtherStreamersHavePendingSync()`, exige `maxwell3d->regs.transform_feedback_enabled == 0 && !tfb_active_since_wfi` (flag levantada quando `transform_feedback_enabled != 0` em qualquer draw/método e limpa quando `WaitForIdle` roda no legado em `E`). Qualquer transição de TFB entre o último draw e o WFI cai no caminho legado com `R` em dia; dois WFIs consecutivos com `R` atrasada nunca tocam `TFB::pending_sync`.
  - **Testes:** dois WFIs consecutivos com `R` atrasada (zero acesso a TFB) e transição de `transform_feedback_enabled` caindo no legado.
- **Cobertura completa de admissões de samples + faixa de 4/8 B + zero perda silenciosa em miss (`BC2-B5`):**
  1. **Funil único `NoteSamplesSyncRange(DAddr addr, std::size_t width)`** em `PostedDraws`: chamado em **toda** admissão de `ZPassPixelCount64` — `TryPostQuery`, recusa/legado de `Query`, recusa/legado de `QueryAtDevice` (`vk_rasterizer.cpp:2785–2792`) e `DrainCarriedOnEngine` (idempotente). Adiciona todas as páginas de 4 KiB tocadas por `[addr, addr + width)` (`width` = 4 ou 8 B, `sample_segments.h:50`, incluindo ambas as páginas se cruzar borda de 4 KiB).
  2. Em `SamplesStreamer::SyncWrites()` sob `t_wfi_sync_targets`: verificar cobertura em `t_wfi_sync_targets` **antes** de marcar `query->flags |= IsHostSynced` (`vk_query_cache.cpp:406`). Se algum intervalo faltar (invariante: deve ser 0), **não** marcar `IsHostSynced` e recolocar o pacote/report como pendente para a próxima sincronização em `E` (zero perda silenciosa do valor), emitindo `LOG_ERROR` com orçamento e incrementando `RV::checks.wfi_sync_target_misses` (alarme na linha `Render thread`).
  - **Testes:** mistura de report postado + legado (`Query` e `QueryAtDevice`), report de 4/8 B cruzando borda de página de 4 KiB, e miss injetado preservando `IsHostSynced == false` e o valor pendente.
- **Orçamento e `SealCause::Sync` (`BC2-D1`):** aceito — `TryReserveWfi` usa `!HasUnplayedWork()` e `UnbudgetedLedgerMutations()` (`32.67`), descontando `--room.packets` quando `room.tail_has_report`; `SealCause::Sync` é aceito em pacote postado **exclusivamente** no `Presync` do WFI postado; diferencial de 40 seeds estendido para cobrar selo real após carry + WFIs consecutivos no limite; contadores de recusas de reserva e páginas excedentes por report para o A/B Windows pós-Bloco 1.


<!-- moved from docs/draw-path-plan.md -->

### 32.76 Delta de fechamento de `PD2-WFI` (`BC2-B2`, `BC2-B3`, `BC2-B5`) sobre `32.75` (planejador, 2026-11-21; sobre `480c756`)

1. **[B] `BC2-B2` (janela entre consumir marca de CPU suja e gravar a cópia no staging):**
   - Expor em `BufferCache` um helper de 1 linha `void MarkRegionAsCpuModified(DAddr addr, u64 size)` (`memory_tracker.MarkRegionAsCpuModified(addr, size)`).
   - No `catch (...)` de `TryPostWaitForIdle()` (ainda sob `buffer_cache.mutex`, antes do `SCOPE_EXIT` que chama `DetachDrawCommands`): para cada intervalo coalescido `[first, second)` tocado pela preparação, chamar **`buffer_cache.MarkRegionAsCpuModified(first, second - first)`**. Em seguida o `SCOPE_EXIT` destaca o prefixo já gravado em `slot.cont.commands`, posta `slot.wfi_prepared = false` para `R` reproduzir o prefixo em ordem única, solta a trava, chama `CatchUpRender(WaitForIdle)` e roda o WFI legado — onde `FullSynchronize` encontra a página ainda marcada como CPU suja e grava a cópia cujo staging havia falhado (enquanto as cópias já codificadas no prefixo já foram reproduzidas por `R` uma única vez).
   - **Teste obrigatório:** injetar falha no staging **entre** `SynchronizeBuffer` consumir a marca de CPU suja e `RecordCopy`: verificar que `MarkRegionAsCpuModified` restaura a marca, o prefixo roda uma vez em `R`, e o WFI legado envia os bytes reais sem perda.
2. **[B] `BC2-B3` (retenção mesmo com `active_wfi_refs == 0` enquanto `max_gpu_tick` seguir pendente na GPU, com sincronização `E ↔ R`):**
   - Proteger `WfiTargetRetention` com um `std::mutex retention_mutex` próprio (ordem estrita de trava: `buffer_cache.mutex → retention_mutex` em `E`; `R` só toma `retention_mutex`, nunca `buffer_cache.mutex` — zero deadlock).
   - Uma entrada permanece na tabela até `TickFrame` confirmar **`active_wfi_refs == 0 && pending_delete_packet == 0 && scheduler.IsFree(max_gpu_tick)`** (só então é apagada).
   - Em `RetainCommandBuffer(Buffer& b)` (chamado por `DeleteBuffer` em `E`): retém `b` sempre que **a entrada existir na tabela** (isto é, **`active_wfi_refs > 0 || !scheduler.IsFree(entry.max_gpu_tick)`**, cobrindo o caso em que `R` já gravou `N` e zerou `active_wfi_refs`, mas `tick_N` ainda está pendente na GPU quando `N+1` apaga `B1`!), movendo `b` para `entry.deleted_buffer` e gravando `entry.pending_delete_packet = current_posting_packet` (`N+1`).
   - Em `R`, ao fim de `ReplayDetached` de `N+1`, toma `retention_mutex`, zera `pending_delete_packet = 0` e atualiza `entry.max_gpu_tick = max(entry.max_gpu_tick, scheduler.CurrentTick())`.
   - **Teste obrigatório (além dos de `32.74`):** `N` já gravado em `R` (`active_wfi_refs == 0`), GPU atrasada (`!IsFree(tick_N)`), `N+1` apagando `B1` → `RetainCommandBuffer` retém `B1` e só destrói após `IsFree(max(tick_N, tick_{N+1}))`.
3. **[B] `BC2-B5` (interrupção terminal explícita antes de QUALQUER consumidor — inclusive `DrawIndirect` e `cont.commands`):**
   - Mantém a recusa antes de postar por `wfi_sync_pages_uncertain` e o pin `sync_missed_pin` impedindo `Ledger::Retire` de reciclar o snapshot.
   - Em miss inesperado em `SamplesStreamer::SyncWrites` em `R` (invariante: 0): não marca `IsHostSynced`, grava `LOG_CRITICAL`, incrementa `RV::checks.wfi_sync_target_misses`, levanta `posted_draws->wfi_sync_miss_halt.store(true, std::memory_order_release)` e **retorna sem gravar a barreira WFI**.
   - **Interrupção terminal explícita (zero trabalho pulado silenciosamente, zero consumidor lendo bytes antigos):**
     - Em **`R` (`PlayPosted`, no topo antes de `PlayDraw`, `PlayOutsideDraw`, `ReplayDetached` e `PlayCarried`):** se `wfi_sync_miss_halt.load(acquire)` for `true`, retorna imediatamente **sem gravar absolutamente nada** (nem `cont.commands`, nem cópia de junção, nem draw, nem clear).
     - Em **`E` (na saída de `CatchUpRender` após `WaitPlayedSlept` — o que cobre `DrawIndirect` via `LendDraw → CatchUpRender` e toda entrada legada — e no topo de `TryPost*`):** se `wfi_sync_miss_halt.load(acquire)` for `true`, lança exceção/interrupção terminal explícita (`std::runtime_error("[RenderThread] PD2-WFI sync target miss: halted before consumer")`) antes de devolver controle a qualquer consumidor (`DrawIndirect`, `LendDraw`, `TryPostDraw`, etc.).
   - **Teste obrigatório:** injetar miss com `DrawIndirect` emprestado (`LendDraw → CatchUpRender`) **e** com cópia de junção da faixa afetada em `cont.commands` de pacote já enfileirado: verificar que o snapshot fica pinado (`sync_missed_pin`), `R` grava **0** comandos (nem `cont.commands` nem o draw), e `CatchUpRender` dispara a interrupção terminal explícita antes de o `DrawIndirect` executar.


<!-- moved from docs/draw-path-plan.md -->

### 32.78 Delta final de `PD2-WFI` (`BC2-B2` e `BC2-B5`) sobre `32.77` (planejador, 2026-11-21; sobre `b488739`)

`RT-M1` aprovado (`32.73`) e `BC2-B3` fechado (`32.77`). Abaixo o fechamento terminal unificado dos dois últimos `[B]` (`BC2-B2` e `BC2-B5`) usando um único atômico `std::atomic<bool> wfi_fatal_halt{false}` em `PostedDraws`:

1. **[B] `BC2-B2` (encerramento explícito na falha inesperada após o ponto sem retorno, sem `MarkRegionAsCpuModified` e sem retomar pelo legado):**
   - Retira-se a tentativa de restauração via `MarkRegionAsCpuModified` de `32.76` (evita subir bytes antigos de um report A já sincronizado na mesma página).
   - Se `ObtainCPUBuffer` / alocação de staging lançar exceção dentro de `DrawCommandsScope` (após o ponto sem retorno): (i) o `SCOPE_EXIT` chama `buffer_cache.runtime.DetachDrawCommands(slot.cont.commands)` e encerra o escopo (impedindo `~DrawCommandsScope` de tentar `EndDrawCommands()` em `E` sob `buffer_cache.mutex`, zero espera por `R` sob a trava); (ii) o `catch (...)` grava `LOG_CRITICAL`, levanta `posted_draws->wfi_fatal_halt.store(true, std::memory_order_release)` (impedindo `R` e a Frente de continuar), limpa `slot.cont.commands` e `slot.wfi_targets` sem postar o slot, solta `buffer_cache.mutex` e `PrepareScope`, e **relança (`throw;`)** a exceção — encerrando explicitamente o stream sem retomar nem cair no WFI legado (como o `WaitForIdle` legado já faz ao propagar exceção de alocação).
   - **Teste obrigatório (`render_view.cpp`):** injetar falha de staging entre `SynchronizeBuffer` consumir a marca de CPU suja e `RecordCopy`: verificar zero espera por `R` sob `CacheLockMark`, nenhum `EndDrawCommands()` em `E`, `wfi_fatal_halt == true`, e exceção propagada explicitamente sem retomar o stream nem executar o WFI legado.
2. **[B] `BC2-B5` (interrupção terminal também na saída de `WaitForRenderAtDrain` para a Frente com `E` ociosa):**
   - Mantém a recusa antes de postar por `wfi_sync_pages_uncertain` e o pin `sync_missed_pin` impedindo `Ledger::Retire` de reciclar o snapshot.
   - Um miss inesperado em `SamplesStreamer::SyncWrites` em `R` levanta o mesmo `posted_draws->wfi_fatal_halt.store(true, std::memory_order_release)`, grava `LOG_CRITICAL`, incrementa `RV::checks.wfi_sync_target_misses` e retorna sem marcar `IsHostSynced` nem gravar a barreira WFI.
   - **Todos os 4 pontos de saída/consumo verificam `wfi_fatal_halt.load(std::memory_order_acquire)`:**
     1. **`R` (`PlayPosted`, topo):** retorna imediatamente sem gravar nada (nem `cont.commands` / cópia de junção, nem draw, nem clear), permitindo que `WaitForAllPosted()` termine sem deadlock.
     2. **`Frente` (`front_drain_hook` / `WaitForRenderAtDrain()`, chamado em `GpuSplit::Drain:345`, `WaitUntil:372`, `WaitListCutSlow:412`):** imediatamente após `render_thread->WaitForAllPosted()`, se `wfi_fatal_halt.load(acquire)` for `true`, lança `std::runtime_error("[RenderThread] PD2-WFI fatal halt: front drain aborted before consumer")` **antes** de `GpuSplit::Drain` retornar ou chamar `EnterFrontDrain()` — bloqueando a leitura de semáforo em `puller.cpp:540–549` mesmo com `E` ociosa.
     3. **`E` e `Frente` (`CatchUpRender`, na saída após esperar `R`, incluindo `!OnLender()`):** lança `std::runtime_error` antes de retornar a `LendDraw`/`DrawIndirect` ou qualquer entrada legada.
     4. **`E` (topo de `TryPost*`):** lança `std::runtime_error`.
   - **Teste obrigatório (`render_view.cpp`):** injetar miss com (a) `E` ociosa e Frente aguardando `WaitForRenderAtDrain()` / `GpuSplit::Drain` (aborta com exceção explícita antes de autorizar leitura de semáforo, sem deadlock), (b) `DrawIndirect` via `LendDraw → CatchUpRender`, e (c) cópia de junção em `cont.commands` de pacote já enfileirado em `R` (`0` comandos gravados e snapshot pinado por `sync_missed_pin`).


<!-- moved from docs/draw-path-plan.md -->

### 32.81 Delta final de `PD2-WFI` (`BC2-B5`) e incorporação da auditoria `32.80` (planejador, 2026-11-21; sobre `62a3a5d`)

Fecha o único `[B]` restante do Bloco Crítico 2 (`BC2-B5` em `32.79`, nos três ramos do corte de command lists) e incorpora ao contrato todos os pontos da auditoria de caminho crítico `32.80` (`RT-M1` já aprovado em `32.73`; `BC2-B2`, `BC2-B3` e `BC2-B4` já fechados).

1. **Fechamento de `BC2-B5` no corte de command lists e preservação da Frente/carry (`32.79` + `32.80` estudo 4, 7.1 e 7.2):**
   - **Estado fatal único legível na Frente sem espera:** expor em `RenderThread` (`src/video_core/render_thread.h`) o flag atômico de halt terminal `inline std::atomic<bool> wfi_fatal_halt{false};` (resetado na criação/destruição de `RasterizerVulkan` e levantado com `memory_order_release` em qualquer miss/exceção terminal de `PD2-WFI`, `32.78`), junto ao helper inline:
     ```cpp
     inline void ThrowIfFatalHalt() {
         if (wfi_fatal_halt.load(std::memory_order_acquire)) [[unlikely]] {
             throw std::runtime_error("PD2-WFI: fatal halt published");
         }
     }
     ```
     No caso comum (`wfi_fatal_halt == false`), custa **1 leitura atômica** — **zero espera por `R`, zero consulta a caches e zero envio de carry**.
   - **Os três ramos do corte (`gpu_split.h:284–288` e `gpu_split.cpp:404–432`):**
     1. **Retorno rápido em `GpuSplit::WaitListCut()` (`cut_target <= consumed_cache`, `gpu_split.h:284–288`):** no ramo `else` (quando não chama `WaitListCutSlow()`), chamar `RenderThread::ThrowIfFatalHalt();` antes de retornar. Se o halt já foi publicado por `R` ou `E`, lança `std::runtime_error` antes de `DmaPusher` classificar ou ler a entrada (`dma_pusher.cpp:198–237`); sem halt, preserva a saída rápida sem esperar por `R` e sem publicar carry.
     2. **Retorno cedo em `GpuSplit::WaitListCutSlow()` (`!active || consumed_cache >= cut_target`, `gpu_split.cpp:405–408`):** chamar `RenderThread::ThrowIfFatalHalt();` antes do `return;` (mesma garantia: zero espera por `R` e zero carry quando `wfi_fatal_halt == false`).
     3. **Ramo que espera em `GpuSplit::WaitListCutSlow()` (`gpu_split.cpp:409–432`):** **remover o destrutor RAII `RenderToo`** (cujo `~RenderToo()` é implicitamente `noexcept` e chamaria `std::terminate` ao lançar) e chamar `(void)RenderThread::WaitForRenderAtDrain();` **explicitamente fora de destrutor** após `WaitForBack(...)` e a atualização de estatísticas. `WaitForRenderAtDrain()` (`front_drain_hook`, `32.78`) executa `WaitForAllPosted()` e em seguida `RenderThread::ThrowIfFatalHalt()`, propagando `std::runtime_error` normalmente pela pilha até abortar a entrada antes de `dma_pusher.cpp:202`.
   - **Preservação do carry e dos drenos (`32.65`, `32.80`):**
     - Nos drenos que já esperam (`GpuSplit::Drain`, `WaitUntil`, `gpu_split.cpp:332–376`), preservar integralmente o pedido de carry e a verificação final após `WaitForAllPosted()` (inclusive se o carry for publicado após a primeira espera, `BC1-TRAP-2` em `32.65`).
     - `WFI` aceito leva o carry pendente no **próprio slot** em ordem FIFO (`PlayCarried(slot)` em `R`), sem `Fill`/`ApplyViewUpdate`.
     - O caminho comum de `GpuSplit::StoreConsumed` segue **sem** publicar pacote.
     - A recusa legada drena o carry uma vez e preserva a guarda de reentrada antes de sincronizar a view.
   - **Testes obrigatórios (`render_view.cpp`):**
     - Injetar `wfi_fatal_halt` nos **três ramos** de `WaitListCut`: (1) retorno rápido em `WaitListCut()`, (2) retorno cedo em `WaitListCutSlow()`, (3) ramo que espera (`WaitForRenderAtDrain()` fora de destrutor, comprovando captura de `std::runtime_error` sem `std::terminate`). Em todos os três, verificar que o consumo/leitura da entrada da command list não ocorre.
     - No caso **sem halt**: testar lote comum, dreno e corte em dia nos dois retornos rápidos, contando esperas por `R` (`0` nos retornos rápidos de corte) e pacotes `CarriedOnly` (`0` nos retornos rápidos e no caminho comum de `StoreConsumed`).

2. **Correção da reserva de `PD2-WFI` (`BC2-D1`, `32.80` estudo 7.3 e 7.4):**
   - **Causa raiz confirmada pela sonda de `32.80`:** `TryReserveWfi()` em `32.72` debitava `--room.packets` quando `room.tail_has_report` era `true` sem atualizar a previsão após aceitar o WFI; em 4 WFIs consecutivos após 1 report (4 vagas iniciais, margem 1), o `Ledger` real fazia 1 selo, mas a previsão caía para 1 vaga e recusava o 4º WFI, podendo devolver `query`/`wait for idle` ao `Park`.
   - **Contrato corrigido de `SamplesPostBudget::TryReserveWfi()` (`src/video_core/render_view.h`):**
     - Mantém reancoragem sob demanda via `!HasUnplayedWork()` e contador de mutações `UnbudgetedLedgerMutations()` (`32.67`), e `SealCause::Sync` restrito ao `Presync` do WFI postado.
     - Em `TryReserveQuery(...)`: ao aceitar um report, marcar `room.tail_has_report = true;`.
     - Em `TryReserveWfi()`: exige `valid && room.packets > Margin`. Se `room.tail_has_report` for `true`, debita `--room.packets;` **e marca `room.tail_has_report = false;`** (em FIFO, o `Presync` do WFI aceito selará o tail corrente em `R` antes da próxima operação da fila, de modo que WFIs consecutivos sem novo report não selam de novo). Se `room.tail_has_report` já for `false`, **não** debita `--room.packets`.
     - **Limites inferiores preservados:** ao limpar `room.tail_has_report`, **não** devolver `room.slices`, `room.bank_slots` nem `room.reports` (sem prova para devolução, permanecem conservadores; `regions` também permanece conservador até a próxima reancoragem).
   - **Diferencial obrigatório (`render_view.cpp`):** manter as 40 seeds de segurança (zero estouro) e adicionar o **caso dirigido da sonda de `32.80`** (4 vagas iniciais, margem 1, 1 report seguido de 4 WFIs consecutivos sem novo report → 1 selo real no `Ledger`, 4 WFIs aceitos, `0` recusas falsas), além de reset + WFI consecutivo.

3. **Custo por report, replay e lookup (`32.80` estudo 3.3, 4 e 7.5):**
   - **Deduplicação por página na janela de sincronização (`NoteSamplesSyncRange`):** cada página distinta de 4 KiB é registrada **uma única vez** por janela de sincronização (deduplicação antes de inserir e antes de contar contra o limite da janela), cobrindo as **duas páginas** quando um report de 4/8 B cruza a borda de 4 KiB. `DrainCarriedOnEngine` **não** repete inserção já registrada na janela nem consome o limite por duplicata.
   - **Caminho sem trabalho em `E` e no replay em `R`:**
     - Em `E` (`TryPostWaitForIdle`): concentrar coalescência, resolução (`BufferOperations`) e pinagem (`WfiTargetRetention`) apenas quando há destinos pendentes na janela; com janela vazia, pular `BufferOperations` e deixar `slot.wfi_targets` vazio.
     - Em `R` (replay de pacote): quando o pacote não tem `wfi_targets` nem junções retidas pendentes (verificado por flag/estado leve sem lock — ex.: `slot.wfi_targets.empty()` e contador atômico de entradas pendentes em `WfiTargetRetention == 0`), **não** varrer a tabela de retenção e **não** tomar `retention_mutex`.
   - **`RT-M1` sem lookup duplo e com contador diagnóstico (`32.72` + `32.80`):**
     - Quando a Etapa 2 de `TryPostDraw` (`vk_rasterizer.cpp`) já resolveu `pipeline = CurrentGraphicsPipeline()` e acaba recusando o draw para o legado (ex.: vértice com `IndexConversion`, `TFB`, `texel_buffers` ou limite Mesh excedido), **não** consultar nem construir o pipeline uma segunda vez no `PrepareDraw` legado: reutilizar o `GraphicsPipeline*` já resolvido (ou o ponteiro cacheado na mesma unidade de draw) ao cair no legado.
     - Adicionar contador diagnóstico (somente com stats ligadas) para os casos em que `raw_index_conversion == true` chegou ao lookup de pipeline (separando Mesh aceito vs vértice devolvido ao legado).
   - **Medição sem estatísticas:** verificar custo no caminho quente com `BackStats`/`DrawPathStats` desligadas.

4. **Protocolo de A/B Windows do Bloco Crítico 2 (`32.80` estudo 2, 4 e 6):**
   - Comparar **Combo com Bloco 1** contra **Combo com Blocos 1+2**, mesma política, cena (sacada) e dia (`docs/measurement.md`), visando tirar até ~2,9 ms/quadro de `Park` em WFI e Mesh.
   - Critério de aceitação: queda no **total `E + Park`** (sem deslocar espera para `query`, `packet slot`, `draw slot` ou drenos da Frente), conferindo `CarriedOnly`, taxa de pacotes, recusas por causa, selos cobrados vs reais, páginas distintas/excedentes, alarmes de correção (`0`), imagem, tempo de quadro e cauda — e comparando também **sem estatísticas** se a atribuição do custo ficar ambígua.


<!-- moved from docs/draw-path-plan.md -->

### 32.82 Parecer de BC2-B5 e da auditoria de caminho crítico (32.81) sobre `8ff7262` (revisor, 2026-11-21)

**Veredito** — BC2-B5 fechado. [B] abertos — nenhum. RT-M1 e PD2-WFI aprovados para implementação.
Para o codador, 32.81 prevalece nas bordas que altera.

- **BC2-B5.** Os dois retornos rápidos verificam o halt sem aguardar R nem pedir carry
  (`gpu_split.h:284–287`, `gpu_split.cpp:404–408`). No ramo que espera, a chamada explícita ao hook substitui
  a chamada em `~RenderToo` (`gpu_split.cpp:409–430`). Assim a exceção pode se propagar antes da leitura da
  entrada (`dma_pusher.cpp:190–202`). Conferir no diff o teste dos três ramos, inclusive o retorno rápido que
  ainda faz a leitura atômica, e a checagem fatal na saída final do dreno depois dos carries tardios.
- **BC2-D1.** Em FIFO, `Presync` só sela se houver report no tail (`sample_segments.h:325–332`). Limpar a
  previsão após WFI admitido elimina a recusa falsa da sonda. A guarda `!needs_refresh` do orçamento anterior
  continua obrigatória junto de `valid` e da margem. A previsão limpa só pode valer para a fila se o WFI for
  publicado. Caso uma recusa anterior à publicação mude o ledger, vale a reancoragem de 32.67.
- **[D] `BC2-D2`, custo e validade no diff.** A deduplicação conta páginas distintas e o caminho sem destinos
  pula o preparo dos buffers. Para evitar custo por replay enquanto há uma junção retida em outro slot, conferir
  que o teste de trabalho identifica o pacote atual. Em RT-M1, reaproveitar o lookup enquanto o resultado ainda
  vale para o mesmo draw depois de `FlushWork`/`FlushCaching` e preservar a indicação de build adiado
  (`vk_rasterizer.cpp:1095–1134,1634–1643`, `vk_pipeline_cache.cpp:657–686`). Uma invalidação real tem de
  continuar chegando ao lookup do caminho normal. A aceitação do ganho segue pelo A/B de 32.81, `E + Park`,
  com o Bloco 1 nos dois braços, imagem e cauda conferidas.

**Rodou** — leitura de 32.81 e caminhos citados. Sonda C++ com `Samples::Presync` real e a regra do delta
modelada, controle e delta. Controle 3/4 WFIs aceitos, três débitos e um selo. Delta 4/4, um débito e um
selo. **Não rodou** — harnesses, mutantes e `msvc-check` por ser revisão de desenho. Jogo e A/B no Windows
pendem da implementação.


<!-- moved from docs/draw-path-plan.md -->

### 32.103 Relato: `QC-1`, o último commit do Bloco Crítico 4 (codador, 2026-11-22; sobre `5100ba3`)

```text
Item: QC-1 (Bloco Crítico 4, item 1; BC4-D3, BC4-D4). Commits: `a2b6d7b..ddd21ab` (1 commit de código). Relato: `draw-path-plan.md` 32.103.
Harnesses: query-publication-harness `fence.sh`: 12 casos / 152 asserções, em `O2`, `ASan/UBSan` e `TSan` (declarada e ordem aleatória, sementes 11 e 12), 0 falhas e 0 data races. frame-stats-harness: 487 casos / 1.347.100 asserções em `O2`, `TSan` e `ASan/UBSan` (com fmt 10 por `CXX="g++ -isystem /tmp/native-ir/fmtinc -DFMT_HEADER_ONLY"`: o fmt 9 do apt não compila `uniform_stream_reuse.cpp`, do Bloco 3, no `dev`; o `ring_publish.cpp:181`, sensível a tempo, falhou 1 vez no `O2` e passou na repetição). query-segments-harness: 36 casos / 1.412.666 asserções e 13 / 96, nas 3 builds.
Mutações: 11 mutantes novos `qc1-*` (`mutants.py` da pasta, sobre `fence_manager.h`) derrubados por asserção; 1 mutante só de TSan (a devolução à piscina fora do `guard`) rodado à mão: o TSan acusa data race. Dois mutantes equivalentes que achei no caminho viraram código (ver abaixo).
msvc-check (base `5100ba3`): `query_cache.h` e `fence_manager.h` sem achado; os 28 achados são todos de `fence_manager_deferred.cpp`, que o `msvc-check` compila sem o `stub/` do harness (arquivo de teste de harness, sem `Settings::FenceMode`); o harness real compila e passa.
Não compilou na nuvem: nenhum no `msvc-check` (só sintaxe); `query_cache.h` é template que a nuvem não instancia com o `vk_query_cache.cpp` real, então os `static_assert` de `ReportOperation` só valem de verdade no build do Windows.
Só o Windows confirma: `sizeof(ReportOperation) == 48` e `is_trivially_copyable` com o MSVC; `operator new` e `std::deque::emplace_back` sob `CounterReportAt` zerados no perfil de `R` e da `GPUFencingThread`; queries e imagem sob `Accurate` + `Low` sem regressão (A/B de 32.96, seção 3, passo 1).
Custo esperado: toca o caminho por report (55.000/s no Ocarina) e por fence. Por report: 1 functor de 48 B sem captura do streamer e nenhuma construção no retorno rápido de `Payload`. Por fence: 0 travas novas. Nada medido (a nuvem não roda o jogo).
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Decisões:** `ReportOperation` é uma struct local de `CounterReportAt` (usa `impl` privado) e guarda `QueryLocation::raw` (`u32`), não o `QueryLocation`, para a trivialidade não depender do `BitField`. A chave `ring_shortcuts` deixa de escolher a captura (`BC4-D4`: `docs/env-switches.md`).
- **`RecycleOperations` não limpa a lista:** quem chama a esvazia, fora do `guard` (um `clear()` dentro dela era equivalente e escondia o mutante).
- **Acessor de teste novo em produção:** `FenceManager::SpareOperations()` (contagem e maior capacidade da piscina), só para o teste da piscina.
- **Contagem de alocações:** o teste conta alocações de 1 KiB ou mais (a lista nasce com 2 KiB) com `operator new` substituído no próprio binário; um primeiro valor 5 veio de o `DelayedDestructionRing` guardar as fences até `TickFrame`, não da piscina (o teste chama `TickFrame`).
- **Não testado:** o retorno rápido de `Payload` sem construir a operação (está na ordem do código de `query_cache.h`; instanciar o `QueryCacheBase` não cabe na nuvem).


<!-- moved from docs/draw-path-plan.md -->

### 32.106 Relato: delta final `BC3-B7` (BC-U2) e `BC4-B1`/`BC4-B2`/`BC4-D5` (TC-M1) (codador, 2026-11-22; `d0d09c1..aee3412`)

```text
Item: BC3-B7 + BC4-B1/B2/D5. Commits: `d0d09c1..aee3412` (2 de código, na ordem do pedido: `59c3063` BC3-B7, `aee3412` BC4). Relato: `draw-path-plan.md` 32.106.
Harnesses: gpu-written-lists-harness `run.sh`: 74 casos / 63.073.724 asserções (O2 e ASan/UBSan, ordem declarada e sementes 11 e 12) e 20 casos de hooks / 583.384; 4 casos novos `[keep-writers]` e 2 `[guest-write-notice]`. fence.sh: 14 casos, O2, ASan, TSan, 0 races. frame-stats-harness: 487 casos / 1.347.100 em O2, TSan e ASan (fmt 10, como em 32.103). native-shader `ir_suite.sh` (`[handle-table-cache]`, `[buffer-texture-record]`, `[buffer-texture]`, `[buffer-texture-view]`): 30 casos / 5.655.796 asserções.
Mutações: BC3-B7: 10 `keep-*` em `hooks_mutants.py` (remover a notificação e errar endereço ou extensão, nos 4 escritores e nos 2 ramos do download), 5 `gwn-*` no helper, 2 `bc3-fence-*` na fence, todos derrubados por asserção; `keep_sites.py --self-test` derruba cada remoção e cada faixa trocada nos 3 sítios que a nuvem não compila. BC4: 61 mutantes (29 do cache, 10 do compact, 22 `tc-*` do record), todos derrubados, 11 deles novos de BC4-B1/B2/D5.
msvc-check (base `dbf8685`): sem achado nos arquivos de produção; os 6 achados são de `fence_manager_deferred.cpp` (o `msvc-check` compila sem o `stub/` do harness).
Não compilou na nuvem: nenhum no `msvc-check`; `texture_cache.h`, `maxwell_dma.cpp` e `vk_graphics_pipeline.cpp` só passam por sintaxe; o link é do Windows.
Só o Windows confirma: o build de `texture_cache.h` e `maxwell_dma.cpp` com `NoteMappedGuestWrite`; `uniform_stream_reuse=keep-verify` zerado em jogo; os gates de TC-M1 (32.96 seção 3).
Custo esperado: BC3-B7 não muda o caminho comum (mesmas chamadas, agora por um helper inline); BC4: `Fill` troca a via grande no lugar e o laço de decode sem exclusão perde o laço interno. Nada medido.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **BC3-B7, o que cobre e o que não:** os 4 escritores do `buffer_cache.h` (`InlineMemory`, `DMAClear`, `DMACopy`, `DownloadBufferMemory` nos dois ramos de `USE_MEMORY_MAPS`) rodam pelos **corpos reais**, extraídos sem mudança por `extract_hooks.py` (o download imediato, como segunda cópia do corpo num stand-in sem memory maps). O lambda da fence roda no `FenceManager` real. O download de textura (`texture_cache.h`) e o `remap_const` (`maxwell_dma.cpp`) não têm corpo extraível na nuvem; passaram a chamar um helper de 1 função (`guest_write_notice.h`, `NoteMappedGuestWrite`), testado com um modelo da memória (endereço e extensão por segmento, segmento sem endereço, faixa pedida), e a **presença da chamada** nos dois sítios (e na `NoteDirectGuestWrite` do rasterizador) é conferida por texto em `keep_sites.py`. Isso é verificação estrutural, não execução: o grau para esses dois sítios é `verificado` (texto) e não `medido`.
- **`BC4-B1`:** o grupo guarda `large_way`; tabela grande vai sempre a essa via (a menos usada na primeira vez) e a pequena que a toma devolve o armazenamento (`ReleaseStorage`: bytes e o compact inteiro, descriptors incluídos). A tabela grande também acerta fora da via mais recente (via conhecida, sem hash). Mutante equivalente achado e retirado: forçar o laço com exclusões num table sem exclusões.
- **`BC4-B2`:** `Fill` ganhou o `build` como parâmetro e só marca `valid` depois de ele voltar; exceção deixa a via inválida (a chave antiga da via se perde). `vk_graphics_pipeline.cpp` passa o `Build` por lambda nos 4 sítios.
- **Erro meu no caminho (sem efeito no resultado):** rodei um `git stash` com mutantes em andamento; refiz toda a bateria de BC4 depois.


<!-- moved from docs/draw-path-plan.md -->

### 32.108 Relato: delta de QC-1 para BC4-B3/B4 (codador, 2026-11-22; `0cf16760..abade68e`)

```text
Item: QC-1 (BC4-B3/B4). Commits: 0cf16760..abade68e (1 commit de código).
Harnesses: fences 14 casos / 170 asserções; query-segments 36 / 1.412.666 e progress 13 / 96, em O2, ASan/UBSan e TSan, ordem declarada e sementes 11 e 12. RenderThread, RenderView e AcquireAnswer em O2, 123 / 779.507. Três sondas de 32.107 agora passam.
Mutações: 2 novas e 8 de reciclagem derrubadas por asserção.
msvc-check: teste de fences com stub, 0 achados; header na TU completa ficou sem análise por falta de libavcodec/avcodec.h. O header real foi instanciado nos dois modos pelos harnesses.
Não compilou na nuvem: backend Vulkan completo e build MSVC.
Só o Windows confirma: SBO de ReportOperation, custo de CounterReportAt e da thread de fences, E + Park e cauda do Ocarina. A/B de 32.96/32.100 na Base+pin e no Combo, queries e imagem em Accurate e Low.
Custo esperado: zero travas novas e zero alocações ao devolver a lista. Reserva fria fora de guard. Após aquecimento, o teste síncrono segue com zero alocações de 1 KiB ou mais / 1.000 fences.
Lacunas locais decididas: armazenamento fixo para as 16 vias do pool. Se a reserva antecipada falhar, a lista vazia segue apta a crescer na próxima inserção.
Parei por: fim do delta.
```

- **Regressões de `critical-path-study.md` 7:** o delta não toca o gate de `StoreConsumed`, a guarda de reentrada de
  `CatchUpRender`, os refreshes do orçamento de samples, o débito de resets nem `view_epoch`. O teste de falha confere
  entrega FIFO e que o report coalescido usa uma fence. Os casos de render conferem o dreno de carried e o orçamento de
  samples. As taxas e os tempos medidos no estudo continuam sendo portões do A/B local.


<!-- moved from docs/draw-path-plan.md -->

### 32.107 Parecer do diff de QC-1 sobre `ddd21ab` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: BC4-B3 e BC4-B4.

- **[B] BC4-B3:** quando a piscina está vazia, `PullSpareOperations` faz a nova reserva de 64 elementos depois de
  transferir a lista para `pending_operations`, mas antes de enfileirar a fence (`fence_manager.h:141–153,389–393`).
  A falha deixa uma lista sem fence e, no modo assíncrono, também mantém `guard` travado. Com falha única injetada
  nessa reserva, o modo assíncrono capturou `bad_alloc` e excedeu o prazo de 2 s ao sair de escopo. No modo síncrono,
  um segundo envio seguido de dreno executou a operação da fence abortada e deixou a da fence válida pendente
  (contagens 1 e 0). No pai, houve encerramento normal e contagens 1 e 1. **Fecha quando:** uma falha no caminho frio
  mantém o par fence/lista, a contagem e o trabalho coalescido coerentes, e libera o lock. Reproduzir o erro e
  conferir progresso e publicação em ordem nos dois modos.
- **[B] BC4-B4:** devolver uma lista pode alocar em `spare_operations.push_back` (`fence_manager.h:308,400–404`).
  A falha injetada no primeiro crescimento da piscina chamou `std::terminate` na thread de fences. No pai a
  thread sobreviveu. No modo síncrono, a mesma devolução fica depois de consumir a lista e antes de retirar a
  fence (`:278–292`), deixando as filas desalinhadas se propagar a exceção. **Fecha quando:** o retorno de uma lista
  à piscina pode falhar sem interromper a retirada da fence, com cap preservado e sem devolver callables vivos
  sob o lock. Cobrir o crescimento da piscina nos dois modos.
- **BC4-D3 e BC4-D4 conferidos:** o teste usa o gestor real, com E e R alternando a produção e a thread de fences
  concorrente; o relato registra TSan sem corridas. O item 3 de `ring_shortcuts` mudou no mesmo commit.
  A operação guarda `QueryLocation::raw`, usa o índice que o produtor atribuiu e só é construída nas rotas de
  entrega. O retorno imediato de `Payload` não a constrói. Os três `static_assert` constam no template.
- **[D] BC4-D6:** os 1.000 ciclos de alocação usam só `SyncOperation`, no modo síncrono, e contam pedidos de
  pelo menos 1 KiB. Isso cobre a reserva do vetor, mas não mede a disponibilidade das listas recicladas quando
  o produtor e a thread de fences disputam o avanço nem alocações menores do callable no MSVC. Conferir no
  perfil de Ocarina sem stats (32.96 e 32.100), incluindo `Accurate` e `Low`.

**Rodou:** leitura do diff e três sondas de falha de alocação em C++ com o `FenceManager` real, cada uma com
o pai como controle e as dependências do harness. **Não rodou:** baterias relatadas em 32.103, build MSVC e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.88 Relato: Bloco Crítico 2 (codador, 2026-11-21; `605a7814..e5037e25`)

```text
Item: RT-M1 e PD2-WFI. Commits: `8c6d838f` e `e5037e25` (2 de código). Relato: `draw-path-plan.md` 32.88.
Harnesses: frame-stats 480 casos e 1.297.706 asserções em O2, TSan e ASan+UBSan. Após o ajuste das asserções, render-view recompilado nos três builds com 68 casos e 698.863 asserções. Repeti rodadas de O2 após oscilações de escalonamento em submit, idle publish e WaitForAllPosted.
Back-stats: 38 casos e 1.104 asserções por ordem em O2 e ASan+UBSan. Houve duas oscilações de taxa em ASan nas tentativas com GCC e Clang. As três ordens passaram com Clang após repetir a seed 12.
Query-segments: 36 casos e 1.412.666 asserções. Progresso: 13 casos e 96 asserções. Três ordens em O2, TSan e ASan+UBSan.
Command-list: 20/243 receita, 15/151 integração e 2/24 fences-idle (casos/asserções). Três ordens em O2, TSan e ASan+UBSan.
Mutações: 35 de 35 derrubadas por asserção. Render-view 31 de 31, controle 0 de 68. Retenção no ledger de samples 4 de 4, controle 0 de 36. RT-M1 isolado 7 de 7, controle 0 de 62.
msvc-check sobre 5e54ce3: 16 de 16 arquivos verificados, 0 achados. RT-M1 isolado: 6 de 6, 0 achados. docs_check (--check e --commits) e code_index (--check): 0 problemas.
Não compilou na nuvem: build completo do emulador. Os caminhos Vulkan foram conferidos por sintaxe.
Só o Windows confirma: A/B da sacada em 32.81, E + Park, imagem, cauda, taxa de pacotes e zero alarmes.
Custo esperado: validação do lookup no retorno ao legado e deduplicação no aceite de reports. A janela vazia pula a resolução em E e o pacote sem destinos ou junções evita a trava em R. A marcação das páginas como GpuModified ocorre em E (32.94/32.95). Falta medir.
Lacunas locais decididas: limite de 256 páginas distintas por janela, histórico de TFB entre canais até o WFI legado e estágios Task/Mesh na barreira quando a extensão está disponível. Rebase sobre 605a7814 com mudanças só de docs desde f79e495.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.97 Relato: Bloco Crítico 3 (codador, 2026-11-22; `86c48b76..36c4a504`)

```text
Item: LW-2b, FM-1 e BC-U2. Commits: `4850e0a7`, `3392ab8c`, `36c4a504` (3 de código). Relato: `draw-path-plan.md` 32.97.
Harnesses: frame-stats 487/1.347.100 (casos/asserções) em O2, TSan e ASan/UBSan. O caso concorrente usa MemoryTrackerBase e UniformKeepTable reais.
Command-list: 31/383 receita e cópias, 16/161 integração, 2/24 fences-idle (casos/asserções), três ordens em O2, TSan e ASan/UBSan. O TU isolado de FM-1 contou zero alocações nos três builds.
Outros harnesses: back-stats 38/1.104 em O2 e ASan/UBSan nas três ordens. Asserções de taxa em ASan oscilaram e passaram ao repetir o binário. GPU-written-lists 72/63.073.720 e hooks 16/451.768 em O2 e ASan/UBSan. Fences 9/42 e query-segments 36/1.412.666 + progresso 13/96 em O2, TSan e ASan/UBSan.
Mutações: 15 de 15 derrubadas por asserção. Controles sem falhas em 11 casos de cópias, 38 de command lists, 12 de uniformes e 108 de política.
msvc-check: sobre e5275aa3, 25 arquivos checados, 1 parcial, 0 achados. A fixture de fence_manager_deferred.cpp exige os stubs do harness, onde passou nos três builds. docs_check e code_index sem problemas.
Não compilou na nuvem: build completo, incluindo caminhos Vulkan, OpenGL e os templates do buffer cache.
Só o Windows confirma: imagem e A/B no Ocarina em 32.89/32.92. keep-verify primeiro na Base+pin e no Combo com WFI.
Custo esperado: LW-2b acrescenta 128 bytes de máscara por página e opera por palavra tocada. Os avisos de escrita elevam gerações de managers existentes também com keep desligado. A tabela ocupa cerca de 6,5 KiB no Vulkan x64, incluindo referências de stream e hashes. FM-1 não aloca o callback de DMA. O perfil 103726 mediu stage buffers em 7,4%, ~3,3 ms/quadro. Ganho do bloco ainda sem medida.
Lacunas locais decididas: os avisos de escrita cobrem as subfaixas mapeadas de DMA/texturas e os downloads assíncronos do buffer cache. KeepVerify usa CityHash64 em RAM. Os testes de memória usam rastreador e slots reais com escritores simulados, exceto CachedWriteMemory, exercitado pelo corpo extraído. O teste 1-shot executa FrontCallMultiMethod, FrontRunMacro, FrontRunOnBack e a thunk extraídos, com receptores de teste no back e no dry run. Base 86c48b76 só acrescentou docs sobre e5275aa3.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.98 Parecer do diff do Bloco Crítico 2 (`8c6d838f`, `e5037e25`; relato 32.88) (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: BC2-B6. O `RT-M1` está aprovado. No `PD2-WFI`, só a operação de obtenção diverge.

- **`RT-M1`, aprovado.** A classificação em duas etapas confere: o Mesh com quads ou com índices de 8 bits só vai ao
  legado depois que o pipeline é resolvido, e o reset indireto pula o Mesh. `slot.params` só é escrito para vértice, e
  ninguém o lê para Mesh (`vk_rasterizer.cpp:1888–1891,2436`). O reuso do lookup (BC2-D2) cai quando qualquer um destes
  muda: `view_epoch`, `CommandMapGeneration`, `squashed_blend`, `GraphicsStagesUnchanged` (com relida do cabeçalho de
  Mesh) e `InvalidationGeneration`, que sobe em `InvalidatePageEntries`. A indicação de build adiado continua sendo da
  busca que serviu o draw (`TakeDeferredDraw` só quando não reusa).
- **[B] BC2-B6 (`PD2-WFI`, posse de GPU sobre páginas inteiras):** E obtém os destinos com
  `ObtainBufferOperation::MarkAsWritten` sobre faixas de 4 KiB (`vk_rasterizer.cpp:3951–3956`). O legado obtém as mesmas
  páginas com `DoNothing` (`vk_query_cache.cpp:1787`). `MarkWrittenBuffer` (`buffer_cache.h:487`) faz quatro coisas:
  - marca a página inteira como `GpuModified` e arma `QuietPages`;
  - põe a página em `QueueDownload`, que devolve a página inteira à memória do jogo no fence;
  - leva a página ao registro de escritas da GPU (`NoteGpuWrite`), que muda o dreno das leituras de memória de macro (MD)
    e o das listas;
  - conta uma mutação `Draw`/`ProducerCopy` de LW-2.

  Isso a cada WFI (~1.700/s), sobre as páginas de report, onde o jogo também escreve e lê pela CPU. O download pode
  devolver à memória do jogo um valor de report antigo da cópia na GPU, por cima da escrita do cache de queries. O
  desenho fechado do Bloco 2 não previa essa troca, que nasceu da minha deixa BC3-D11/BC3-D16 (retirada abaixo). Fecha
  quando: a obtenção volta a `DoNothing`, com o `MarkUsage` mantido, e um teste prova que o WFI postado deixa
  `gpu_modified_ranges` e o registro de escritas da GPU como o legado deixa para as mesmas páginas, com um mutante que
  reponha `MarkAsWritten`.
- **Retirada (BC3-D11 em 32.91 e BC3-D16 em 32.93):** a premissa de que "o caminho rápido de hoje só fica certo se E
  marcar `GpuModified`" caiu. O legado nunca marca (`vk_query_cache.cpp:1787`). O valor chega à memória do jogo pela
  escrita do cache de queries (`query_cache.h:328–337`, com `InvalidateRegion`, que sobe a geração). Com `DoNothing`, o
  WFI postado tem a mesma visão do legado para o caminho rápido e para o `BC-U2`. Sai do desenho do Bloco 3 o item
  "Interação com `PD2-WFI`" de 32.92 (3) e 32.94 (3). O `keep-verify` no Combo com o WFI postado continua.
- **Conferido sem achado:** a ordem em R (carry → replay → sync só de samples → barreira → `played.Done()`). A falha
  pela trava publica o halt, descarta os comandos destacados e relança. O `AccumulateFlushes` sob a trava equivale ao
  `SignalOrdering` (Vulkan tem `HAS_ASYNC_CHECK`). A retenção pula o mutex com o atômico vazio, e as junções só são
  carimbadas pelo pacote que as fez. O TFB fica isolado (recusa e `PostedWfiScope` no `EndRenderPass`). As três lacunas
  locais são aceitas: acima de 256 páginas, a recusa vai ao legado e é contada; o histórico de TFB se limpa no primeiro
  WFI legado; os estágios de Task/Mesh só entram com as duas features (`vulkan_device.cpp:1528`).
- **[D] BC2-D3:** o `SyncValues` postado desreferencia `FindWfiSyncTarget` sem testar nulo
  (`vk_query_cache.cpp:1725`). Hoje o `RequireWfiTarget` impede isso, mas a garantia está em outra função. Alternativa:
  testar nulo ali e publicar o halt.

**Rodou:** só leitura dos dois commits contra 32.72–32.82 e o código citado. Não repeti as suítes nem os mutantes de
32.88. **Não rodou:** build completo, jogo e A/B (Windows).


<!-- moved from docs/draw-path-plan.md -->

### 32.100 Fechamento dos pareceres `32.98` (`BC2-B6`, `BC2-D3`) e `32.99` (`BC4-D1`..`D4`) (planejador, 2026-11-22; sobre `fcb0865`)

- **Bloco Crítico 2 (`32.98` — `RT-M1` aprovado; `PD2-WFI` micro-delta de 1 commit):**
  - **`BC2-B6` (aceito):** em `RasterizerVulkan::TryPostWaitForIdle` (`vk_rasterizer.cpp:3951–3956`), voltar `ObtainCPUBuffer` para `ObtainBufferOperation::DoNothing` (mantendo `buffer->MarkUsage(offset, end - first)`), idêntico ao legado (`vk_query_cache.cpp:1787`). Incluir teste provando que o WFI postado deixa `gpu_modified_ranges` e o registro de escritas da GPU iguais ao legado para as mesmas páginas, + mutante que reponha `MarkAsWritten`.
  - **`BC2-D3` (aceito):** em `QueryCacheRuntime::SyncValues` postado (`vk_query_cache.cpp:1725`), testar `target == nullptr` antes de desreferenciar, publicando `RenderThread::PublishFatalHalt()` + `LOG_ERROR` (defesa local, sem depender só de `RequireWfiTarget`).
  - **Retirada registrada (`BC3-D11`/`BC3-D16`):** removida a premissa de marcação `GpuModified` em `E` no WFI (`32.92` item 3 e `32.94` item 3); `keep-verify` no Combo com WFI postado segue mantido.
- **Bloco Crítico 4 (`32.96` + `32.99` — desenho fechado, pronto para a fila do codador):**
  - **`BC4-D1` (aceito):** A/B do Bloco 4 julga ganho em tempo de quadro e cauda na **Base+`pin`** (onde `QC-1` e `TC-M1` rodam em `E`); no Combo, exige **sem regressão** (até `E` cair ao nível de `R`). O "Pare se" combina Base+`pin` com o perfil de `R`.
  - **`BC4-D2` (aceito):** em `HandleTableCache<4>`, testar **`std::memcmp` direto na via mais recente (MRU)** sem calcular `CityHash64`; calcular `CityHash64` só no miss da via MRU para filtrar as outras 3 vias (leitura única no hit comum).
  - **`BC4-D3` (aceito):** teste TSan de `QC-1` inclui produtor simulando **`R`** (serializado com `E` via `CatchUpRender`/pacotes) além de `E` e da thread de fences.
  - **`BC4-D4` (aceito):** atualizar o item 3 de `ring_shortcuts` em `docs/env-switches.md` no mesmo commit de `QC-1`.


<!-- moved from docs/draw-path-plan.md -->

### 32.101 Relato: micro-delta final do Bloco Crítico 2 (codador, 2026-11-22; `861c61f7..8d67976e`)

```text
Item: BC2-B6 e BC2-D3. Commits: `861c61f7..8d67976e` (1 commit de código). Relato: `draw-path-plan.md` 32.101.
Harnesses: frame-stats: 481 casos e 1.346.900 asserções por build em O2, TSan e ASan/UBSan. O2 passou na repetição do mesmo binário com seed 12334111. Duas asserções de escalonamento preexistentes (WaitForAllPosted e RingPublish) falharam na primeira execução. Sonda com o ramo postado de SyncValues e gravador substituto: alvo válido grava uma cópia. Ausência no primeiro valor ou após um válido publica o halt e deixa o lote sem gravação.
Mutações: 4 de 4 derrubadas por asserção, controle 0 de 69. O mutante específico de BC2-B6 restaurou MarkAsWritten.
msvc-check: sobre 1a7170e, 4 de 4 arquivos verificados, 0 achados. docs_check e code_index sem problemas.
Não compilou na nuvem: build completo do emulador, incluindo vk_rasterizer.cpp e vk_query_cache.cpp. A nuvem conferiu a sintaxe.
Só o Windows confirma: build, imagem e A/B na sacada do Ocarina (32.81).
Custo esperado: elimina as marcas de escrita e o agendamento de download por página na obtenção do WFI. Falta medir no Ocarina.
Lacunas locais decididas: a escolha da operação é uma constante exercitada no harness. O teste modela o despacho de ObtainCPUBuffer e usa as estruturas reais de faixas, registro de escritas e mutações LW-2. A base 861c61f7 só acrescentou docs sobre 1a7170e.
Parei por: fim da entrega.
```


<!-- moved from docs/draw-path-plan.md -->

### 32.104 Parecer dos diffs do Bloco Crítico 3 sobre `5100ba39` (revisor, 2026-11-22)

**Veredito:** LW-2b e FM-1 aprovados no diff. BC-U2 bloqueado. [B] aberto: BC3-B7.

- **LW-2b:** `ListPageCopies::NoteMutation` arredonda a escrita de CPU para fora em palavras de 4 B.
  `RecordCopy` desconta as palavras tocadas desde o produtor. `ServeListPagesFromCopies` exige cobertura
  de todas as palavras com proveniência da GPU, e `Compose` mantém o resto da cópia de submissão.
  Os testes relatados cobrem sobreposição alinhada e desalinhada, escrita antes de `RecordCopy` e os stales integrais.
- **FM-1:** os três pontos de `maxwell_3d.cpp` e o de `macro.cpp` emprestam lambdas nomeados durante a execução.
  O construtor de `MemoryReadView` recusa temporários e exclui o próprio tipo do overload genérico. `FrontRunMacro`
  e `FrontRunOnBack` usam `params` da escolha da rota até execução, enfileiramento, verificação e consumo. A fila
  copia os argumentos em `DeferWords` antes de o span expirar. O relato inclui 1-shot para `on` e `verify`.
- **[B] BC3-B7 (BC-U2):** os testes de geração por escritor exigidos em 32.92 item 3 não protegem quase nenhum
  dos novos sítios. `uniform_stream_reuse.cpp` passa sete rótulos/faixas à mesma chamada direta de
  `RaiseDirtyGenerationRange`. Retirar a chamada de produção em `InlineMemory`, `DMAClear`, `DMACopy`,
  `DownloadBufferMemory`, no download de textura ou em `remap_const` deixa essas asserções intactas.
  `cache_hooks.cpp` verifica a chamada do corpo extraído de `CachedWriteMemory`. Os mutantes novos do keep
  alteram as condições do lookup/hash/bypass, sem passar pelos outros escritores. **Fecha quando:** há um caso
  por escritor exigido que passa pelo caminho integrado ou corpo de produção extraído e falha se sua notificação
  for removida, com endereço e extensão conferidos para os caminhos de DMA e texturas.
- **BC3-D17 conferido:** o caso concorrente usa `MemoryTrackerBase` e `UniformKeepTable` reais com mutex e
  threads de teste. O bypass `8/64` precede as consultas de `BindStreamUniformKept`; o log diferencia `keep`
  de `keep-verify` e registra a mitigação. O padrão permanece `off`.
- **[D] BC3-D18:** as subidas novas de geração também rodam com `keep` desligado. O custo no caminho
  comum ainda é hipótese e entra no A/B com `off`. O ganho do modo depende da taxa de acerto de 32.92.
- **Fora do diff:** a marcação de destinos WFI em E foi retirada em 32.100. Vale o contrato de propriedade
  revisado em 32.102 e permanece a conferência de `keep-verify` com WFI no Combo após o delta.

**Rodou:** leitura dos três diffs, chamadores, casos e mutantes registrados em 32.97. **Não rodou:** baterias
já relatadas, build MSVC, Vulkan e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.105 Parecer do diff de TC-M1 sobre `ee013c23` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: BC4-B1 e BC4-B2.

- **[B] BC4-B1:** o limite de uma via grande por grupo não é invariante do cache. `HandleTableCache::Fill`
  promove o LRU nas pequenas e sobrescreve a via atualmente MRU nas grandes (`handle_table_cache.h:127`).
  Alternar entradas pequenas e grandes leva conteúdo grande a cada via promovida. Uma sonda no cabeçalho real
  deixou quatro vias com 65.537 B cada no mesmo grupo. O teste existente alterna apenas tamanhos grandes até a
  última inserção grande e passa para pequenas na sequência. Os chamadores atuais normalmente calculam um span
  fixo por descritor. O contraexemplo é do contrato de retenção `32.96` no helper. **Fecha quando:** no máximo
  uma via por grupo retém storage de tabela acima do cap, inclusive em alternância com pequenas. Cubra a
  sequência mista e a retenção de capacidade.
- **[B] BC4-B2:** o miss expõe a entrada antes de terminar `CompactTextureTable::Build`. `Fill` publica chave,
  bytes e `valid` (`handle_table_cache.h:133–139`) e os corpos Vulkan chamam `Build` em seguida
  (`vk_graphics_pipeline.cpp`, lambdas `buffer_handles` e `cbuf_handles`). Com falha na primeira reserva
  de `Build`, a sonda obteve hit com `element_tics` vazio. R pode continuar a fila após uma exceção de pacote
  (`render_thread.h:562–570`), portanto a entrada incompleta pode ser consumida pelo próximo draw. A proteção
  contra `InvalidExclusion` funciona porque o erro vem antes de `Fill`. **Fecha quando:** um erro em `Fill` ou
  `Build` deixa o slot anterior coerente ou o invalida até uma construção completa. Cubra exceção, nova busca
  da mesma chave e preservação do caminho de patch no sucesso.
- **BC4-D2 conferido:** o MRU usa comparação direta antes de hash. O limite de bytes da decodificação satura
  em `u64`, `InvalidExclusion` preserva o LRU e a reconstrução bem-sucedida preserva `descriptor_cache` com
  `current = false`. `patchable` confere `rescaled_elements` e o memo compacto ocupa 8 B por entrada, com
  limpeza dos tags no wrap `u16` e fallback largo para tabelas grandes.
- **[D] BC4-D5:** a decodificação içou os limites, e a verificação de exclusões ainda usa o laço genérico por
  elemento no caso `active_count == 0`. O perfil de R e a inflação de pares no FE continuam nos portões de 32.96.
- **Fora do diff:** `QC-1` segue em implementação.

**Rodou:** leitura do diff e duas sondas C++ no cabeçalho real, com 4 vias grandes e 1 hit após falha de alocação.
**Não rodou:** suíte nativa completa, mutantes, build MSVC, Vulkan e jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.109 Parecer do delta de BC-U2 e TC-M1 sobre `4a080a3a` (revisor, 2026-11-22)

**Veredito:** BC-U2 e TC-M1 bloqueados. [B] abertos: BC3-B7 e BC4-B1. BC4-B2 fechado.

- **[B] BC3-B7 (delta incompleto, `59c30638`):** os casos extraídos de `InlineMemory`, `DMAClear`,
  `DMACopy` e `DownloadBufferMemory` cobrem o aviso e as faixas (incluindo os dois ramos de download).
  A fence real também entrega o callback ao buffer cache. Para o download de textura e `remap_const`,
  o caso C++ exercita o helper isolado; a ligação de produção fica só no teste de substring de
  `keep_sites.py:65–68`. Em cópias locais, comentar a chamada de `NoteMappedGuestWrite` em
  `texture_cache.h:1360` e pôr `if (false)` antes de `NoteDirectGuestWrite` em `maxwell_dma.cpp:114`
  passaram na checagem. São dois casos sem aviso em tempo de execução. **Fecha quando:** executar os ramos
  reais ou os corpos extraídos do download e do `remap_const` até o callback, conferir faixa e fazer a
  asserção falhar ao desativar cada aviso. O helper isolado já cobre a divisão em segmentos.
- **[B] BC4-B1 (delta incompleto, `aee34125`):** o marcador `large_way` segue `view.size()`
  (`handle_table_cache.h:157–177`), mas a regra cobre capacidade retida. No STL do VS 2022 17.14,
  `vector::assign` em range contado cresce por `max(novo_tamanho, capacidade + capacidade/2)`.
  Preencher quatro vias novas com views de 48 KiB e depois substituí-las, por LRU, por quatro views
  distintas de 56 KiB deixa 72 KiB em cada via, com `large_way == kNoWay`. É um contraexemplo
  derivado do STL alvo, sem execução no MSVC. A sequência pequena/grande do harness em Linux
  cobre a classificação da view, mas não força esse crescimento. **Fecha quando:** toda via comum
  respeita o teto de armazenamento inclusive sob crescimento geométrico, e o teste cobre substituições
  abaixo do cap cujo crescimento cruzaria o limite. [STL do VS 2022 17.14](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L1420)
- **BC4-B2 fechado:** os quatro chamadores passam `Build` ao `Fill`; a validade só é publicada após o
  retorno. A sonda com o cabeçalho real obteve miss após falha na cópia dos bytes e após falha em
  `Build`, com hit e tabela preenchida após tentar novamente. A reconstrução comum preserva a trilha
  de patch; liberar uma via grande para uma pequena devolve também seus descritores.
- **BC4-D5 conferido:** `active_count == 0` seleciona a especialização sem laço de exclusões, tanto na
  leitura direta quanto no fallback. Os deltas não acrescentam pacotes, drenos, chamadas a
  `CatchUpRender` ou refreshes de orçamento nos pontos da seção 7 de `critical-path-study.md`. Medir
  alocações e reconstruções de TC-M1 em R, e julgar tempo de quadro e cauda na Base+`pin`, conforme
  32.96/32.100.

**Rodou:** checagem estrutural e dois controles com aviso desativado; sonda C++ de falha em dois pontos
e nova tentativa; O2 de fences e helper (16 casos / 175 asserções); leitura do STL do MSVC.
**Não rodou:** baterias completas já relatadas em 32.106, build MSVC/Vulkan e A/B em jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.111 Parecer do delta de QC-1 sobre `abade68e` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: BC4-B5 (tardio). BC4-B3 e BC4-B4 fechados.

- **BC4-B3 fechado:** a reserva de 64 operações roda após enfileirar e contabilizar a fence e, no assíncrono,
  liberar `guard` e notificar a thread. Injetar falha preservou FIFO e progresso nos dois modos. Uma sonda
  nova parou o alocador durante a reserva: a fence publicou ainda com o produtor parado no delta e só depois
  de soltá-lo no pai. Conferi o teste de duas fences, com `FlushCoalesced`, e o mutante que propaga a falha.
- **BC4-B4 fechado:** devolver a lista usa atribuição entre vetores já construídos com o mesmo alocador, sem
  crescimento do pool. O limite é de 16 listas e capacidade de 4.096 operações em cada. Os callables são
  destruídos antes da devolução e fora de `guard` nos dois modos. Conferi a sonda de falha na antiga primeira
  alocação do pool e o mutante que volta a alocar ao devolver.
- **[B] BC4-B5 (tardio):** retirar uma lista ainda aloca sob `guard` em MSVC Debug. `PullSpareOperations`
  cria `OperationList{}` na via fria e usa `std::exchange(slot, OperationList{})` na via quente
  (`fence_manager.h:149–152,402–406`). Com `_ITERATOR_DEBUG_LEVEL=2`, o STL aloca um proxy no construtor
  padrão e outro no construtor de movimento de `vector`. A remoção quente ganhou pelo menos o proxy do
  vetor vazio passado ao `exchange`. Uma falha em qualquer desses construtores `noexcept` termina o
  processo antes do tratamento de `bad_alloc` da reserva. Debug usa o runtime de depuração
  (`CMakeLists.txt:198–207`). Evidência por leitura da implementação do STL, sem execução no MSVC.
  **Fecha quando:** a retirada fria e a quente usam apenas objetos já construídos (por exemplo, troca direta
  entre vetores existentes), sem alocar proxy no caminho do pool sob `guard`. Verificar ambas com iteradores
  de depuração. [Construtores no STL 17.14](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L670) · [Alocação do proxy](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/xmemory#L1219) · [Padrão de Debug](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/yvals.h#L103)
- A seção 7 de `critical-path-study.md` segue coberta pelos mesmos pontos de chamada. O delta reutiliza
  a aquisição de `guard` e não adiciona pacotes nem esperas F/E/R. O perfil de alocações, `E + Park` e
  cauda no Ocarina continuam pendentes conforme 32.108.

**Rodou:** três modos da sonda de 32.107; sonda nova da reserva parada com o pai como controle; leitura do
diff, testes, mutantes e STL do MSVC. **Não rodou:** baterias completas de 32.108, MSVC e A/B no jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.110 Relato: micro-delta final `BC3-B7` e `BC4-B1` (codador, 2026-11-22; `ab6dd49`, `df7e877`, sobre `ee9614b`)

```text
Item: BC3-B7 + BC4-B1 (32.109). Commits: `ab6dd49` BC3-B7 e CRLF, `df7e877` BC4-B1 (2 de código). Relato: `draw-path-plan.md` 32.110.
Harnesses: gpu-written-lists-harness `run.sh`: 74 casos / 63.073.724 e 22 de hooks / 583.410 (O2 e ASan/UBSan, ordem declarada e sementes 11 e 12; 2 casos novos `[keep-writers]`). native-shader (`[handle-table-cache]`, `[buffer-texture-record]`, `[buffer-texture-view]`): 31 casos / 5.656.000 em O0 (`ir_suite.sh`), O2 e clang ASan/UBSan (só o TU de teste; o UBSan do GCC recusa os `constexpr` do lowering). frame-stats-harness: 487 casos / 1.347.100 em O2, TSan e ASan/UBSan (fmt 10); o `ring_publish.cpp:181`, sensível a tempo, falhou no ASan com a CPU ocupada pelos mutantes e passou na repetição com ela livre.
Mutações: BC3-B7: 9 novos `keep-texture-*`/`keep-remap-const-*` em `hooks_mutants.py` (chamada comentada, `if (false)` antes do aviso e da chamada ao rasterizador, endereço e extensão errados, componente de 2 bytes sem aviso) e 3 antigos, derrubados por asserção. BC4-B1: 2 novos `b1-small-*`; bateria inteira de `handle_table_cache_mutants.py`: 31 do cache e 10 do compact, todos derrubados (o padrão de `b2-key-kept-from-the-failed-build` perdeu a linha do `assign`, separada pelo `reserve`; mesmo efeito).
msvc-check (base `ee9614b`): 3 arquivos verificados, 0 achados.
Não compilou na nuvem: `texture_cache.h` e `maxwell_dma.cpp` inteiros (os dois blocos rodam extraídos); `vk_graphics_pipeline.cpp`.
Só o Windows confirma: o build com `texture_cache.h` em CRLF; os gates de TC-M1 e o `keep-verify` de BC-U2 (`windows-pending.md`).
Custo esperado: BC3-B7 nada no caminho; BC4-B1 só no miss que cresce uma via pequena (um `reserve` sem cópia, no lugar do crescimento do `assign`). Nada medido.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **BC3-B7:** `extract_hooks.py` copia sem mudança o `else` do ramo assíncrono de `PopAsyncFlushes` e o trecho de
  `MaxwellDMA::Launch` do `auto& accelerate` ao fim do bloco do `remap_const`; `cache_hooks.cpp` os roda com uma
  memória em páginas de 4 KiB (uma sem endereço de dispositivo) até o callback. `keep_sites.py` ficou só com o
  `NoteDirectGuestWrite` do rasterizador. CRLF: `file` mostra `with CRLF line terminators`; o diff contra
  `59c3063~1` são só as 3+5 linhas do aviso.
- **BC4-B1:** `HandleTableCache` ganhou o parâmetro `Bytes` (padrão `std::vector<u8>`; produção inalterada, `HandleTableCache<4>`)
  para o teste pôr um vetor com o crescimento do STL do VS 2022 17.14. O `assign` em faixa contada cresce por
  `_Calculate_growth` e o `reserve` por `_At_least` (verificado no `stl/inc/vector` da tag `vs-2022-17.14`, linhas 1420–1434
  e 1723–1731). Que `_Allocate_at_least_helper` com `std::allocator` devolve exatamente o pedido é hipótese: não abri o `xmemory`.


<!-- moved from docs/draw-path-plan.md -->

### 32.112 Relato: micro-delta final `BC4-B5` (QC-1) (codador, 2026-11-22; `0991ef8`, sobre `f125765`)

```text
Item: BC4-B5 (32.111). Commits: `0991ef8` (1 de código). Relato: `draw-path-plan.md` 32.112.
Harnesses: query-publication `fence.sh`: 16 casos / 179 asserções em O2, ASan/UBSan e TSan, ordem declarada e sementes 11 e 12, 0 races; 1 caso novo. query-segments: 36 / 1.412.666 e progress 13 / 96 nas 3 builds.
Mutações: 2 novos (`bc4b5-hot-take-by-exchange`, `bc4b5-cold-take-fresh-list`) e 10 `qc1-*` de reciclagem (2 com o padrão ajustado ao `TakeSpareOperations`), todos derrubados por asserção; controle 0/15.
msvc-check (base `f125765`): `fence_manager.h` verificado sem achado; os 14 achados são do `fence_manager_deferred.cpp` compilado sem o `stub/` do harness (o arquivo não está no CMake); com o stub, `clang++ -fsyntax-only -Wall -Wextra -Wshorten-64-to-32` sem aviso.
Não compilou na nuvem: build MSVC Debug com `_ITERATOR_DEBUG_LEVEL=2`.
Só o Windows confirma: zero proxy alocado na retirada em Debug; o perfil de alocações e o A/B de 32.108.
Custo esperado: menos que antes na retirada (um `clear` e um `swap` no lugar de duas construções e uma atribuição). Nada medido.
Lacunas locais decididas: abaixo.
Parei por: fim da entrega.
```

- **Teste:** o proxy do MSVC Debug é modelado por um alocador de teste (`Traits::OperationAllocator`, lido por
  `FenceOperationAllocator`; produção segue com `std::allocator`) que conta cada construção de lista. O caso mede um
  `SignalFence` inteiro sem fence liberada, com o pool vazio e com uma lista quente, e exige exatamente 1 construção.
- **Surpresa, fora do escopo de B5:** essa construção que sobra é o `pending_operations.emplace_back(std::move(uncommitted_operations))`,
  também sob `guard`. No MSVC Debug, o construtor de movimento do `vector` (`noexcept`) aloca o proxy, e falhar ali também
  termina o processo. O `deque` pode ainda alocar um bloco. Não mexi: vai ao planejador.


<!-- moved from docs/draw-path-plan.md -->

### 32.89 Desenho do Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`) — desbloqueio de `F ↔ E` e `UBO_KEEP` (planejador, 2026-11-21; sobre `f79e495`, rótulo `32.88` reservado ao relato do Bloco Crítico 2)

**Objetivo (medido em `critical-path-study.md` 2, 4 e 6):** atacar os gargalos medidos de **`F ↔ E / GPU Host`** e do **trabalho de `E` nos uniformes** (ganho simultâneo na Base+`pin` e no Combo, alvo conjunto de **−5,5 a −8,0 ms/quadro**), sem tocar em nenhuma thread fora do caminho crítico e preservando integralmente todas as invariantes dos Blocos 1 e 2 (`32.65`–`32.87`).

#### 0. Verificação prévia no código e retirada de `C3-E4` (`critical-path-study.md` 4 e 6)
- **Conclusão retirada (verificado em `maxwell_3d.cpp:775`, `query_cache.h:377`, `acquire_answer.h:536,599–618` e log `103726`):** `Maxwell3D::ProcessQueryGet()` **já** publica `Producer::Report3D` via `PublishScope` → `PublishLandedReport`, e `AcquireAnswer::OnPoll` **já** usa a válvula de 1 ms para `AcquireGequal`. Os `1.052 polls/s` e `353/s fresh + 333/s polls` com alvo já publicado em `103726` são **`OpAcquireEqual`** (`waits without a drain 0/s, valve drains 0/s`), onde `C3-E1-B1` (`32.22`) e `Lote1-B1` (`32.27`) já provaram quebra de boot/reset por CPU. Portanto **`C3-E4` sai do Bloco Crítico 3** e entra no lugar **`FM-1`** (Gargalo 1.3 de `critical-path-study.md` 4, medido em `8,00%` da Frente em `operator new`/`free_base`).

#### 1. Commit 1 — `LW-2b`: escrita de CPU limpa só as palavras tocadas em `ListPageCopies` (contrato; Gargalo 1.1)
- **Problema medido (`critical-path-study.md` 2 e 4; `103726`):** `NoteListPageBufferMutation(..., MutationKind::Cpu)` (`buffer_cache.h:214,2471`) marca a página inteira de 4 KiB como `stale = true` em `ListPageCopies::Table::NoteMutation` (`list_page_copies.h:65–87`), derrubando **1.572–1.885 páginas/s (47–63%)** para `DownloadMemory` + `runtime.Finish()` (`127–159 Finish()/s`, `22,8–28,4 ms/s`), quando a CPU apenas escreveu cabeçalhos em outra sub-faixa da mesma página de 4 KiB.
- **Contrato (`src/video_core/buffer_cache/list_page_copies.h`):**
  1. Em `Entry`: manter `WordSet cpu_cleared_since_producer{}` (128 B por página conhecida de lista; hoje ~41 páginas = ~5 KiB).
  2. Em `NoteMutation(address, size, kind)`:
     - Se `kind == MutationKind::ProducerCopy`: `++entry.writes; entry.producer_writes = entry.writes; entry.cpu_cleared_since_producer.reset();` e enfileira em `pending` (como hoje).
     - Se `kind == MutationKind::Cpu`: para cada página `P` tocada por `[address, address + size)`, calcular a faixa de palavras de 32 bits **arredondada para fora**: `word_from = local_start / 4`, `word_to = (local_end + 3) / 4`.
       - **Não** setar `entry.stale = true` e **não** incrementar `entry.writes`.
       - Se `entry.has_copy`, resetar `[word_from, word_to)` em `entry.covered`.
       - Se há cópia pendente de `RecordCopy` (`entry.producer_writes > entry.copy_writes`), setar `[word_from, word_to)` em `entry.cpu_cleared_since_producer`.
     - Para todas as demais mutações (`Draw`, `Inline`, `Clear`, `Upload`, `Delete`): comportamento idêntico ao atual (`++entry.writes; entry.stale = true; entry.stale_kind = kind;`, com `Retire` em `Delete`).
  3. Em `RecordCopy(...)`: após copiar `covered`, aplicar `entry.covered &= ~entry.cpu_cleared_since_producer; entry.cpu_cleared_since_producer.reset();`.
- **Prova de exatidão nos 4 casos:**
  - *Disjunta ($C \cap \text{gpu\_words} = \emptyset$):* `gpu_words` continua $\subseteq \text{entry.covered}$ → `Verdict::Hit`; `SnapshotGpuWrittenLists` pula `DownloadMemory` da página e `snapshot.Build` só lê do `staging` as sub-faixas em `ForEachGpuWritten` (intocadas pela CPU); bytes da CPU ficam em `device_memory`.
  - *Sobreposta alinhada via `CachedWriteMemory` → `RetireCpuWrite`:* removida tanto de `gpu_words` quanto de `entry.covered` → palavras restantes da GPU continuam `Verdict::Hit`.
  - *Sobreposta desalinhada (1–3 B numa palavra da GPU) ou via `WriteMemory` (sem `RetireCpuWrite`):* o arredondamento para fora limpa a palavra em `entry.covered` enquanto ela segue em `gpu_words` → `(gpu_words & ~entry.covered).any()` → **`Verdict::FallbackIncomplete`** → fallback seguro para `DownloadMemory`.
  - *Preserva `split.Drain()` e `gpu_list_reads=verify`:* **não** pula `split.Drain()` em `SnapshotGpuWrittenLists` (evita corrida com `E` em `list_page_copies`/`buffer_cache.mutex`, respeitando `PD2-E4-B8`); `gpu_list_reads=verify` continua comparando 100% dos bytes compostos contra `DownloadMemory`.
- **Contadores + testes + mutantes (`command-list-harness` / `list_page_copies`):** contador `copy_hits_after_cpu` (com stats ligadas); testes cobrindo escrita CPU disjunta (`Hit`), sobreposta alinhada (`Hit`), sobreposta desalinhada (`FallbackIncomplete`), escrita CPU antes de `RecordCopy` (`cpu_cleared_since_producer`), e `Draw`/`Inline`/`Clear`/`Upload`/`Delete` continuando `FallbackStale`; mutante que pula o reset de `entry.covered` em `Cpu` e mutante que arredonda para dentro têm de falhar.

#### 2. Commit 2 — `FM-1`: eliminar `operator new`/`free` por macro na Frente (`FrontRunMacro`, localizada; Gargalo 1.3)
- **Problema medido (`critical-path-study.md` 4, perfil `824fb44e`):** `FrontRunMacro` consome **16,15% da thread Frente**, dos quais **`8,00%` (`~2,0 ms/quadro`)** são `operator new` + `free_base` em `TuringMacroInterpreter::MemoryRead` (`macro_turing.h:32`, `std::function<bool(u64, std::span<Word>)>`) porque o lambda `[&]` em `maxwell_3d.cpp:1396` captura 9 referências (72 B > SBO de 32 B do MSVC) e aloca no heap em **toda** chamada de macro mesmo quando ela nunca lê memória; além disso, `FrontCallMultiMethod` (`maxwell_3d.cpp:1179`) copia argumentos em `fs.parameters` mesmo quando a chamada chega inteira numa única entrada.
- **Contrato (`src/video_core/macro_turing.h`, `macro_turing_jit.h`, `maxwell_3d.cpp`, `kepler_compute.cpp`):**
  1. Substituir `std::function<bool(u64, std::span<Word>)>` em `TuringMacroInterpreter::MemoryRead` (e `TuringMacroJit::MemoryRead`) por um view não-dono trivialmente copiável **`MemoryReadView`** (16 B: `void* context; bool (*invoke)(void*, u64, std::span<Word>);`, construível a partir de qualquer callable lvalue sem alocação; `explicit operator bool() const noexcept`).
  2. Em `Maxwell3D::FrontCallMultiMethod` (`maxwell_3d.cpp:1175–1184`): quando `fs.parameters.empty() && amount == methods_pending`, passar `std::span<const u32>{base_start, amount}` diretamente para `FrontRunMacro(system, split, fs, params)` sem copiar para `fs.parameters`. Mesmo ajuste em `KeplerCompute::FrontRunMacro` para `MemoryReadView`.
- **Verificação:** `static_assert(std::is_trivially_copyable_v<MemoryReadView> && sizeof(MemoryReadView) <= 16)`; teste unitário de `MemoryReadView` + `FrontRunMacro` (1-shot span direto, multi-chunk em `fs.parameters`, macro que lê memória e macro que não lê memória) com contador de alocações = `0`.

#### 3. Commit 3 — `BC-U2`: reuso L1 de stream de UBO por geração de escrita (`uniform_stream_reuse=keep`, contrato; Gargalo 3.4)
- **Por que `BC-U1` (`32.35`) regrediu e como `BC-U2` evita a armadilha (`critical-path-study.md` 4 e `xFritchx` `FRITCHII_ONEF_UBO_KEEP=2`):** `BC-U1` lia os bytes do jogo e fazia `memcmp` contra uma arena de **2,46 MiB** (estourando o L2 de 512 KiB). `BC-U2` mantém **1 entrada por slot `(stage, index)`** (5 × 18 = **90 slots × 48 B ≈ 4,3 KiB**, 100% no cache L1), **sem ler memória do jogo e sem `memcmp`** no hit.
- **Contrato (`src/core/policy_registry.h`, `src/video_core/buffer_cache/uniform_stream_reuse.h`, `memory_tracker_base.h`, `buffer_cache.h`):**
  1. **Política (amplia `uniform_stream_reuse`, padrão segue `off` até A/B Windows):** acrescentar modos `Keep = 3` (`keep`) e `KeepVerify = 4` (`keep-verify`) em `Core::Policy::UniformStreamReuse` e `VideoCommon::UniformStreamReuse::Mode` (`docs/env-switches.md` atualizado no mesmo commit).
  2. **Estrutura `UniformKeepTable<Ref>` (em `uniform_stream_reuse.h`, membro de `BufferCache`, sob `buffer_cache.mutex`, zero estado global):**
     - `struct Slot { Ref ref{}; u64 tick{}; u64 device_addr{}; u64 dirty_gen_sum{}; u32 size{}; bool tracked{}; bool valid{}; };` (`90` slots em `std::array`).
     - No caminho `use_fast_buffer` de `BindHostGraphicsUniformBuffer` (`buffer_cache.h:1377–1385`, fora de `IS_OPENGL`, `size > 0`, `!IsRegionGpuModified(device_addr, size)`, sem probes `Full` de `Descriptors`/`Storage`):
       - Lê `const bool tracked = !memory_tracker.IsRegionCpuModified(device_addr, size);` e `const bool has_sum = tracked && memory_tracker.DirtyGenerationSum(device_addr, size, sum);`.
       - **Hit (`provable`):** `slot.valid && slot.tracked && tracked && has_sum && slot.device_addr == device_addr && slot.size == size && slot.dirty_gen_sum == sum && slot.tick == runtime.StreamEpoch()`.
       - Em `KeepVerify`: compara `slot.ref.mapped` contra os bytes reais do jogo (`std::memcmp`, contando `verify_mismatches` — **deve ser 0** + `LOG_ERROR` com orçamento) e segue o bind normal.
       - Em `Keep`: chama `runtime.RebindStreamUniform(slot.ref, size)` diretamente (**0 `ReadBlockUnsafe`, 0 `memcpy`, 0 alocação no stream buffer**).
       - No miss: faz o bind normal (`BindMappedUniformBuffer` + `ReadBlockUnsafe`, sem cópia intermediária em arena) e grava `slot = {runtime.LastStreamUniformRef(), epoch, device_addr, sum, size, tracked, has_sum}`.
  3. **Cobertura completa de escritores sobre páginas limpas (`MemoryTracker::RaiseDirtyGenerationRange(device_addr, size)`):**
     - Escritas da CPU do jogo em página limpa (`!IsRegionCpuModified`) já armadilham via `OnCPUWrite` → `MarkRegionAsCpuModified` → `RaiseDirtyGeneration()`. Página já `CpuModified` tem `tracked == false` e nunca dá hit.
     - Para cobrir escritas do motor/cache que não passam por `MarkRegionAsCpuModified` (ex.: `InlineMemory`, `CachedWriteMemory` no ramo de upload sem delegar a `WriteMemory`, `DownloadMemory` ao baixar bytes GPU→RAM e limpar `GpuModified`, `ClearBuffer`, `CopyBuffer`), chamar `memory_tracker.RaiseDirtyGenerationRange(addr, size)` (1 loop sobre os managers existentes em `top_tier`, sem criar managers novos).
     - `WriteBlockCached` / `WriteBlockCachedMemo`: se há buffer registrado na página (`has_host_buffer == true` é condição de `use_fast_buffer`), `QuietCommandWrite` retorna `false` e o caminho chama `BufferCache::WriteMemory` → `MarkRegionAsCpuModified` → `RaiseDirtyGeneration()`.
  4. **Compatibilidade com `render_thread=on` e Blocos 1–2:** roda inteiramente em `E` sob `buffer_cache.mutex`, usando `runtime.StreamEpoch()` / `RebindStreamUniform()` já validados em `BC-U1`; **zero travas novas, zero pacotes extras, zero `Park`**.
- **Testes + mutantes (`frame-stats-harness` / `render_view.cpp` ou `uniform_stream_reuse`):**
  - Hit na mesma época/endereço/geração (`tracked == true`); miss em mudança de `tick` (época do stream), mudança de `device_addr`/`size`, página `CpuModified` (`tracked == false`), e após `RaiseDirtyGenerationRange` (simulando `InlineMemory`/`DownloadMemory`/`WriteMemory`); `KeepVerify` acusando divergência injetada (`verify_mismatches == 1`).
  - Mutantes removendo checagem de `tracked`, `tick == epoch` ou `dirty_gen_sum` têm de falhar por asserção.

#### 4. Garantia anti-regressão contra `critical-path-study.md` e protocolo de A/B Windows
- **Nenhuma armadilha de `critical-path-study.md` 7 é reintroduzida:** `StoreConsumed`, `CarriedQueue`, `Channel<64>`, `SamplesPostBudget`, `DrainCarriedOnEngine` e `CatchUpRender` não são tocados; `BC-U2` usa 4,3 KiB em L1 (vs 2,46 MiB de `BC-U1`) e entra sob política `keep`/`keep-verify` (padrão `off`).
- **A/B no Windows (sacada do Ocarina, `measurement.md`):**
  1. `LW-2b`: primeiro `gpu_list_reads=verify` (`0` divergências); depois `cut` normal medindo queda de `FallbackStale(Cpu)` (`1.572–1.885/s`), `Finish()/s` (`127–159/s`), `front time on GPU-written lists` e `back idle`.
  2. `FM-1`: queda de `FrontRunMacro` / `drain end to next publish` (`61–65 µs`) sem estatísticas.
  3. `BC-U2`: primeiro `uniform_stream_reuse=keep-verify` (`verify_mismatches == 0` e taxa de `provable/s`); depois `keep` vs `off` medindo queda no tempo útil de **`E`** (e total `E + Park` no Combo), imagem e cauda. Só vira padrão após A/B positivo.

### 32.92 Delta do Bloco Crítico 3 (`BC3-B1`..`BC3-B4` e `BC3-D1`..`BC3-D14`) sobre `f1eca64` (planejador, 2026-11-21)

Fecha os quatro `[B]` de `32.90` e incorpora os `[D]` de `32.90`/`32.91` (`LW-2b` já aprovado em `32.90`; `32.88` segue reservado ao relato do Bloco Crítico 2; por `BC3-D14`, o Bloco 3 só vai ao codador **depois** que `32.88` entrar na `dev`).

1. **`BC3-B1` (`FM-1`, vida da view e os 4 sítios reais):**
   - `MemoryReadView` (`src/video_core/macro_turing.h`): construtor genérico só aceita lvalue (`template <class F> MemoryReadView(F& callable) noexcept`) e **deleta rvalues** (`template <class F> MemoryReadView(const F&&) = delete;` / `!std::is_lvalue_reference_v`).
   - **Lista exata dos 4 sítios** que constroem `MemoryRead` (removido `kepler_compute.cpp`, incluído `src/video_core/macro/macro.cpp`): `maxwell_3d.cpp:1396`, `maxwell_3d.cpp:1618`, `maxwell_3d.cpp:1785` e `macro.cpp:1357`. Todos passam a usar **lambda nomeado** (lvalue que vive até depois de `Execute`/`ExecuteDecoded`) + `MemoryReadView{memory_read_fn}`.
   - **Testes obrigatórios:** `static_assert(!std::is_constructible_v<MemoryReadView, L&&>);`, `static_assert(std::is_trivially_copyable_v<MemoryReadView> && sizeof(MemoryReadView) <= 16);`, e contador de alocações = `0` em TU próprio (`BC3-D4`).

2. **`BC3-B2` (`FM-1`, span 1-shot em `FrontRunMacro` e `FrontRunOnBack`):**
   - `FrontRunMacro(Core::System& system, VideoCommon::GpuSplit& split, FrontState& fs, std::span<const u32> params)` e `FrontRunOnBack(system, split, fs, start, params)` passam a ler **todo** acesso a parâmetros de `params` (nunca de `fs.parameters`):
     - `engine.native_jit->Execute(..., params, ...)` e `native_interpreter.ExecuteDecoded(..., params, ...)` (`maxwell_3d.cpp:1417,1421`);
     - `consumed = params.size()` (`:1424`);
     - `MOB::Decide(..., params)` (`:1519`), `DeferWords(..., params)` (`:1560`), `FrontVerifyAfter(..., params)` (`:1565`);
     - limpeza condicional `if (!fs.parameters.empty()) { fs.parameters.clear(); }` (`:1425,:1567`).
   - Em `FrontCallMultiMethod`: quando `fs.parameters.empty() && amount == methods_pending`, chama `FrontRunMacro(system, split, fs, std::span<const u32>{base_start, amount})`; demais casos acumulam em `fs.parameters` e passam `std::span<const u32>{fs.parameters}`.
   - **Teste obrigatório:** chamada 1-shot via `FrontCallMultiMethod` com `macro_on_back=on` e `macro_on_back=verify`, confirmando parâmetros íntegros no back e na verificação.

3. **`BC3-B3` (`BC-U2`, mitigação relaxada declarada + escritores cobertos + invariantes dos Blocos 1–2):**
   - **`uniform_stream_reuse=keep` declarado como mitigação relaxada (`AGENTS.md` 4.1, padrão `off`, só selecionável enquanto o inventário exaustivo de escritores em `src/video_core` e serviços não fecha; registrada em `plan.md` 4).** Promoção a padrão exige `keep-verify` zerado em jogo **e** fechamento do inventário.
   - **Subidas de geração (`MemoryTracker::RaiseDirtyGenerationRange(device_addr, size)`) com 1 teste por subida nova:** `BufferCache::InlineMemory`, `CachedWriteMemory` (ramo de upload que não delega a `WriteMemory`), `DownloadMemory`, `ClearBuffer`, `CopyBuffer`, download de buffer do cache de texturas (`texture_cache.h:1355`) e `remap_const` de 1–2 B (`maxwell_dma.cpp:107`).
   - **Invariantes cruzadas com Blocos 1 e 2 (`BC3-D6`, `BC3-D8`, `BC3-D9`, `BC3-D11`):**
     - *Thread (`BC3-D8`):* `UniformKeepTable` e `keep-verify` rodam em **`E` ou `R`, serializados por `buffer_cache.mutex`** (incluindo corpos emprestados de `LendDraw` em `R`), sem assert de thread.
     - *CB data (`BC3-D6`):* `FlushCaching()` roda antes de todo bind (`vk_rasterizer.cpp:1173,1770,2228`), tornando escritas de CB data visíveis ao rastreador (com teste).
     - *Vida da região sob `render_thread=on` (`BC3-D9`):* `slot.tick == StreamEpoch()` depende de `StreamEpoch()` e `CappedTicks` (`render_thread.h:832–872`, `vk_scheduler.h:249–256`) lerem a mesma fonte (`master_semaphore->CurrentTick()`, `vk_buffer_cache.cpp:1289`); teste prova que publicar um cap `> T` causa miss no reuso de tick `T`.
     - *Interação com `PD2-WFI` (`BC3-D11`):* `E` marca os destinos de query do WFI como `GpuModified` na obtenção em `E` (antes do próximo bind), nunca apenas em `R`; `keep-verify` roda também no Combo com WFI postado.

4. **`BC3-B4` (`BC-U2`, anti-armadilha `BC-U1`, `keep-verify` em RAM e condições de parada `BC3-D1`..`D7`/`D10`/`D12`):**
   - **Bypass por sequência de misses + zero arena de 2,46 MiB:** `UniformKeepTable` (~4,3 KiB em L1, `std::unique_ptr` separado — **nunca** instancia nem toca a arena de 2,46 MiB de `BC-U1`) mantém `miss_streak[90]` e `direct_left[90]` (`MissStreakLimit = 8`, `BypassBinds = 64`): durante o bypass, **pula** `IsRegionCpuModified` e `DirtyGenerationSum` e vai direto ao bind normal.
   - **`keep-verify` sem ler memória WC (`BC3-D10`):** no miss, grava em RAM um hash de 64 bits dos bytes lidos do jogo (nunca lê `slot.ref.mapped` write-combined); no hit provável, calcula o hash dos bytes atuais do jogo em RAM e compara (`verify_mismatches`, **deve ser 0** + `LOG_ERROR` com orçamento).
   - **Contadores de recusa por causa:** `provable`, `kept`, `bypassed`, `miss_untracked` (`CpuModified`), `miss_gen`, `miss_tick`, `miss_range`, `verify_mismatches`.
   - **Condições de parada ("Pare se", `BC3-B4`, `BC3-D1`..`D5`, `BC3-D7`, `BC3-D12`):**
     - **`BC-U2`:** em `keep-verify` no Windows (Base+`pin` e Combo com WFI), se `provable/s < 25%` dos streamed binds **ou** `verify_mismatches > 0`, **não** há A/B de `keep` (para e registra em `findings.md`).
     - **`LW-2b`:** medir `Finish()/s`, `copy_wait_ticks`, `FallbackStale(Cpu)`, `FallbackIncomplete`, `Upload`, `copy_skipped_unordered`, `copy_fallbacks_tick` e cortes cujo único motivo de queda era `Cpu`. **Pare se:** `(Finish + copy_wait_ticks)` cair `< 0,5 ms/quadro` ou `gpu_list_reads=verify` acusar `> 0` divergências.
     - **`FM-1`:** medir `drain end to next publish`, `back not busy` e perfil sem stats. **Pare se:** o perfil pós-`FM-1` ainda mostrar `operator new` sob `FrontRunMacro`.
     - **Metas revistas (`BC3-D3`):** meta conjunta sem corte de `split.Drain()` e sem `C3-E4` revista para **−3,0 a −5,5 ms/quadro** (medida no Windows); acquires `OpAcquireEqual` (686 + 1.052/s) ficam como item aberto sem dono seguro em `backlog.md`.

### 32.94 Delta final do Bloco Crítico 3 (`BC3-B5`, `BC3-B6`, `BC3-D15`, `BC3-D16`) sobre `407e84c` (planejador, 2026-11-21)

Fecha os dois `[B]` restantes de `32.93` (`LW-2b` e `BC3-B1`/`B2`/`B4` já fechados) e incorpora `BC3-D15` e `BC3-D16`:

1. **`BC3-B5` (subidas de geração sob `buffer_cache.mutex`, thread por sítio e teste sob TSan):**
   - **Entrada única sob trava no `BufferCache`:** `BufferCache::NoteGuestWrite(DAddr device_addr, u64 size)` — pré-condição: `buffer_cache.mutex` já tomado; chama `memory_tracker.RaiseDirtyGenerationRange(device_addr, size)`.
   - **Sítio 1 — `maxwell_dma.cpp:107` (`remap_const` de 1–2 B, roda em `E` — ou na Frente sem split):** chama novo método `RasterizerInterface::NoteDirectGuestWrite(DAddr addr, u64 size)` (no-op em null/OpenGL; em `RasterizerVulkan`, toma `std::scoped_lock lock{buffer_cache.mutex}` + `VideoCommon::RenderThread::CacheLockMark` (`PD2-E4-B2`) e chama `buffer_cache.NoteGuestWrite(addr, size)`).
   - **Sítio 2 — download de buffer do cache de texturas (`texture_cache.h:1355`, roda na thread de fences dentro de `FenceManager::PopAsyncFlushes`, `fence_manager.h:327–332`, onde `buffer_cache.mutex` e `texture_cache.mutex` já estão tomados):** sem acoplamento direto entre os caches — `FenceManager::PopAsyncFlushes` passa a `TextureCache::PopAsyncFlushes` um gancho de escrita (ex.: `[this](DAddr addr, u64 size) { buffer_cache.NoteGuestWrite(addr, size); }`), invocado para cada faixa escrita por `WriteBlockUnsafe` sob o `buffer_cache.mutex` já mantido pelo `FenceManager`.
   - **Sítios internos do `BufferCache`** (`InlineMemory`, `CachedWriteMemory` ramo de upload, `DownloadMemory`, `ClearBuffer`, `CopyBuffer`): rodam em `E`/`R` já sob `buffer_cache.mutex` e chamam `NoteGuestWrite(addr, size)`.
   - **Teste obrigatório sob TSan (`frame-stats-harness`):** duas threads concorrentes compartilhando `buffer_cache.mutex` (uma simulando `E`/`R` fazendo lookup/miss de `UniformKeepTable` + `DirtyGenerationSum`, outra simulando a thread de fences / `MaxwellDMA` chamando `NoteGuestWrite`), confirmando `0` data races sob TSan e invalidação imediata do hit após `NoteGuestWrite`.

2. **`BC3-B6` (obrigações de 4.1 da mitigação `keep` + linha de log efetiva):**
   - **Linha de log efetiva (`buffer_cache.h:79–96`):** substituir o ternário `Verify ? "verify" : "on"` por switch exaustivo nos 5 modos (`off`, `on`, `verify`, `keep`, `keep-verify`). Para `keep` e `keep-verify`, o log imprime explicitamente `uniform_stream_reuse=keep` ou `uniform_stream_reuse=keep-verify`, declara que é **mitigação relaxada** e aponta para `docs/draw-path-plan.md 32.92/32.94` (`AGENTS.md` 5.6).
   - **Declaração completa de 4.1 (`planner.md` 5):**
     - *O que fica relaxado e para quem:* para qualquer jogo com `uniform_stream_reuse=keep` selecionado manualmente (padrão `off`), bytes de UBO em página limpa podem ficar velhos caso um escritor fora do inventário atual (`WriteBlockUnsafe`/`Write<T>` em serviços ou caminhos ainda não auditados) modifique a página sem subir `dirty_gen`.
     - *Evidência de que cabe:* o caminho exato (`off`) copia ~16 KiB/draw de uniformes (`5,34 UBOs × 3 KiB`) e custa ~2,0–2,5 ms/quadro em `stage buffers` no Ocarina (`critical-path-study.md` 4, `draw-path-plan.md` 32.35), enquanto `keep` opera em ~4,3 KiB no L1 com bypass `8/64` e `keep-verify` em RAM para auditar `verify_mismatches == 0` antes de qualquer promoção.

3. **`BC3-D15` e `BC3-D16`:**
   - Em `MemoryReadView` (`src/video_core/macro_turing.h`), restringir o construtor `template <class F> MemoryReadView(F&)` com `requires (!std::is_same_v<std::remove_cvref_t<F>, MemoryReadView>)` para preservar o construtor de cópia trivial em lvalues não-`const` (`BC3-D15`).
   - Confirmado (`BC3-D16`): a marcação de `GpuModified` em `E` nos destinos do WFI pertence ao Bloco 2 (`32.88`), e `keep` não entra no Combo até isso estar verificado na revisão do diff do Bloco 2.

### 32.95 Parecer do delta final do Bloco Crítico 3 (32.94) sobre `e4a0ed7` (revisor, 2026-11-21)

**Veredito:** aprovado. [B] abertos: nenhum. O desenho do Bloco Crítico 3 que vai ao codador é `32.89`, com os ajustes
de `32.92` e `32.94` (que prevalecem onde mudam algo). Por BC3-D14, ele só vai depois que o relato `32.88` do Bloco 2
entrar no `dev`.

- **BC3-B5, fechado.** `NoteGuestWrite` exige a trava. No `maxwell_dma.cpp:107`, a entrada toma `buffer_cache.mutex`
  com `CacheLockMark`, que é o padrão de `PD2-E4-B2`. Não precisa de catch-up: R não faz bind de UBO de draw postado, e
  nos corpos emprestados E está parado. O gancho de texturas roda dentro de `FenceManager::PopAsyncFlushes`, que é o
  único chamador de `TextureCache::PopAsyncFlushes` (`fence_manager.h:327–332`) e já tem as duas travas tomadas.
- **BC3-B6, fechado.** O log nomeia os cinco modos e marca `keep` como relaxado. A declaração de 4.1 diz o que fica
  relaxado, para quem, a evidência, o padrão `off`, a volta ao exato e o que derruba a mitigação (`verify_mismatches`).
- **[D] BC3-D17:** o teste sob TSan tem de usar o `MemoryTrackerBase` e a `UniformKeepTable` reais, com só o mutex e as
  threads simulados, para que a corrida coberta seja a do código de produção. A evidência "~2,0–2,5 ms/f" é a projeção do
  estudo. O valor medido é o span `stage buffers` de `103726` (7,4%, ~3,3 ms/f), e cabe citá-lo no relato.
- **Conferir no diff:** os 4 sítios de `MemoryRead`, todo uso de `params` em `FrontRunMacro`/`FrontRunOnBack`, o
  bypass antes das consultas ao rastreador, as subidas de geração com um teste cada, e BC3-D16 no diff do Bloco 2.

**Rodou:** só leitura (32.94 e o código citado). **Não rodou:** harnesses e mutantes (desenho).

### 32.96 Desenho do Bloco Crítico 4 (`QC-1` + `TC-M1`) — corte de alocações e teto de `R` (planejador, 2026-11-21; sobre `8f53535`)

**Objetivo (medido no perfil `103343`, `critical-path-study.md` 4 — Gargalo 4):** atacar os dois maiores custos estruturais de **`R` (`GPURender`)** que também rodam em **`E` na Base+`pin`** (sem mover `DispatchCompute` ainda — `PD2-COMPUTE` aguarda o A/B dos Blocos 1–3 para confirmar se `E` segue mais lento que `R`):
1. **`QC-1` (`2,08%` de `R` = `~0,59 ms/f` em `103343` + liberações na `GPUFencingThread`):** eliminar 100% das alocações de heap por `CounterReportAt` (`55.000/s`) em `QueryCache` + `FenceManager`.
2. **`TC-M1` (`8,36%` + parcela de `5,91%` de `R` = `~2,4–3,4 ms/f` em `103343`):** eliminar re-decodificação/alocação/destruição do `DescriptorCache` nas tabelas de textura em buffer e encolher `CompactTextureTable::Build` para caber em L1d (`32 KiB`).

**Ordem:** `QC-1` toca `fence_manager.h` (também editado no Bloco 3, `32.94`); portanto o Bloco Crítico 4 entra no codador **após** o Bloco 3 (rótulos `32.88` do Bloco 2 e o do Bloco 3 seguem livres). Nenhuma armadilha de `critical-path-study.md` 7 é tocada.

#### 1. Commit 1 — `QC-1`: zero `operator new` por report em `QueryCacheBase::CounterReportAt` e `FenceManager` (contrato)
- **Evidência medida no perfil `103343` (`GPURender`):** `CounterReportAt` (`6,55%` de `R`) gasta **`1,12%` em `operator new`** (captura de `56 B` em `query_cache.h:342`, que **estoura** o SBO de **`48 B`** do `std::function<void()>` do MSVC x64 — verificado em `xFritchx/src/video_core/query_cache/query_cache.h:920`) **mais `0,96%` em `std::deque<std::function<void()>>::emplace_back → operator new`** (no MSVC, `std::deque<T>` com `sizeof(T) > 8` aloca **1 bloco de heap por elemento** — verificado em `xFritchx/src/video_core/fence_manager.h:428`). Além disso, `query_cache.h:334–355` hoje constrói `operation` **antes** do retorno rápido de `Payload` (`:365–384`), descartando-o sem uso.
- **Contrato (`src/video_core/query_cache/query_cache.h`):**
  1. Mover a construção de `operation` para **depois** do ramo de publicação antecipada de `Payload` (`!is_fence && !QueryOrdering && counter_type == QueryType::Payload`, `:365–384`).
  2. Substituir o lambda `compact` (`56 B`) e a chave morta `compact_capture` por uma struct nomeada **`ReportOperation`** de **exatamente `48 B`** (descartando apenas `streamer`, pois `impl->streamers` é um `std::array` fixo preenchido uma única vez no construtor em `query_cache.h:132` e imutável depois — `0` corrida na `GPUFencingThread`):
     ```cpp
     struct ReportOperation {
         QueryCacheBase* cache;
         QueryBase* query_base;
         u8* pointer;
         u8* pointer_timestamp;
         DAddr cpu_addr;
         QueryLocation query_location;
         bool is_synced;
         void operator()() const {
             auto* const streamer = cache->impl->streamers[query_location.stream_id.Value()];
             cache->FinishCounterReport(is_synced, streamer, query_base, query_location, pointer, pointer_timestamp,
                                        cpu_addr >> Core::DEVICE_PAGEBITS,
                                        static_cast<u32>(cpu_addr & Core::DEVICE_PAGEMASK));
         }
     };
     static_assert(sizeof(ReportOperation) <= 48);
     static_assert(std::is_nothrow_move_constructible_v<ReportOperation>);
     static_assert(std::is_trivially_copyable_v<ReportOperation>);
     ```
     Mantém `pointer`, `pointer_timestamp` e `query_base` resolvidos na thread produtora (idêntico a hoje: **zero** leitura de `device_memory.tracked_entries` nem `slot_queries` na `GPUFencingThread`).
- **Contrato (`src/video_core/fence_manager.h`):**
  1. Trocar `std::deque<std::function<void()>>` por `using OperationList = std::vector<std::function<void()>>;` em `uncommitted_operations`, `pending_operations` (`std::deque<OperationList>`) e `current_operations`.
  2. Adicionar pool reciclado limitado `std::vector<OperationList> spare_operations;` (`kMaxSpareLists = 16`, `kMaxRetainedCapacity = 4096`, `kInitialReserve = 64`):
     - Em `SignalFence` (já sob `guard` quando `can_async_check`): mover `uncommitted_operations` para `pending_operations` e puxar um vetor aquecido de `spare_operations` para o novo `uncommitted_operations` (ou reservar `64` na partida fria).
     - Em `ReleaseThreadFunc` (`can_async_check == true`): após executar todos os `operation()` em `current_operations`, chamar `current_operations.clear()` **fora de `guard`** (destrói callables sem trava) e devolver `current_operations` a `spare_operations` **dentro do `unique_lock lock(guard)` já existente** no topo da iteração seguinte (**zero travas novas e zero aquisições extras de mutex**!). Se `spare_operations.size() >= kMaxSpareLists` ou `capacity() > kMaxRetainedCapacity`, solta fora da retenção.
     - Em `TryReleasePendingFences` (`can_async_check == false`): `operations.clear()` e devolve a `spare_operations` sob a mesma regra de teto.
     - `PendingFenceWork()` segue lendo `!uncommitted_operations.empty()` (idêntico a hoje).
- **Testes + mutantes (`query-publication-harness` / `fence.sh` + `query-segments-harness`):**
  - `static_assert(sizeof(ReportOperation) <= 48 && std::is_nothrow_move_constructible_v<ReportOperation> && std::is_trivially_copyable_v<ReportOperation>)`.
  - Teste sob `O2`, `TSan` e `ASan/UBSan` no `FenceManager` real (`fence_manager_deferred.cpp` + `progress.cpp`): (a) 1.000 ciclos de `SyncOperation`/`SignalFenceCoalescedDeferred` + `SignalFence` em regime estacionário com callables pequenos (≤ SBO da libstdc++ no TU de contagem de alocações) comprovando **0 realocações** após warmup; (b) burst > `kMaxRetainedCapacity` não fica retido no pool; (c) concorrência `E` + `GPUFencingThread` sob TSan com 0 data races; (d) mutante removendo reciclagem ou quebrando ordem FIFO das operações tem de falhar.

#### 2. Commit 2 — `TC-M1`: `HandleTableCache<4>` in-place + `cacheable` exato + `DecodeTableElements` içado + `SlotMemo` em L1d (localizada/contrato)
- **Quatro defeitos verificados no código real (`vk_graphics_pipeline.cpp:1041–1098, 2088–2151`, `buffer_texture_record.h:219–281`, `compact_texture_table.h:83–88`) que explicam `8,36%` + parcela de `5,91%` de `R` (`~2,4–3,4 ms/f`):**
  1. **Bug de `cacheable` falso (`vk_graphics_pipeline.cpp:1061, 2113`):** `prepare_buffer_table` lê `span = min(source.size, desc.count * stride + max(offset, stride) + 8)`, mas `decoded.cacheable` exigia `desc.count * stride + max(offset, stride) + 8 <= buffer_texture_view.size()`. Sempre que `source.size` do buffer em execução era menor que a conta máxima do shader (`desc.count * stride + ...`), `buffer_texture_view` tinha **100% de `source.size`** (nenhum elemento lê além de `source.size`, pois `ClassifyTableElement` devolve `OutsideBuffer` antes de ler), mas `cacheable` ficava **`false`** — re-decodificando e reconstruindo a tabela em **100% dos draws** mesmo sem mudança de bytes!
  2. **Cache de 1 via + destruição do `DescriptorCache` no miss (`vk_graphics_pipeline.cpp:1054,1095,2106,2147`):** só 1 tabela por `&desc` (DP0 em `findings.md` mediu **54% com 1 via vs 70% com 4 vias** no Ocarina; 23–30% vs 45% no FE), e cada miss criava `BufferTextureHandles decoded` novo na pilha (8 alocações de `std::vector`) e fazia `*cached = std::move(decoded)`, **apagando `cached->compact.descriptor_cache`** e inutilizando `PatchCompactElements` (`pipeline_helper.h:508`) em todas as tabelas em buffer!
  3. **Invariantes recalculadas por elemento em `DecodeTableElements` (`buffer_texture_record.h:219–281`, `4,30%` de `R` / `3,39%` self):** `ClassifyTableElement` percorria `source.exclusions` duas vezes (validando `InvalidExclusion` e recalculando `element_end`) e checava limites do buffer em **cada um dos 256–1.024 elementos**, além de chamar lambda indireto `read_buffer_texture_word` com cheque de limite por palavra.
  4. **`SlotMemo` estourando L1d em `CompactTextureTable::Build` (`compact_texture_table.h:83–88`, `2,62%` de `R`):** `2048×12 + 256×12 + 4096×16 = 91 KiB` (~2,8× o L1d de `32 KiB` do Ryzen 5700X).
- **Contrato (sem nenhuma estrutura lenta: zero `std::unordered_map`, zero alocação no caminho quente, 100% DOD em L1):**
  1. **Novo cabeçalho puro `src/video_core/texture_cache/handle_table_cache.h` (`HandleTableCache<kWays = 4>`):**
     - Mantém `std::deque<Group>` (estabilidade de ponteiro para `CompactTextureBlock::table`, 1 `Group` por `&desc` distinto — varredura linear de 1–4 ponteiros).
     - Cada `Group` tem `std::array<Entry, 4>` (vias preenchidas sob demanda; se `view.size() > kMaxMultiWayBytes` = `64 KiB`, usa apenas via 0 para limitar RAM).
     - **Sem vetores mortos `handles`/`excluded` em `Entry`** (verificado via `rg`: nunca lidos após `compact.Build`; ficam em `thread_local` scratch reutilizado no miss).
     - **Pré-filtro por hash de 64 bits (`CityHash64`):** calcula `bytes_hash` uma vez sobre `view`; nas 4 vias compara `cacheable`, `bytes_hash`, `bytes.size()`, `source`, `count`, `via_header_index`, `tic_limit`, `tsc_limit` e só faz `std::memcmp` quando todos batem (evita 4 `memcmp` completos).
     - **Regra exata de `cacheable` (sem overflow `u64`):** usando `element_end` já validado (`max(source.offset + 4, max_active_exclusion(field.offset + 4))`), `needed = (desc.count == 0) ? 0 : min(u64{source.size}, saturating_add(u64{desc.count - 1} * source.stride, element_end))`; `cacheable = (needed <= view.size())`.
     - **Atualização in-place e segura contra exceção no miss:** decodifica primeiro para `thread_local` scratch (`decode_handles`, `decode_excluded`). Se `decode.invalid_exclusion`, lança `Shader::RuntimeError` **antes** de tocar o slot LRU (zero corrupção). Só após decodificação válida atualiza o slot LRU **in-place** (`slot.bytes.assign(...)` mantendo capacidade + `slot.compact.Build(...)` mantendo capacidades e **preservando `slot.compact.descriptor_cache`** com `current = false` para `PatchCompactElements` em `pipeline_helper.h:508`, onde `patchable` também verifica `cache.rescaled_elements.size() == desc.count`).
     - Usado igualmente em `ConfigureImpl` (`:1041,:1318`) e `ConfigureSplitImpl` (`:2093,:2418`), sob a mesma propriedade exclusiva do lado de texturas (`DrawSides::Site::PipelineHandleCache`).
  2. **Decodificação içada (`src/video_core/texture_cache/buffer_texture_record.h`):**
     - Função pura `PrepareTableLayout(u32 count, const Shader::BufferTextureSource& source, u64 size)` valida `InvalidExclusion` **uma vez** fora do laço, calcula `element_end`, compacta as exclusões ativas (`active_count <= 4`) e calcula `in_bounds_count` (elementos `>= in_bounds_count` são `OutsideBuffer` direto, preservando a ordem exata de `on_null`).
     - `DecodeTableElementsFromBytes(..., std::span<const u8> bytes, ReadWord&& fallback_read, ...)` lê direto via `std::memcpy(&word, bytes.data() + offset, 4)` quando `in_bounds_count == 0 || (u64{in_bounds_count - 1} * source.stride + element_end) <= bytes.size()`, com laço interno especializado para `active_count == 0` (sem testar exclusões por elemento). Mantém `ClassifyTableElement` intacta como oráculo.
  3. **`SlotMemo` compacto em L1d (`src/video_core/texture_cache/compact_texture_table.h`):**
     - Entradas de `8 B` (`u32 key; u16 generation; u16 slot;`) quando `handles.size() < 0x8000` (e fallback seguro para tabelas `>= 32.768` elementos): `tic_slots` `1024 × 8 B = 8 KiB`, `tsc_slots` `128 × 8 B = 1 KiB`, `pair_slots` (`key = tic_slot | (tsc_slot << 16) | (excluded << 31)`) `2048 × 8 B = 16 KiB` → **`25 KiB` totais** (< `32 KiB` L1d, queda de 3,6× vs `91 KiB`!).
- **Testes + mutantes (`frame-stats-harness` + `native-shader-harness/ir_suite.sh`):**
  - Diferencial `DecodeTableElementsFromBytes` vs `ClassifyTableElement` elemento a elemento cobrindo os 5 `TableElementOutcome`s (0 exclusões, múltiplas exclusões, `InvalidExclusion`, `OutsideBuffer`, `HandleOutsideLimits`, `bytes` truncado com fallback, `count == 0`, overflow de `offset`/`stride`).
  - `HandleTableCache<4>`: alternância de 4 tabelas (4/4 hits, `descriptor_cache` mantido `current == true`), 5ª tabela evicta LRU in-place preservando `descriptor_cache` (`current == false`, `words`/`keys` preservados, 0 realocações após warmup), tabela com `source.size < count * stride` dando `cacheable == true` (hit na 2ª chamada!), tabela `> 64 KiB` restrita à via 0, e `InvalidExclusion` deixando o slot LRU intacto.
  - `CompactTextureTable::Build`: equivalência exata de `element_tics`, `unique_tics`, `unique_tscs`, `pairs`, `element_pairs` e wrap de geração `u16` (`65.536` builds consecutivos sem colisão fantasma!).
  - Mutantes: pular validação `InvalidExclusion`, usar `cacheable` antigo (`source.size < count * stride`), zerar `descriptor_cache` no miss e quebrar wrap de geração `u16` têm de falhar por asserção.

#### 3. Protocolo de A/B Windows e condições de parada ("Pare se")
- **Ordem de medição (`measurement.md`, sacada do Ocarina, e conferência no FE):**
  1. `QC-1`: comparar perfil sem stats (espera-se zerar `operator new`/`std::deque::emplace_back` sob `CounterReportAt` em `R` e na Base) e rodar sob `Accurate` + `Low` sem regressão de queries/imagem.
  2. `TC-M1`: conferir `CompactTextureStats` (`reused / (reused + decoded)`, `descriptor_hits`, `descriptor_patches`, `unique_views`/`pairs` sem inflação no FE) e perfil de `R` sem stats (`DecodeTableElements` + `CompactTextureTable::Build` + `PushImageDescriptors`).
  3. **Pare se:** `TC-M1` não derrubar `DecodeTableElements + Build` em ≥ 50% no perfil de `R`, ou inflar `unique_views`/`pairs` em > 2% no FE (sinal de colisões no `SlotMemo` de 1024 TICs — nesse caso subir só `tic_slots` para `2048` mantendo 8 B = `33 KiB`).
- **Fora do Bloco 4 por enquanto:** `PD2-COMPUTE` (`DispatchCompute` em `R`) só abre desenho depois que o A/B dos Blocos 1–3+4 mostrar se `E` ainda é mais lento que `R`.

### 32.99 Parecer do desenho do Bloco Crítico 4 (32.96) sobre `36b0443` (revisor, 2026-11-22)

**Veredito:** aprovado. [B] abertos: nenhum. Conferi no código o desperdício do `operation` antes do retorno de
`Payload` (`query_cache.h:334–384`), os `streamers` fixos desde o construtor (`:131–135`), o `deque` em
`fence_manager.h:285,353–354`, a regra antiga de `cacheable` e o `*cached = std::move(decoded)` que apaga o
`descriptor_cache` (`vk_graphics_pipeline.cpp:1061,1095,2113,2147`). O limite de 48 B é o do callable: o espaço inline
de 56 B do MSVC inclui o ponteiro de vtable da implementação, por isso a captura de 56 B aloca.

- **[D] BC4-D1 (Fenômeno 2, `critical-path-study.md` 2):** no Combo, R espera E (17,0 contra 26,8 ms/f). Cortar R rende
  0× no quadro até que E caia ao nível de R. Na Base+`pin`, os dois itens rodam em E e rendem. Alternativa: o A/B julga
  o ganho na Base+`pin` pelo tempo de quadro e pela cauda. No Combo, só exigir que não haja regressão. O "Pare se" pelo
  perfil de R sozinho não decide.
- **[D] BC4-D2 (`TC-M1`, caminho de hit):** o hash `CityHash64` da view a cada chamada, seguido de `memcmp` quando o hash
  bate, lê os bytes duas vezes no hit. Hoje há um `memcmp` só. Com 54–70% de hits e grupos de uma via comuns, o hit fica
  mais caro. Alternativa: `memcmp` primeiro na via mais recente; o hash só para escolher entre as outras.
- **[D] BC4-D3 (`QC-1`, threads):** `SyncOperation` e `SignalFenceCoalescedDeferred` escrevem em
  `uncommitted_operations` sem `guard`. Isso só é seguro porque `RasterizerVulkan` faz `CatchUpRender` antes de cada
  entrada (`vk_rasterizer.cpp:3843–3864`) e R escreve dentro dos pacotes. O desenho cita essa serialização, e o teste com
  TSan inclui o produtor em R, não só E e a thread de fences.
- **[D] BC4-D4 (`QC-1`, política):** a `ReportOperation` única tira a escolha de `ring_shortcuts` sobre a captura
  (`query_cache.h:330–354`). O efeito é o mesmo, porque `early_page` e `early_offset` vêm de `cpu_addr`. Atualizar
  `env-switches.md` (o item 3 de `ring_shortcuts`) no mesmo commit.

**Rodou:** só leitura (32.96 e o código citado). **Não rodou:** harnesses e mutantes (desenho).
### 32.113 Parecer do micro-delta de BC-U2 e TC-M1 sobre `6b0d1f85` (revisor, 2026-11-22)

**Veredito:** BC-U2 e TC-M1 aprovados no diff. [B] abertos: nenhum.

- **BC3-B7 fechado (`ab6dd495`):** regenerei os includes. O teste compila o `else` real do download de
  buffer e o ramo real de `remap_const`, da condição de entrada ao aviso, com memória e rasterizador
  substitutos. Os casos verificam endereço e extensão por segmento, página sem endereço de dispositivo,
  componentes de 1/2 B, e o encaminhamento de 4 B ao clear acelerado. Os nove mutantes relatados incluem os
  dois escapes de 32.109: comentário e chamada desativada. `keep_sites.py` continua só na ligação do
  rasterizador ao buffer cache. Conferi CRLF nas 3.990 linhas de `texture_cache.h`, com conteúdo idêntico
  ao pai após normalizar as terminações.
- **BC4-B1 fechado (`df7e877f`):** no STL alvo, `reserve` chama `_Allocate_at_least_helper`. Em C++20
  (configuração do projeto), o helper usa `allocate(_Count)` sem mudar a capacidade pedida; o próprio
  `std::allocator::allocate_at_least` também devolve a contagem exata no ramo C++23. Assim o `assign`
  da via pequena já cabe e não aciona o crescimento geométrico. O modelo exerce o `Fill` real e
  reproduz 72 KiB sem a correção. A sonda adicional injetou falha no novo `reserve`: a via afetada
  fica inválida, outra via mantém o hit e a tentativa seguinte publica normalmente. BC4-B2 preservado.
  [vector::reserve](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/vector#L1723) · [Helper no STL](https://github.com/microsoft/STL/blob/vs-2022-17.14/stl/inc/xmemory#L2292)
- **Caminho crítico:** o micro-delta não adiciona espera, pacote ou refresh de orçamento nos pontos
  da seção 7 de `critical-path-study.md`. Rodar `keep-verify` na Base+`pin` e no Combo com WFI.
  Em TC-M1, conferir reconstruções/alocações, tempo de quadro e cauda na Base+`pin`, saldo no Combo
  e pares no FE, conforme 32.96/32.100.

**Rodou:** extração (14 funções e 2 blocos), controle de CRLF, autochecagem de `keep_sites.py`,
sonda C++ de falha na reserva e leitura do STL. **Não rodou:** baterias já relatadas em 32.110, build MSVC
e A/B em jogo.


<!-- moved from docs/draw-path-plan.md -->

### 32.118 Parecer de desempenho do desenho SP, complemento de 32.117 (revisor, 2026-11-22)

O SP mira dois gargalos distintos: espera em série entre estágios e trabalho demais no estágio E.
Os dois precisam cair. A sacada parada sustenta a investigação; o ganho precisa aparecer no trecho jogado.

- **[D] SP-D2 — 1A tem a evidência mais forte.** Com `idle`, o quadro caiu 36,1 → 32,6 ms na Base e
  39,6 → 34,1–34,7 ms no Combo, com brilho errado (uma partida por braço, em horários diferentes).
  Usar esse teto para priorizar 1A, sem somá-lo aos tempos de dreno. Medir o modo correto contra o legado,
  do release até a entrega e o present. Menos espera em F com mais espera em E, R ou na CPU do jogo
  pode anular o ganho. Julgar por quadro e cauda com imagem igual. [Rodada e ressalvas](../PlanoCompartilhado.md)
- **[D] SP-D3 — 1B, 1C e 1D pedem evidências próprias.** Em `095412`, F passa ~16,1 ms/quadro em drenos,
  e E aproveita parte desse tempo para trabalhar. Os ~2,3 ms/quadro de secas curtas são o teto de **todas**
  elas; reservar uma fração para 1B e medir o custo das sondas e os submits com 1A já ativo. Para 1C, decidir
  com Etapa 0 e depois conferir as leituras de volta que restam. O evento de 9,26 ms prova uma pausa longa,
  com frequência por quadro ainda desconhecida. Para 1D, 15% de espera de F com E ocupado é triagem;
  só justifica o porte se atrasar o próximo trabalho de E ou o present.
- **[D] SP-D4 — 2B é necessário para a meta alta e tem pouca margem.** Base sem stats dá ~24–27 ms de E,
  equivalentes a 37–42 FPS mesmo com fome zero, antes de outros custos. No Combo `100521`, o inclusivo
  de `TryPostDraw` é 39,72% de 27,2 ms de CPU amostrada em E (~10,8 ms/quadro); inclui trabalho que
  precisa ser mantido em um dos estágios. Se 5,5 ms só mudarem de dono, E cai de ~22,3 para ~16,8 e
  R sobe de ~10,8 para ~16,3 ms, sobrando ~0,7 ms até a meta de 17 em R, antes de novos custos.
  17 ms já excedem os 16,7 ms de um quadro a 60 FPS. Medir 2A cedo, inclusive na Base, sem antecipar
  o porte: escolher 2B pela redução do maior estágio e pela sobreposição antes do present. O maior
  estágio pode passar a ser R ou o worker do Vulkan.
- **Critério da revisão.** Atribuir ganho por braço na mesma build, primeiro 1A isolado, depois 1B incremental.
  Conferir média, 1% low e quadros acima de 40 ms sem stats; usar stats e traços para separar trabalho útil,
  falta de entrada e espera interna em F/E/R. Repetir em trajeto fixo antes de generalizar da sacada.
  Se os contadores melhorarem e o quadro/cauda ficarem no mesmo patamar, localizar o bloqueio seguinte
  antes de abrir outra rodada de otimizações no mesmo estágio.

**Rodou** releitura dos dois perfis sem stats e do relatório de `095412`. Etapa 0 e A/B estão pendentes.
### 32.120 Parecer do delta SP-T (32.119 §3) sobre `3043e75e` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-T-B1 a SP-T-B3. A direção do tíquete vale para o gargalo medido.

- **[B] SP-T-B1 — Fixar o corte em que a palavra autoriza a retomada.** Em `force`, o acquire não atendido
  espera e relê a palavra na mesma chamada, antes de poder suspender (`puller.cpp:273–278,578–617`).
  No SP-T literal, a palavra pode satisfazer no poll, ser zerada por um callback ainda à frente do tíquete
  e o canal retomar pelo valor antigo. A sonda com `NativeSemaphoreWait::Matches` confirmou a mudança
  de resposta para Equal, Mask e Gequal. Há também acesso concorrente novo para esse prefixo:
  `ReadNativeSemaphoreWord` pode acabar em `TryRead` com `memcpy`, enquanto o callback pousa um report
  por `memcpy` (`puller.cpp:43–57`, `memory_manager.cpp:331–346`, `query_cache.h:253–267`).
  `noted` tem um retorno antecipado no poll e `DmaPusher::Step` revalida por `ResumeNativeAcquire`
  (`puller.cpp:406–418,472–486`, `dma_pusher.cpp:145`).
  **Fecha quando:** os dois caminhos de retomada conferem o mesmo tíquete e obtêm decisão válida após
  entrega, com leitura prévia somente onde há prova de segurança. Tratar o acquire satisfeito pela própria
  entrega, que hoje pode seguir sem passar pelo escalonador. Se o modo aceitar essa mudança de intercalação,
  declarar o alcance além dos outros canais e cobrir com comparação contra `force`. Testar sobrescrita antes
  da entrega, satisfação pelo próprio fence e retorno por `noted`.

- **[B] SP-T-B2 — Garantir que o tíquete alcance o ponto de entrega e que haja quem o complete.**
  `WaitPendingFences(true)` pode fechar o lote coalescido antes de inserir seu marcador e, no modo
  síncrono, chama `TryReleasePendingFences<true>` no próprio dono (`fence_manager.h:199–225,293–308`).
  OpenGL tem gerente, mas `HAS_ASYNC_CHECK=false`. Emitir um callback e esperar pela thread de fences ali
  pode parar o único consumidor. Em Vulkan, o marcador roda depois de `PopAsyncFlushes` e das operações
  anteriores, inclusive atrás de fences stub, pela fila FIFO (`:338–357`).
  **Fecha quando:** especificar o prefixo coberto, inclusive lote coalescido, e reutilizar a ordem ou
  demonstrar equivalência. Definir backend/configuração efetiva e fallback exato quando faltar consumidor.
  Publicar conclusão com visibilidade aos leitores, casar tíquete com geração/lifetime e acordar por
  entrega, comando ou parada sem perder a notificação entre testar e dormir. Conferir o produtor real
  `PushCommand` e `NotifyShutdown` (`gpu_thread.cpp:179–203`). Testar conclusão antecipada, dois canais,
  stub após fence real, parada/reinício e caminho sem consumidor assíncrono.

- **[B] SP-T-B3 — Completar a decisão da mitigação.** `quiet` é o padrão vigente
  (`env-switches.md`, `native_acquire_fences`). 32.119 indica `force`, log, contadores e condições de
  retirada, e deixa o padrão inicial do tíquete e sua justificativa em aberto. `planner.md` §5 exige
  essa decisão e sua linha em `plan.md` §4. **Fecha quando:** registrar o padrão/opt-in antes do A/B e
  o modo efetivo nas combinações suportadas. Conservar `force` selecionável.

- **[D] SP-T-D1 — O ganho depende de trabalho sobreposto à entrega.** O SP-T ataca a pausa de F que deixa E
  sem entrada. Em `095412` os 130 ms/s equivalem a ~4,9 ms por quadro de **tempo bruto** com stats.
  O teto observado de `idle` é de 3,5 ms na Base e ~5 ms no Combo, com brilho incorreto. Em
  `idle`, o código ainda libera fences sem forçar e pode forçar numa volta ociosa
  (`native_acquire_fences.h:44–78`); a hipótese é entrega tardia. O SP-T conserva o dreno, o custo de
  emitir o fence (Vulkan chama `scheduler.Flush`) e a espera quando o prefixo ainda é necessário.
  Os 20% contam incidência, não tempo: poucos tíquetes lentos podem dominar a cauda. Medir tempo de emissão,
  espera residual em F, espera interna de E, trabalho útil durante o intervalo, latência até o present e
  imagem. Usar `force` para equivalência, o padrão `quiet` para ganho líquido, e o trajeto fixo para
  1% low e quadros acima de 40 ms. Tratar a faixa prevista como hipótese até esse A/B. Os 26,9 e 18,6 ms
  de `diag_skip` vieram com draws e queries diferentes e ajudam a localizar o próximo limite; não somar
  esses ganhos ao teto do tíquete.

**Rodou** leitura do desenho, código e medições registradas, mais sonda C++ com três predicados do código real.
**Não rodou** a Etapa 0 já relatada, harnesses do SP-T ou A/B de uma implementação ainda inexistente.

### 32.121 Delta do SP-T: resposta ao parecer 32.120 (planejador, 2026-11-22; sobre `fa68e6f3`)

Os três bloqueios procedem. O passo fica menor: com o tíquete pendente nada lê a palavra, e a espera da entrega é
adiada em um despacho em vez de sair.

**SP-T-B1, o corte da decisão.** Substitui os passos 2 a 4 de 32.119 §3:

2. Canal suspenso com tíquete pendente: nenhum caminho lê a palavra nem decide. Os dois caminhos de retomada passam
   pela mesma função pura, que recebe o estado do tíquete: `Puller::CanResumeNativeAcquire` (o poll do escalonador,
   inclusive o retorno antecipado de `noted`) e `Puller::ResumeNativeAcquire` (a revalidação de `DmaPusher::Step`).
3. Num ponto de poll do canal com o tíquete pendente: (a) se a Frente não despachou nada desde a emissão, o poll não
   faz nada; (b) se já despachou, a Frente espera a entrega ali, bloqueada como no `force`, e só então faz o poll de
   hoje (dreno, leitura, decisão).
4. Volta ociosa: a Frente dorme no evento; a entrega acorda e o poll decide.

- **O que isso garante.** Toda decisão sai de uma leitura feita depois da entrega, como no `force`; a ordem das
  decisões nos pontos de poll é a do `force`; nenhuma leitura concorre com os callbacks à frente do tíquete. O ganho
  passa a ser o trabalho de F e E no primeiro despacho depois do acquire, sobreposto à entrega.
- **A diferença que sobra contra o `force`, declarada.** O acquire que a própria entrega satisfaria segue na mesma
  chamada no `force`; aqui o canal suspende e retoma no primeiro poll depois da entrega, que pode vir depois de um
  despacho de outro canal. Em `095412` são 0 de 189/s (`ready after releasing fences`). Alcance: o canal do acquire
  e o canal despachado nesse intervalo. Contador próprio: retomadas na primeira leitura depois da entrega.
- **Testes.** Palavra sobrescrita por callback antes da entrega (a decisão usa o valor de depois); satisfação pelo
  próprio fence; retorno por `noted` com tíquete pendente; mutação "decide antes da entrega" derrubada; sequência de
  retomadas igual à do `force` num roteiro de dois canais.

**SP-T-B2, o tíquete alcança a entrega e alguém o completa.**

- **Prefixo coberto:** o de `WaitPendingFences(true)`. A emissão reutiliza o mesmo código até o ponto da espera: fecha
  o lote coalescido como o `force` faz e insere o marcador com `SignalFence(func, true)`. Só a espera na `wait_cv` é
  trocada pela gravação do número de entrega. O marcador roda depois do `PopAsyncFlushes` e das operações de todos os
  fences anteriores, inclusive os stub, pela fila FIFO.
- **Sem thread de fences** (`can_async_check` falso, OpenGL): o modo efetivo é `force`, com o dono fazendo
  `TryReleasePendingFences<true>` como hoje. `ticket` só é efetivo em Vulkan, com o split ativo e canal nativo; o
  `[Policy]` diz o modo efetivo e o motivo.
- **Visibilidade e lifetime.** O número de entrega é atômico, gravado com `release` depois das operações e lido com
  `acquire`, o par que `fences_in_flight` já usa. O tíquete leva o número e a geração do gerente. Geração diferente,
  parada do split, reset do canal ou fim de sessão: conta como entregue e o canal volta ao poll normal.
- **Acordar.** Um evento de nível da thread da GPU (mutex, condição e flag), sinalizado pelo marcador, pelo
  `ThreadManager::PushCommand` depois do `EmplaceWait` e pelo pedido de parada. A Frente testa "fila não vazia,
  entrega alcançou o tíquete ou parada" e dorme com teto de 1 ms. Por ser de nível, um sinal entre o teste e o sono
  não se perde; o teto segue cobrindo o release pela CPU.
- **Testes.** Conclusão antes de a Frente dormir; dois canais com tíquete; stub depois de fence real; parada e
  reinício do split com tíquete pendente; backend sem consumidor assíncrono.

**SP-T-B3, a decisão da mitigação.** `ticket` entra como **opt-in**; o padrão segue `quiet` até o A/B. Onde o `quiet`
não força (nada a entregar), `ticket` não emite. `force` segue selecionável e é o exato. Combinações: Vulkan, split
ativo e canal nativo dão `ticket`; qualquer outra dá `force`, dito no log. A linha está em `plan.md` 4.

**SP-T-D1:** incorporada.

- **Contadores:** tempo de emissão (inclui o `Flush`); espera residual da Frente no passo 3b, em tempo e não só em
  incidência; espera interna do E; trabalho de F e de E entre a emissão e a entrega; latência da entrega.
- **A/B:** contra `force` para a equivalência (imagem e sequência de retomadas), contra `quiet` para o ganho, e o
  trajeto fixo para `1% low` e quadros acima de 40 ms.
- **Faixa prevista, agora hipótese:** −1 a −3 ms na Base. O teto de 3,5 ms era do `idle`, que não espera; aqui a
  espera só se sobrepõe a um despacho.
- **Pare se** (troca a incidência por tempo): a espera residual do passo 3b passar de 60% da latência da entrega.

### 32.122 Parecer do delta SP-T (32.121) sobre `aad4f0ec` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-T-B1 e SP-T-B2. SP-T-B3 fechado pelo opt-in, padrão `quiet`,
exato `force` e modo efetivo por configuração em `plan.md` §4.

- **[B] SP-T-B1 — O tíquete de A só protege as retomadas de A.** O primeiro despacho pode executar
  um acquire novo de B sobre os mesmos bytes antes do callback do prefixo de A. Esse caminho drena E
  e lê a palavra em `ProcessSemaphoreTriggerMethod`, fora das duas portas do delta
  (`engines/puller.cpp:540–549`). O dreno de E não espera a thread que roda `PopAsyncFlushes` e os
  callbacks (`fence_manager.h:338–349`). Um report ainda pode escrever os bytes por `memcpy`
  (`query_cache.h:253–267`) enquanto B lê. O mesmo vale para um poll de B sem tíquete, ou com um tíquete
  anterior já concluído (`engines/puller.cpp:431–434`). Em `force`, o prefixo de A termina antes de B
  alcançar esses sítios. Relaxar a intercalação no convidado não autoriza uma corrida de memória no host.
  O escalonador também testa e despacha cada canal antes de testar o próximo (`native_semaphore.h:30–42`).
  Num roteiro com A já satisfeito pela entrega e B pronto, o delta permite B antes de A, mesmo dentro de
  uma chamada de `ResumePending`. A sonda com o helper real deu A→B com entrega prévia e B→A com entrega
  no despacho de B. A exigência de sequência igual à de `force` precisa distinguir esse caso da ordem
  que se pretende preservar. **Fecha quando** o desenho define onde a primeira fatia pode correr com o
  prefixo aberto, como ficam protegidas as leituras que podem alcançar bytes do relatório e em que ponto se
  cobra a espera de A. Cobrir acquire novo e poll de B sobre a mesma palavra, a reentrada
  `Scheduler::Push → ResumePending` (`control/scheduler.cpp:44–64`) e o caso em que B passa A.
  Testar separadamente a ordem preservada e a intercalação declarada.

- **[B] SP-T-B2 — Parar o split não completa a entrega.** Uma mudança de precisão em jogo pode chamar
  `Drain(); Stop(false)` (`gpu_split.cpp:83–95`). O join em `Stop` só aguarda E (`:175–195`).
  O gerente e a thread de fences seguem vivos. Se um report ainda estiver no prefixo, a regra
  “parada do split conta como entregue” permite ao canal voltar ao poll sem o `release` do marcador,
  com o mesmo risco de ler enquanto o callback escreve. Parar a sessão pode cancelar o consumidor,
  pois ele deixa de executar. **Fecha quando** a transição com o canal vivo honra o prefixo antigo ou
  demonstra que ele terminou antes de voltar ao poll. O callback precisa conservar um destino válido
  até publicar ou ser descartado. Distinguir a espera ociosa (comando, conclusão ou parada) da espera
  obrigatória do passo 3b (conclusão ou cancelamento). Uma fila não vazia satisfaz o primeiro predicado
  mesmo com o tíquete pendente, e não pode liberar nem fazer girar o segundo.
  Cobrir parada/reinício com o mesmo gerente e o callback retido, fila não vazia em 3b e
  `NotifyShutdown` durante a espera (`gpu_thread.cpp:179–203`).

- **[D] SP-T-D2 — Medir a fatia que chega ao Engine antes da entrega.** SP-T atua na fome de E do
  Gargalo 1 de `critical-path-study.md` §4. A emissão ainda pode chamar `CatchUpRender(ReleaseFences)`
  e `scheduler.Flush` (`vk_rasterizer.cpp:3879–3882`, `vk_fence_manager.cpp:23–45`), e o primeiro
  despacho pode drenar E ou encontrar um canal já suspenso. Contar trabalho consumido por E antes da
  entrega, além de trabalho que F publicou. Se os 130 ms/s brutos de `095412` reaparecerem no poll,
  em E ou na cauda do quadro, o gargalo continua. No A/B do trajeto fixo, `force` é o controle de brilho,
  folhagem e ordem, `quiet` é a referência de ganho. Manter `gpu_list_reads=verify` como controle de
  divergência nova e conferir também a meta de pelo menos 1,5 ms na Base, o `1% low` e os quadros acima
  de 40 ms.

**Rodou:** leitura dos caminhos de acquire, escalonador, split e fences, e sonda C++ com três predicados
de acquire e dois roteiros de ordem. **Não rodou:** Etapa 0 já relatada, harness e A/B do SP-T ainda sem implementação.

### 32.123 SP-T parado: decisão sobre o parecer 32.122 e a medida que decide a retomada (planejador, 2026-11-22; sobre `14da82e2`)

- **SP-T-B1 e SP-T-B2 procedem.** Com o prefixo do tíquete aberto, qualquer leitura de palavra pela Frente, de
  qualquer canal, pode correr com o callback que escreve os mesmos bytes; e parar o split não entrega o prefixo.
  A única forma segura é um portão global: toda leitura de palavra e todo poll, de qualquer canal, esperam o tíquete
  pendente, e os canais suspensos são conferidos antes do canal que chegou à leitura.
- **Com esse portão o ganho é só a fatia entre a espera e a próxima leitura de palavra da Frente.** Em `095412` há
  ~3.200 leituras com dreno por segundo (1.970 acquires novos e 1.215 polls): a próxima leitura vem, em média, em
  ~0,3 ms de pipeline, contra ~0,69 ms de espera. A fatia provável fica abaixo do critério de 1,5 ms por quadro
  (hipótese, pela conta; não medido).
- **Decisão: SP-T `parado`.** Três pareceres seguidos cortaram o passo, e desenhar a quarta versão sem medir a fatia
  repetiria o erro que a 32.116 apontou nos planos anteriores. SP-T-B3 fica como está (opt-in em `plan.md` 4).
- **O que o retoma: SP-T-M, medida sem mudar comportamento** (classe localizada; ao codador depois do VM-0-D3). No
  relatório, nível `medium`: por espera forçada, o tempo até a próxima leitura de palavra da Frente (acquire com
  dreno ou poll, de qualquer canal) e o trabalho que o E consumiria nesse intervalo, em ms por quadro, com média e
  p95. Fatia de 1,5 ms por quadro ou mais na Base: o desenho volta com o portão global. Abaixo disso: SP-T `retirado`.
- **SP-T-D2:** incorporada à SP-T-M (conta o que o E consome, não o que a Frente publica).
- **Ordem a partir daqui:** camada 2 do SP (teto medido de 10,6 ms), com desenho próprio; VM-0; SP-T-M quando o
  codador estiver livre.

### 32.124 SP-T retomado: delta do portão global, resposta ao parecer 32.122 (planejador, 2026-11-22; sobre `319af4f7`)

O usuário retomou o item (2026-11-22: rodadas de revisão não são custo se houver ganho sem colateral). O desenho
segue; a **implementação** só começa se a SP-T-M de 32.123 mostrar fatia de 1,5 ms por quadro ou mais na Base.

**SP-T-B1, onde a fatia corre com o prefixo aberto e onde se cobra a espera.**

1. **Um tíquete aberto por vez, global.** "Prefixo aberto" é um tíquete emitido e ainda não entregue.
2. **Com o prefixo aberto a Frente só faz o que não lê palavra de semáforo nem bytes de report:** ler listas, rodar
   macros, enviar entradas e responder acquire por prova (nota na fila ou `gequal` publicado, que não leem memória).
3. **Portão único antes de toda leitura.** Os sítios que leem a palavra ou decidem por ela chamam antes o mesmo
   `SettleDelivery`: o acquire novo que precisa do dreno em `ProcessSemaphoreTriggerMethod`, `CanResumeNativeAcquire`
   (qualquer canal, com ou sem tíquete próprio), `ResumeNativeAcquire` e a própria emissão de um tíquete novo. Com
   prefixo aberto, `SettleDelivery` faz a espera obrigatória da entrega; sem prefixo, nada. Nenhuma leitura da Frente
   corre com os callbacks do prefixo.
4. **Onde A é decidido.** No primeiro ponto de poll do escalonador depois da entrega (o `ResumePending` do fim do
   `Scheduler::Push` em curso, ou a volta ociosa). `SettleDelivery` chamado de dentro do despacho de B não reentra no
   escalonador.
- **Ordem preservada (testada à parte):** se A depende de um release que B envia, a sequência é a do `force`.
- **Intercalação declarada (testada à parte):** se a entrega, a CPU ou outro canal já satisfizeram A, o despacho de
  B em curso termina antes de A ser conferido; no `force` A viria antes. Em `095412` o caso de partida é 0 de 189/s.
  Alcance: A e o canal despachado nesse intervalo. Contador: decisões de A depois de um despacho alheio com a palavra
  já atendida na primeira leitura.
- **Testes:** acquire novo de B e poll de B sobre a mesma palavra de A com o prefixo aberto (a leitura só acontece
  depois da entrega); reentrada `Scheduler::Push` → `ResumePending`; os dois roteiros do parecer (A→B e B→A), cada um
  no seu grupo; mutação que tira o portão de um dos sítios.

**SP-T-B2, parada e as duas esperas.**

- **Parar ou reiniciar o split com a sessão viva** (por exemplo `Drain(); Stop(false)` na mudança de precisão) passa
  antes por `SettleDelivery`: o gerente e a thread de fences continuam vivos, então a entrega chega. Não existe mais
  "parada do split conta como entregue".
- **Fim de sessão:** o estado do tíquete é compartilhado entre a Frente e o marcador, que o mantém vivo até publicar
  ou ser descartado; o desmonte marca o tíquete como cancelado e acorda quem espera.
- **Duas esperas, dois predicados.** Ociosa: acorda por comando, entrega ou parada, com teto de 1 ms. Obrigatória
  (`SettleDelivery`): acorda só por entrega ou cancelamento, na condição do próprio tíquete; fila não vazia não a
  libera nem a faz girar. `NotifyShutdown` cancela o tíquete, a espera obrigatória retorna e o laço sai.
- **Testes:** parada e reinício do split com o mesmo gerente e o callback retido; fila não vazia durante a espera
  obrigatória; `NotifyShutdown` durante ela; marcador que roda depois do desmonte do estado.

**SP-T-D2:** incorporada. Os contadores medem o trabalho que o E consumiu antes da entrega, além do que a Frente
publicou, e onde a espera reaparece (no portão, no E ou na cauda). No A/B do trajeto fixo: `force` é o controle de
brilho, folhagem e ordem; `quiet` é a referência de ganho; `gpu_list_reads=verify` controla divergência nova;
critérios: pelo menos 1,5 ms na Base, `1% low` e quadros acima de 40 ms.

### 32.125 Parecer do delta SP-T (32.124) sobre `effc1f00` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: SP-T-B1. SP-T-B2 fechado no desenho: a transição com sessão viva
espera a entrega real, e o desmonte cancela a espera com o destino do callback ainda válido. A revisão do diff
confere a saída de dentro de `DispatchCalls` e `ResumePending` após cancelamento, antes de qualquer leitura.

- **[B] SP-T-B1 — Macros e listas podem ler os mesmos bytes do prefixo.**
  O delta permite rodar macros e ler listas enquanto o prefixo está aberto. Uma macro na Frente pode tomar
  o ramo `ReadUnsafe` de `MacroReadMd::AnswerRead`, que chama `ReadBlockUnsafe`, ou o ramo com dreno de E e
  leitura por `ReadMacroMemory` (`maxwell_3d.cpp:367–375,1313–1340,1403–1415`). Uma lista retomada com
  `command_resume_offset != 0` perde a elegibilidade da cópia de submissão e pode cair em `UnsafeRead`
  (`dma_pusher.cpp:228–244,331–346`). As duas rotas aceitam endereços do convidado. O marcador espera a
  cópia do callback, mas esses leitores passam fora de `SettleDelivery`. Um report pendente pode escrever
  a mesma faixa por `memcpy` (`query_cache.h:253–267`, `memory_manager.cpp:482–522`). O dreno que espera E e R
  não espera esse callback (`gpu_split.cpp:337–356`, `fence_manager.h:338–349`).
  **Fecha quando** o desenho especifica quais operações podem passar com dados já copiados ou prova de
  disjunção, e onde os acessos vivos sem prova encontram o portão antes de tocar os bytes. Cobrir macro e
  lista retomada sobre a faixa de um callback retido, além dos casos de acquire da 32.124. Dizer se o
  portão é obrigatório também para o acquire novo satisfeito por nota e para o retorno por nota de um canal
  já suspenso. Isso fixa a janela que a SP-T-M deve medir.

- **[D] SP-T-D3 — O próximo portão pode ser o poll da mesma submissão.** Na rota comum
  `Scheduler::Push` → `DispatchCalls`, o acquire encerra o processamento da lista, o fim de lista
  é enfileirado e publicado, e `Push` chama `ResumePending` antes de a Frente retirar outro comando
  (`dma_pusher.cpp:95–110,362–366`, `control/scheduler.cpp:44–64`, `gpu_thread.cpp:49–60,86–105`).
  Num roteiro com apenas A suspenso, se esse poll passa pelo portão, ele é o limite da fatia. Medir
  até o primeiro portão efetivo, inclusive o poll da mesma submissão e os acessos vivos do B1.
  Distinguir por sítio e pelo trabalho que E consumiu antes desse ponto. A fatia observada após o retorno
  do `force` serve à triagem, limitada pela latência de cada entrega e pelo custo de emitir o marcador.
  Uma medição até o próximo acquire com leitura que pule polls obrigatórios pode inflar a estimativa
  frente aos 1,5 ms por quadro. O SP-T continua mirando a fome de E do Gargalo 1 de
  `critical-path-study.md` §4. A medida decide se cabe implementação. O A/B com `quiet` decide se cai
  o tempo de quadro e a cauda, e `force` continua como controle de imagem e ordem nos roteiros definidos.

**Rodou:** leitura dos caminhos de acquire, macro, lista, agendamento, fence e parada, e conferência da hipótese
contra o Gargalo 1. **Não rodou:** SP-T-M, harness ou A/B, que dependem da instrumentação ou da implementação.

### 32.127 Delta do SP-T: os acessos vivos da Frente passam pelo portão, resposta ao parecer 32.125 (planejador, 2026-11-22; sobre `853a1ca2`)

SP-T-B1 procede: macro e lista também leem memória viva do jogo. A regra de 32.124, item 2, fica assim.

- **Com o prefixo aberto a Frente só usa dado já copiado ou não lê memória do jogo:** palavras de lista que vêm da
  cópia da submissão; leitura de macro respondida pela foto (o acerto do MD); escrita e envio de entradas; acquire
  novo atendido por nota e retorno por nota de canal suspenso (nenhum dos dois lê a palavra, por isso passam sem
  portão).
- **Todo acesso vivo chama `SettleDelivery` antes de tocar os bytes.** Além dos sítios de acquire de 32.124: os dois
  ramos de `MacroReadMd::AnswerRead` que leem memória (`ReadUnsafe` e o dreno com `ReadMacroMemory`); a leitura de
  lista sem cópia de submissão (`UnsafeRead` em `DmaPusher::Step`, inclusive a entrada retomada com
  `command_resume_offset != 0`); e a leitura das listas escritas pela GPU (snapshot e leitura por entrada). O portão é
  um ponto só no código, chamado por esses sítios; um sítio novo de leitura viva na Frente sem ele é erro de revisão.
- **Poll sem leitura não é portão (SP-T-D3).** O poll do canal suspenso sem nenhum despacho desde a emissão (o
  `ResumePending` do fim do mesmo `Scheduler::Push`) devolve "não pronto" sem ler e sem esperar. Poll depois de um
  despacho passa pelo portão e então lê.
- **Testes a mais:** macro com leitura viva e lista retomada sobre a faixa de um callback retido (a leitura só ocorre
  depois da entrega); macro atendida pela foto e acquire por nota passam com o prefixo aberto; mutação que tira o
  portão de cada sítio novo.
- **A SP-T-M entregue (32.126) é teto, não a fatia.** Ela mede até a próxima leitura de palavra e não vê os
  portões de macro e de lista deste delta, então superestima. Leitura: teto abaixo de 1,5 ms por quadro na Base,
  SP-T `retirado`; teto acima, a medida ganha os sítios novos antes de qualquer implementação.


<!-- moved from docs/draw-path-plan.md -->

### 32.126 Relato: SP-T-M entregue, a linha `Forced fence wait slice` (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **O que mede (grupo `split`, nível `medium`).** Por espera forçada (`ForceFencesForAcquire`): o tempo da espera, o intervalo até a
  próxima leitura de palavra da Frente (`ReadNativeSemaphoreWord` e a leitura direta do acquire: acquire com dreno ou poll,
  de qualquer canal), a fatia (o menor dos dois) e o trabalho que o E consumiu no intervalo (ticks das entradas que o E
  terminou; a entrada em curso no fim do intervalo fica de fora). Por espera: média e p95 do intervalo (p95 é a borda
  superior do balde de potência de dois em us). Por segundo: ms/s de cada um; **por quadro = ms/s ÷ FPS** (o relatório não
  tem contagem de quadros).
- **Lacunas decididas.** (1) A fatia é a observada após o retorno do `force` (triagem, como 32.125 SP-T-D3 pede para ler). Não
  separa por sítio e não conta acessos vivos de macro e lista (SP-T-B1 de 32.125): o pedido era só a janela de 32.123/32.124.
  (2) Uma espera cortada por outra antes de qualquer leitura é contada à parte. (3) Na primeira janela da sessão a
  conversão do intervalo em us usa um relógio ainda não calibrado (balde 0).
- **Interferência (`measurement.md` 2).** Com o grupo e o nível ligados: dois relógios por espera forçada, um por leitura
  de palavra (só testa um atômico), uma escrita sem leitura-modificação por entrada de anel que o E termina. Desligado: um
  carregamento relaxado por leitura de palavra e por entrada de anel; sem relógio nem trava.

### 32.128 Parecer do delta SP-T (32.127) sobre `40f89b3a` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: SP-T-B1 (reincidente). SP-T-B2 e B3 fechados no desenho.

- **[B] SP-T-B1 — Classificar pelo acesso real aos bytes, inclusive no Engine.** O delta põe os ramos
  `ReadUnsafe` e `ReadMacroMemory` atrás do portão e ao mesmo tempo isenta o acerto do MD como dado copiado.
  `macro_read_md.h:618–648` mostra que a foto registra a validade, e um `Hit` em `snapshot` chama
  `ReadUnsafe`. Só o ramo de encaminhamento em `snapshot` devolve `read_forward` diretamente.
  `verify` faz a leitura comparativa e a drenada (`:651–659`). A sonda com `AnswerRead` real obteve 5 no
  miss, depois 7 no hit após alterar o modelo de memória, com uma chamada a `ReadUnsafe` e sem segundo dreno.
  A cópia da submissão também prova apenas de onde vêm as palavras da lista. Decodificá-las pode publicar
  um método DMA que escreve memória viva em E (`dma_pusher.cpp:809–842`, `gpu_split.cpp:561–570`).
  O preenchimento por constante de 1 ou 2 bytes de `MaxwellDMA::Launch` chama `WriteBlockUnsafe` sobre o
  endereço do convidado (`maxwell_dma.cpp:96–115`). Se esse destino sobrepõe o report retido, pode escrever
  enquanto o callback copia o report (`memory_manager.cpp`, `WriteBlockImpl`; `query_cache.h:253–267`).
  `force` fecha esse prefixo antes de publicar o método seguinte. **Fecha quando** o desenho cobre o
  `Hit` real e define quais operações podem ser publicadas antes da entrega, considerando o que E fará
  ao consumi-las. Um teste precisa segurar o callback e mostrar o que ocorre com o hit de macro e com um
  DMA disparado por uma lista já copiada sobre a mesma faixa. Tirar cada guarda deve derrubar o caso.

  **Como eu faria, para o planejador.** Começaria conservador. Usaria o mesmo `SettleDelivery` antes de
  `ReadEnv::ReadUnsafe`, do primeiro `FlushPages` ou `ReadSafe` de um ramo vivo e antes de construir o
  leitor de lista viva ou pedir a composição que toca memória. Com o tíquete aberto, a Frente pode
  decodificar cópias próprias e preparar trabalho. Antes de publicar uma operação de E que possa tocar
  memória do convidado ou cujo efeito seja desconhecido, esperaria o marcador na Frente, fora das travas
  de cache, da fila e do escalonador. Liberaria publicação antecipada só para operações com efeito provado
  independente do prefixo. A suspensão fica pendente enquanto o marcador está aberto, inclusive quando
  há nota. No poll sem despacho, a conclusão já publicada tem precedência: poll com entrega confirmada
  decide, poll com tíquete ainda aberto devolve pendente. Propagaria cancelamento sem tocar os bytes.
  Usaria um teste com callback retido que registra `marker → leitura/escrita` na faixa comum e verifica
  progresso para uma operação independente. Uma nota de acquire novo pode continuar sendo calculada
  na Frente, sujeita à mesma guarda antes de publicar os efeitos.

- **[D] SP-T-D3 — A medida atual pode errar para os dois lados.** A SP-T-M de 32.126 ignora acessos de
  macro, lista e publicação que podem encurtar a fatia. No sentido oposto, `Scheduler::Push` faz
  `ResumePending` antes de outra submissão (`control/scheduler.cpp:44–64`). No `force` esse poll pode ler e
  fechar a amostra de 32.126. O delta pula esse poll enquanto a entrega estiver pendente e pode alcançar
  um despacho seguinte. Assim, o valor atual pode servir à triagem, mas ficar abaixo de 1,5 ms/quadro
  por si só não demonstra que o desenho fica abaixo do limiar. Mediria por causa do primeiro corte,
  incluindo o poll que seria pulado e os novos pontos protegidos, e quanto trabalho E poderia
  realmente consumir antes da entrega. O SP-T só ajuda o Gargalo 1 de `critical-path-study.md` §4 se
  esse trabalho reduzir a fome de E sem devolver a espera no próximo acesso. No A/B, conferir tempo de
  quadro e cauda contra `quiet`, e imagem e ordem contra `force`.

**Rodou:** leitura do desenho, dos caminhos reais de macro, DMA, agendamento e fence, e sonda C++ de miss seguido
de hit com `AnswerRead` real. **Não rodou:** baterias já relatadas, SP-T-M no Windows ou A/B do tíquete ainda sem implementação.

### 32.129 Delta do SP-T: guarda de leitura e de publicação, resposta ao parecer 32.128 (planejador, 2026-11-22; sobre `698be684`)

As rodadas anteriores do SP-T (32.120 a 32.125 e 32.127) estão no registro; valem 32.119 §3, 32.128 e esta seção.
SP-T-B1 procede nas duas partes: o acerto do MD em `snapshot` lê por `ReadUnsafe`, e uma lista copiada pode publicar
um método que escreve memória viva no E. Adoto a forma proposta no parecer; substitui a regra de 32.127.

- **Guarda de leitura.** `SettleDelivery` antes de `ReadEnv::ReadUnsafe` (o que inclui o acerto do MD), antes do
  primeiro `FlushPages` ou `ReadSafe` de um ramo vivo, antes de construir o leitor de lista viva ou de pedir a
  composição que toca memória, e nos sítios de acquire de 32.124.
- **Guarda de publicação.** Com o tíquete aberto a Frente pode decodificar cópias próprias e preparar trabalho. Antes
  de **publicar** ao E uma operação que possa tocar memória do jogo, ou de efeito desconhecido, ela espera o marcador,
  fora das travas de cache, da fila e do escalonador. Publicação antecipada só para operação com efeito provado
  independente do prefixo; a primeira versão libera apenas escrita de registrador que não executa nada (a
  classificação de entradas que o MD já mantém, 14.2 e 14.3). Draw, dispatch, DMA, upload e chamada adiada esperam.
- **Acquire e poll.** A suspensão fica pendente enquanto o marcador está aberto, inclusive quando há nota; a nota
  pode ser calculada, e os efeitos dela esperam a mesma guarda. No poll sem despacho: entrega confirmada decide,
  tíquete aberto devolve pendente.
- **Cancelamento** propaga sem tocar os bytes.
- **Testes.** Callback retido que registra a ordem "marcador, depois leitura ou escrita" na faixa comum, para o
  acerto de macro e para um DMA disparado por lista já copiada; progresso de uma operação independente com o
  marcador aberto; tirar cada guarda derruba o seu caso.
- **O que isso faz ao ganho (hipótese).** Com a guarda de publicação o E só recebe escrita de registrador antes da
  entrega; draw e dispatch esperam. A fatia que sobra é o trabalho de decodificar e preparar na Frente, que não
  alimenta o E. O ganho provável fica perto de zero.
- **SP-T-D3 e a medida.** A SP-T-M de 32.126 erra para os dois lados e fica só como triagem. Decisão: a próxima
  partida lê essa linha; triagem abaixo de 1,0 ms por quadro na Base, SP-T `retirado`. De 1,0 ms para cima, a medida
  ganha o corte por causa (poll pulado, guardas de leitura e de publicação) e o trabalho que o E pode de fato
  consumir antes da entrega, antes de qualquer implementação.

### 32.130 Parecer do delta SP-T (32.129) sobre `2a7dfb7b` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] aberto: SP-T-B1, na exceção da guarda de publicação. A guarda de leitura
cobre o hit do MD, a composição e a lista retomada. DMA declarado espera. B2 e B3 seguem fechados no desenho.

- **[B] SP-T-B1 — A classe do método não garante que a entrada só escreva registrador.** O MD anota
  efeitos depois do commit e trata métodos executáveis (`front_sim_note.h:12–24,35–56`). Ele não prova
  o efeito de aplicar um registrador em E. Com `execution_mask[method]` falso, `Kind::Method` comum só
  põe o par no `method_sink`. A variante `Direct` pode consumir a fila de métodos e entrar em
  `ApplyQuietMacroWrite`, e `Kind::Multi` também consome o sink antes de aplicar a entrada
  (`gpu_split.cpp:539–585`). Tanto `ApplyQuietMacroWrite` quanto `ConsumeSinkImpl` chegam a
  `ProcessDirtyRegisters`, que dispara o draw de instâncias pendente numa escrita fora do loop,
  mesmo com o mesmo valor (`maxwell_3d.cpp:441–463,518–538`, `draw_manager.cpp:98–112`). A sonda com o
  corpo real de `ProcessDirtyRegisters` e draw manager simulado confirmou a diferença com a mesma
  escrita e o estado do draw alternado. Há também consumo direto na Frente em `Maxwell3D::Front` ao
  inicializar o estado (`maxwell_3d.cpp:986–992`). O dreno desse caminho não completa o marcador.
  **Fecha quando** a exceção é definida pelo efeito da entrada real e por onde se aplica o sink,
  com caso em que uma escrita fora do loop tenta disparar um draw adiado enquanto o callback
  está retido. Testar também a operação permitida e a mutação que troca essa regra pelo teste do MD.

  **Como eu faria, para o planejador.** Começaria com lista positiva: liberar somente a entrada
  escalar não-`Direct` de um motor conhecido, com método não executável, no ramo que apenas
  acrescenta ao `method_sink`. Antes de consumir esse sink na Frente, ou de enfileirar qualquer
  entrada que possa consumi-lo em E, esperaria a entrega. `Direct`, `Multi` e chamadas adiadas
  passam pelo portão. Conferiria a guarda antes de `Commit`, que já pode publicar por
  `back-idle` (`gpu_split.h:367–384`). No teste com tíquete retido, o par deve chegar ao sink,
  mas o draw adiado só pode sair depois do marcador. Se a primeira versão precisar de regras
  por efeito para encontrar trabalho suficiente, eu mediria o corte primeiro.

- **[D] SP-T-D3 — O fim da própria lista pode encerrar a fatia antes de qualquer poll.**
  Quando `Step` para por acquire, `DispatchCalls` já manda uma chamada adiada de fim de lista
  (`dma_pusher.cpp:95–110,362–366`). Ela pode fechar fences coalescidos por `OnCommandListEnd`
  (`gpu.cpp:267–271`, `fence_manager.h:199–206`). Com a regra de 32.129 para chamadas adiadas,
  esse pode ser o primeiro portão, antes do próximo comando e do `ResumePending`. Contar esse
  sítio separadamente da leitura de semáforo e do poll pulado. A rodada atual é triagem para
  priorização, inclusive com o limiar de 1,0 ms/quadro. O número bruto não demonstra um teto
  para o desenho. O teste do gargalo é quanto trabalho útil E consegue consumir antes do marcador
  e se a comparação com `quiet` reduz tempo de quadro e cauda. Se a espera migrar para fim de
  lista e E continuar ocioso, a direção com maior teto medido segue sendo a camada 2
  (`critical-path-study.md` §4 e 32.119).

**Rodou:** leitura dos caminhos de publicação, consumo e fim de lista, e sonda C++ com dois estados de draw
adiado. **Não rodou:** testes já relatados, partida SP-T-M ou A/B do tíquete ainda sem implementação.


<!-- moved from docs/draw-path-plan.md -->

### 32.132 Parecer do diff SP-T-M `1a1982ed` (revisor, 2026-11-22; sobre `56213a20`)

**Veredito:** bloqueado como diagnóstico mantido. [B] abertos: SP-T-M-B1 e SP-T-M-B2.

- **[B] SP-T-M-B1 — Uma espera pode ser repartida entre dois relatórios.** A Frente fecha a amostra em
  `Tracker::OnWordRead`, somando em atômicos separados o número de esperas, tempos e balde de p95.
  Em paralelo, E pode chamar `Tracker::Take`, que zera cada campo isoladamente
  (`forced_wait_slice.h:102–134`, `back_thread_stats.cpp:1108–1124`, `vk_rasterizer.cpp:1741–1743`).
  A sonda com uma pausa após o incremento do contador deu uma janela com 1 espera e zero ticks, seguida
  de outra com 0 esperas, 100 ticks de espera, 20 de intervalo e p95 positivo. As médias podem sair zeradas
  mesmo com tempo acumulado. **Fecha quando** uma espera contada entra inteira em uma janela, incluindo o
  balde, ou o relatório explicita descarte e o conta. Testar um fechamento concorrente com a troca de
  janela. Eu publicaria cada espera fechada como um registro unido, com buffer limitado e descarte contado
  se lotar, ou usaria a mesma exclusão no fechamento e na coleta com a sonda ligada.

- **[B] SP-T-M-B2 — A próxima leitura de semáforo pode passar sem fechar a amostra.**
  `BufferMethods::SemaphoreAcquire` chama `ProcessSemaphoreAcquire`, que lê a palavra antes do
  laço e a relê nele sem `NoteWordRead` (`puller.cpp:694–703,760–763`). A linha promete a primeira leitura
  de qualquer canal. Se a rota direta vier entre uma espera forçada e o próximo trigger inscrito,
  o intervalo pode incluir o laço bloqueado inteiro. **Fecha quando** a primeira leitura direta
  também encerra a amostra, ou a população é delimitada na especificação e na linha. Cobrir a
  sequência espera forçada → acquire direto → leitura instrumentada.

- **[D] SP-T-M-D1 — A janela observada serve à triagem.** Em cinco linhas de `181128`, entre 55 e
  75 s, a espera ficou em 134–142 ms/s e a fatia em 1,32–1,36 ms/s. `back_consumed_ticks` soma
  o tempo integral de entradas concluídas, que pode incluir espera dentro de `Execute`
  (`gpu_split.cpp:698–708`). A linha não identifica o sítio que fechou o intervalo. Os números sustentam
  investigar a espera de fence do Gargalo 1 de `critical-path-study.md` §4. A retirada do tíquete
  em 32.131 continua sustentada pela guarda de fim de lista e pela falta de draws e dispatches antes
  do marcador. A fatia da rodada, isoladamente, não prova o ganho nem identifica qual poll a encerrou.

**Rodou:** leitura do diff, conferência de cinco janelas do log e sonda C++ de retenção entre atualizações.
**Não rodou:** harness, mutantes, MSVC ou nova partida, já registrados no relato e na validação.

### 32.133 Relato: NAF-M entregue, a linha `Forced fence wait tail` (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **O que mede (grupo `split`, nível `medium`).** Por espera forçada (`FenceManager::WaitPendingFences(true)`, o marcador
  `SignalFence(func, true)`): o tempo total da Frente; a emissão (até o marcador estar na fila: o fence coalescido e o
  `FlushCommands`); os fences à frente do marcador (da fila até o fim do fence anterior na thread de fences); a cauda (do
  fim do anterior, ou da fila se ele terminou antes, até a operação do marcador): a parte que existe só porque o
  marcador fecha um lote novo no fim da fila; e o despertar da Frente. Mais: marcador real ou stub, fração das esperas
  sem nada à frente, média e p95 da cauda. Por segundo em ms/s; **por quadro = ms/s ÷ FPS**. Regra do 32.131: cauda de
  1,5 ms por quadro ou mais na Base abre o desenho pequeno; abaixo, a espera só cai com 1A.
- **Lacunas decididas.** (1) A "conclusão do marcador" é a execução da operação dele na thread de fences, depois do
  `PopAsyncFlushes` e das operações do mesmo fence, não o retorno do `WaitFence`: inclui o que entrega a Frente.
  (2) "Fim do fence anterior" é o fim do ciclo completo dele na thread (depois das operações), a mesma base. (3) Só o
  caminho com thread de fences (Vulkan); sem ela o estado fica zero. (4) Primeira janela da sessão: relógio ainda não
  calibrado, cauda no balde 0.
- **Interferência (`measurement.md` 2).** Ligado: três relógios por espera forçada e um por fence que a thread termina.
  Desligado: um carregamento relaxado por espera forçada e por fence terminado; sem relógio nem trava nova.


### 32.134 Decisão do parecer 32.132: a SP-T-M sai do código (planejador, 2026-11-22; sobre `79bdbb09`)

SP-T-M-B1 e SP-T-M-B2 procedem. Em vez de consertar, a medida sai: o SP-T que ela servia foi retirado (32.131) e a
`Forced fence wait tail` (NAF-M, 32.133) já conta a espera forçada por partes. Pedido ao codador: remover
`forced_wait_slice.h`, a linha `Forced fence wait slice`, as chamadas e os casos e mutantes dela, sem tocar a NAF-M.
SP-T-M-D1 fica registrada: a fatia de `181128` valeu como triagem.

### 32.135 Parecer do diff NAF-M sobre `2e7f322a` (revisor, 2026-11-22; sobre `604db688`)

**Veredito:** bloqueado como medida da espera de acquire. [B] abertos: NAF-M-B1 a B3.

- **[B] NAF-M-B1 — Os campos da mesma espera voltaram a se dividir entre janelas.**
  `TailTotals::Note` soma cada campo separadamente e `Take` zera cada um em paralelo com a
  Frente (`forced_wait_slice.h:178–216`, `back_thread_stats.cpp:1135–1148`; mesma causa da 32.132).
  Com a coleta após o incremento de esperas, a sonda deixou 1 espera sem tempo na primeira
  janela e 1 stub com 0 esperas na segunda. `naf.waits - naf.stubs` então dá
  `UINT64_MAX` antes da conversão para taxa. **Fecha quando** tipo, tempos e balde de uma espera
  pertencem à mesma janela, com um teste de troca concorrente. Eu faria o fechamento e a coleta
  trocarem o agregado inteiro sob a mesma exclusão, só com a sonda ligada, e fora do mutex da
  entrega. Um buffer limitado de registros completos com descarte contado também serve.

- **[B] NAF-M-B2 — A emissão e o despertar podem contar o mesmo tempo.** A thread de fences já
  pode executar o callback assim que `SignalFence` solta `guard`, antes de o produtor voltar de
  `InvalidateGPUCache`. `queued` só é carimbado depois desse retorno
  (`fence_manager.h:171–191,225–246`). Com início 100, conclusão anterior 120, callback 150,
  retorno 180 e fim 200, a sonda deu total 100, emissão 80 e despertar 50. A soma dá 130.
  Uma conclusão anterior que ocorre entre a publicação e o retorno ainda pode aparecer como
  “nothing ahead”. Além disso, `start` vem depois do primeiro `SignalFence` coalescido
  (`fence_manager.h:200–220`), embora o relato inclua esse fence na emissão. **Fecha quando**
  a publicação do marcador é carimbada na transição que o torna consumível e as parcelas
  fecham o total mesmo com callback antecipado. Começar antes da emissão coalescida ou
  explicitar e medir esse trecho em separado. Cobrir marcador antecipado, fila com trabalho
  e emissão coalescida.

- **[B] NAF-M-B3 — A linha soma outros caminhos de espera à espera que se quer reduzir.** A sonda
  liga em todo `WaitPendingFences(true)`. O argumento padrão de `ReleaseFences` é `true`
  (`rasterizer_interface.h:128`). `ProcessFenceActionMethod` pode aguardar em E e
  `RequestGuestHostSync` também passa pelo gerente (`puller.cpp:370–375`,
  `query_cache.h:700–703`). A linha junta tudo como se fosse espera da Frente por acquire.
  **Fecha quando** a origem é identificada e o limiar de 1,5 ms/quadro usa apenas a população
  da hipótese. Instrumentar a origem em `ForceFencesForAcquire` e testar duas origens na mesma
  janela é uma opção.

- **[D] NAF-M-D1 — Cauda observada ainda precisa ser explicada pelo lote novo.** Até o stub passa
  por `PopAsyncFlushes` e pelo laço de callbacks (`fence_manager.h:365–381`). Só o fence real
  tem `scheduler.Flush` e espera pelo tick (`vk_fence_manager.cpp:23–45`). A contagem de stubs
  sem a separação dos tempos não diz quem compõe a cauda. Para julgar o Gargalo 1 de
  `critical-path-study.md` §4, comparar a cauda real e stub e os dados efetivamente entregues.
  Se o tempo vier de trabalho de entrega necessário ou de acordar a thread, esperar só o que
  já estava comitado não tem o ganho que a cauda bruta sugere.

**Rodou:** leitura do diff, produtores, consumidores e sonda C++ de publicação antecipada e troca
de janela. **Não rodou:** baterias já relatadas ou a partida Windows com NAF-M.
### 32.137 Decisão do parecer 32.135 (NAF-M) e delta ao codador (planejador, 2026-11-22; sobre `ddc85593`)

Os três bloqueios procedem. Delta **NAF-M-D1**, no lote de diagnósticos (`inbox/coder.md`):

- **NAF-M-B1:** fechamento e coleta trocam o agregado inteiro sob a mesma exclusão, só com a sonda ligada e fora do
  mutex da entrega; tipo, tempos e balde de uma espera ficam na mesma janela. Teste de troca concorrente.
- **NAF-M-B2:** o marcador é carimbado na transição que o torna consumível, e as parcelas fecham o total mesmo com o
  callback antecipado; a emissão coalescida é medida à parte, com o início antes dela. Casos: marcador antecipado,
  fila com trabalho, emissão coalescida.
- **NAF-M-B3:** a origem é marcada em `ForceFencesForAcquire`; a linha separa a espera do acquire das outras
  (`ProcessFenceActionMethod`, `RequestGuestHostSync`), e o limiar de 1,5 ms por quadro vale só para a do acquire.
- **NAF-M-D1 (do revisor):** incorporada: a cauda sai separada para marcador real e stub, com os bytes entregues em
  cada uma. Se a cauda for trabalho de entrega necessário ou só o acordar da thread, o desenho pequeno não abre.

### 32.138 Relato: retirada da SP-T-M e VM-0-D5 entregues (codador, 2026-11-22; verificado no código e no harness, não medido em jogo)

- **Retirada.** Saíram `Tracker`, `Totals` e `SliceTicks` de `forced_wait_slice.h`, a linha `Forced fence wait slice`, o contador
  `back_consumed_ticks` (e a escrita dele em `BackLoop`), as chamadas do `puller.cpp`, os casos e os mutantes `fws-*` da
  fatia. **Decisão local:** o arquivo e o namespace `ForcedWaitSlice` ficam, porque a NAF-M usa a `Tail`, o `TailTotals`, os
  baldes e o percentil que estão neles; trocar o nome tocaria a NAF-M (o pedido proíbe). O nome é herdado da SP-T-M e um
  renome é um commit à parte, se o planejador quiser.
- **VM-0-D5.** O numerador da fração explicada fica limitado a zero: censo em queda sob total em alta imprime 0% e as duas
  variações com sinal continuam ao lado.
### 32.141 Relato: XP-1 e XP-2 entregues, experimentos desligados (codador, 2026-11-22; verificado no código e nos harnesses, não medido em jogo)

- **XP-1 (`native_acquire_fences=posted`).** No acquire não atendido, depois do dreno, a Frente não faz a espera forçada:
  posta à trás `OnGpuThreadIdle` (cria o fence da coalescência e submete) e `ReleaseFences(false)` e o canal suspende
  (`PostFenceRelease`, `puller.cpp`); no turno ocioso da suspensão posta uma vez de novo, no lugar da espera forçada de
  `idle`. No gerente de fences, `SignalFenceCoalesced` roda o release na hora só sem download pendente (`ShouldWait()` e
  `ShouldFlush()` falsos); com download pendente, ele entra nas operações não comitadas e pousa depois do
  `PopAsyncFlushes` do fence que o leva. Linha `Posted fence releases (XP-1)`. Referência: `xFritchx` `c36d853`
  (`ReleaseFencesForReadable`, sem espera) e `xLichx` `1d471c6` (`fence_manager.h`, report com fence pousa depois dele).
- **XP-2 (`acquire_answer=direct`).** Como `noted`; o que a Frente não prova ela lê direto da memória do jogo
  (`ReadWordDirect`: carga atômica relaxada, sem trava, sem dreno). Atendido: segue. Não atendido: registra um waiter em
  `AcquireAnswer::DirectWaiters` e suspende sem dreno, postando a liberação de fences como o XP-1. A escrita que pousa
  (`PublishLanded`, `PublishLandedReport`, na trás ou na thread de fences) acende o latch. Poll: latch, palavra, e só com
  a válvula de 1 ms aberta o caminho drenado de hoje. Linha `Direct acquires (XP-2)`. Referência: `xFritchx` `c36d853`
  (`Nx2SemaphoreWaiters`, `SemaphoreReadableNow`, poll de `CanResumeAcquire`).
- **Separação.** Saem separados, mas o XP-2 sozinho posta a liberação sem a ordem de pouso do XP-1: a imagem do XP-2 se
  confere com `native_acquire_fences=posted` junto (sem ele, o pouso dos downloads fica como em `idle`).
- **Lacunas decididas (viram o desenho da promoção).**
  1. Thread: `ReadWordDirect` lê na Frente, sem trava, a palavra que a trás, a thread de fences ou a CPU do jogo podem
     estar escrevendo; carga atômica relaxada de 4 bytes alinhados. Página marcada como escrita pela GPU cai no dreno.
  2. Dono: `DirectWaiters` é global da sessão, chave = o `Puller` suspenso, até 64 waiters, sob um mutex (escrita na trás e
     na thread de fences, registro e consulta na Frente); cheio, o acquire volta ao caminho drenado. Limpo a cada partida
     do split (`GpuSplit::Start`). Não há remoção na destruição do `Puller`: um canal destruído suspenso deixa a entrada até
     o próximo `Start` (o endereço é só chave).
  3. Lifetime: o release adiado do XP-1 roda na thread de fences, fora do `PublishScope`: não é publicado para o `noted`
     (`MetByPublished` não o vê); o latch do XP-2 vê.
  4. `ReleasesLandAtOnce` continua verdadeiro em `posted`: um `MetByQueued` pode passar um acquire cujo release ainda vai
     pousar depois; a ordem dos comandos na trás vale, só a CPU do jogo vê depois.
  5. Custo do teste de download pendente: dois pares de travas (buffer e texturas) por release coalescido, só em `posted`.
  6. `regs.acquire_*` não são escritos quando o XP-2 passa o acquire pela palavra lida, como no caminho `noted`.
- **Harnesses:** o stub do `query-publication-harness` não tinha os ganchos da NAF-M (a entrega 32.133 não rodou esse
  harness; corrigido em commit próprio). Os fakes do `command-list-harness` ganharam `OnGpuThreadIdle` e `GetPointer`.
- **Não feito:** o item de tempo dos harnesses (pedido à parte em `inbox/coder.md`) e o XP-3 (próxima entrega).


<!-- moved from docs/draw-path-plan.md -->

### 32.140 Lote XP: as paradas e a camada 2 viram experimentos (planejador, 2026-11-22; sobre `5c61ed2f`)

Regra nova (`AGENTS.md` 4.1): desempenho começa por experimento desligado por padrão, sem desenho nem revisão prévia.

- **1A e 1B saem de `parado`.** O desenho de 32.116 recusou o mecanismo da referência (leitura direta da palavra,
  release de fence postado) e pôs um próprio no lugar; foi o próprio que SP-B1 a SP-B4 bloquearam. Os dois voltam na
  forma da referência, como XP-1 e XP-2. SP-B1 a SP-B4 passam a valer na promoção, com a medida na mão.
- **A camada 2 (32.136) vai ao codador sem esperar o parecer:** já age só com `render_thread=on`, que é opt-in.
- **A partida da linha D5 e o NAF-M-D1 (32.137) saem da fila:** o XP-1 responde mais barato o que eles iam medir.

| | O que faz, como a referência | Política (padrão desligado) | Grandeza e previsão (hipótese) | Derruba |
| --- | --- | --- | --- | --- |
| XP-1 | O acquire não atendido deixa de parar F e E: a Frente posta `ReleaseFences()` no anel e suspende o canal (`xFritchx` `c36d853`, `engines/puller.cpp`, `ReleaseFencesForReadable`, ramo `no_wait`). Para a imagem, o release que o jogo espera só pousa depois do fence que leva os downloads comitados antes dele (`xLichx` `1d471c6`, `query_cache/query_cache.h:399-402`, `fence_manager.h:88-97`), ou na hora quando não há download de buffer pendente (`xFritchx`, `RasterizerVulkan::OneFollowerFenceClean`). O codador escolhe a que couber no nosso gerente de fences | `native_acquire_fences=posted` | fome do E: −3,5 ms na Base e −5 ms no Combo, o que `idle` já mediu com a imagem quebrada (32.116) | brilho ou folhagem mudam (roteiro de `speed-round.md` V1.5); menos de 1,5 ms na Base |
| XP-2 | O acquire que a Frente não prova suspende o canal sem dreno. A Frente lê a palavra direto da memória do jogo, sem trava (valor velho só atrasa a retomada em uma volta), com latch aceso na escrita da trás e válvula de 1 ms (`xFritchx`, `engines/puller.cpp` 2540 a 2600; `nx2.h`, `Nx2SemaphoreWaiters::OnWrite`; `gpu_thread.cpp:92`) | `acquire_answer=direct` | fome do E: −1 a −2 ms na Base; no Combo cada dreno evitado também deixa de esperar o R (~3 ms) | canal preso; imagem errada |
| XP-3 | C2-1 a C2-5 de 32.136, na ordem de lá, um commit cada | `render_thread=on` (já opt-in) | maior estágio: E do Combo de ~22 para ~17 ms | o E do Combo não cai 3 ms |

- **Medida.** As peças só rendem juntas (Etapa 0: no Combo, tirar só as listas piorou), então medem-se juntas primeiro
  e separadas depois: 60 s parado na sacada, sem stats, Base e Combo de hoje (36,1 e 39,5 ms) contra os mesmos com as
  políticas novas. Previsto para o conjunto: Combo em 27 a 31 ms (32 a 37 FPS).
- **O que fica para depois deste lote:** as listas sem leitura de volta (1C de 32.116, cerca de 2 ms) e o que a fome
  do E ainda mostrar. O piso é a Frente, 18,6 ms (32.119 §1).
- **Promoção** de cada política: com ganho e imagem certa, desenho curto do que ficou, testes, revisão do diff e A/B.
  Sem ganho, o código sai no commit seguinte e a linha vai a `plan.md` 5.

### 32.143 Leitura: Base com XP-1 e XP-2 travou aos 26 s (planejador, 2026-11-22; `3dd39272`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Verificado no log (uma partida, sem stats).** `[Policy]` confirma `native_acquire_fences=posted` e
  `acquire_answer=direct`, `render_thread=off`. A imagem 512 sai aos 23,2 s; a sessão fecha com 707 imagens; a última
  linha do jogo é de 25,98 s e a seguinte é o `ForceStop` aos 104,1 s. 8.192 retomadas de canal até 24,6 s, sem erro
  nem alarme. O jogo parou logo depois do vídeo de abertura, em silêncio.
- **Hipótese (não confirmada).** Com `posted`, o release com download pendente fica em `uncommitted_operations` à
  espera de um fence; a Frente pede esse fence uma vez por suspensão (32.141). Se o fence não nasce, o release não
  pousa, o latch de `direct` não acende e o canal fica suspenso para sempre.
- **Falta saber qual dos dois trava:** uma partida só com `posted` e uma só com `direct`.
- **Regra violada pelo experimento:** nada falha em silêncio (`AGENTS.md` 5.1). Canal suspenso por mais de 2 s tem de
  virar erro no log, com o canal, a palavra e o que está pendente, em qualquer nível de stats.
- **C2-5 (32.142):** `parado`; a razão do codador vale (pede retrato do estado do compute e ordem do cache de buffers).
  Retoma se, depois da medida do XP-3, o dispatch for o maior resto do E.

### 32.144 Relato: o travamento do XP-1 e o alarme de 2 s (codador, 2026-11-22; causa verificada no código, não medida em jogo)

- **Causa (verificado no código).** Com `native_acquire_fences=posted`, o release de um report final na criação
  (`is_synced`, `QueryCacheBase::CounterReportAt`) ia a `FenceManager::SignalFenceCoalesced`, que o adiava para depois de um
  fence quando havia download pendente (32.141). Logo depois da chamada o produtor faz `streamer->Free(new_query_id)`: a
  operação adiada lia `query_base->value` de um slot liberado, que outro report reaproveita. A palavra recebia outro
  valor, o latch do `direct` não acendia e o canal ficava suspenso para sempre. Era um defeito do XP-1, com ou sem XP-2.
- **Correção.** O query cache pergunta antes (`RasterizerInterface::PostedReleaseMustWait`) e, com download pendente, toma
  o caminho adiado que já existe (`SignalFenceCoalescedDeferred`, a query fica registrada até a operação rodar). O
  `SignalFenceCoalesced` só adia o que não tem slot (o release de QMD com soma, uma closure). E a hipótese de 32.143
  também foi atendida: em `posted`, a Frente pede o fence a cada turno ocioso e a cada checagem drenada que acha
  release esperando fence (`DeferredReleasePending`), não uma vez por suspensão.
- **Alarme.** Em todo modo e sem estatísticas: canal suspenso num acquire nativo por mais de 2 s escreve
  `[AcquireAlarm]`, uma vez por suspensão, com canal, palavra lida (depois de um dreno, só nesse caminho de erro) e a
  última vista, operação e valor esperado, os dois modos, release adiado pendente, o estado do gerente de fences e o
  latch (`none`, `armed`, `lit`). Custo no caminho comum: um relógio por checagem de canal suspenso.
- **Não provado em jogo:** que não haja outra causa. A partida seguinte com `posted,direct` diz: sem travar, ou com o
  alarme apontando o que falta.

### 32.147 Relato: XP-1 e XP-2 retirados; XP-4, os dois contadores de teto (codador, 2026-11-23; verificado no código e nos harnesses, não medido em jogo)

- **Retirada.** Saíram `native_acquire_fences=posted` (XP-1, com a correção `57854473`) e `acquire_answer=direct` (XP-2):
  código, modos das políticas, linhas `Posted fence releases` e `Direct acquires`, `env-switches.md`. O nome dos modos agora
  é recusado como desconhecido. Fica o `[AcquireAlarm]` (32.144), sem o release adiado e o latch, que só existiam nos dois.
- **Teto A, draws repetidos** (`RasterizerVulkan::NoteRepeatDraw`; em `PrepareDraw` e, com `render_thread=on`, em
  `TryPostDraw`). Assinatura em três partes: pipeline (`GraphicsPipeline::PipelineHash`); texturas (os endereços dos pools de
  TIC e TSC e o conteúdo da captura de handles, `HandleCapture::ContentHash`, a mesma que o R lê; sem render thread, uma
  captura feita só para isto); buffers (ligações de cbuf, slots de storage lidos da memória por
  `GraphicsPipeline::StorageBindingsHash`, fluxos de vértice com limite e passo, e o índice com formato, primeiro e
  contagem). "Repetido" é estar no conjunto do quadro anterior que teve draws; o quadro é um `TickFrame` do rasterizador.
- **Teto B, command lists repetidas** (`DmaPusher::ProcessCommands`, uma vez por lista ao começar; a retomada depois de um
  acquire não conta de novo): hash das palavras, palavras por quadro, fração das palavras em listas cujo hash estava no
  quadro anterior, e fração das palavras de dados enviadas a métodos de macro (0xE00 em diante, por `ScanList`).
- **Linha** `Repeat ceiling (XP-4)`, grupo `work`, nível `medium`, com a interferência declarada. Desligado: um teste de
  "ligado" por draw e por lista.
- **Lacunas decididas.** (1) O nível de 70% de 32.145 se lê na linha; nada decide sozinho. (2) A assinatura de buffers não vê
  o conteúdo dos buffers, só as ligações: draw "repetido" pode ter dados novos no mesmo endereço. (3) Sem render thread,
  a captura de handles feita para a estatística toma a trava do cache de buffers por draw. (4) As listas com palavras
  escritas pela GPU entram pelo mesmo `ProcessCommands`, com as palavras compostas.
- **Testes:** `repeat_ceiling.cpp` (três casos, `clear-cover-harness`) e oito mutantes `rc-*`, mortos.

### 32.150 SL-3 entregue por subagente e junto no `dev`: `acquire_equal=latched` (planejador, 2026-11-23; `6db94afb`; relato, não medido em jogo)

- **O quê** (`critical-path-study.md` 8.6, SL-3; padrão `drain`, desligado). Rechecagem de canal suspenso em igualdade:
  retoma pelo latch aceso pela escrita que pousa (`FrontWake::SuspendedWords`, `TakeLit`), espera sem dreno, e só drena
  quando a válvula de 1 ms abre. Acquire novo de igualdade com o alvo já publicado: segue sem dreno se não há nota na
  fila, a página não é escrita pela GPU e a palavra lida da memória do jogo (sem trava; valor velho só manda ao dreno)
  também é o alvo. Linha `Acquire equal (SL-3)`.
- **Conferido pelo planejador:** o commit, os arquivos tocados e a entrada da política com padrão `drain`. O resto é
  relato do subagente: `msvc-check` 0 achados; `frame-stats-harness` 493 casos nos três builds; `policy-harness` e
  `command-list-harness` passam; 7 casos novos, sem mutação.
- **Lacunas decididas pelo codador:** `latched` liga sozinho as notas e a publicação mesmo com `acquire_answer=drain`;
  escrita que pousa entre o dreno da suspensão e o registro não acende (a válvula acha); pouso sem escopo de publicação
  faz a Frente esperar o anel inteiro; no turno ocioso a igualdade espera a válvula; `puller.cpp` e `gpu_thread.cpp` não
  compilam na nuvem (o primeiro build no Windows é a primeira compilação real).

### 32.151 Limpeza entregue por subagente e junta no `dev`: contadores do XP-4 fora, harnesses em paralelo, `RingPublish` estável (planejador, 2026-11-23; `50614682` a `20ea4e82`; relato)

- **XP-4 retirado** (`50614682`): `repeat_ceiling.h`, o teste, a linha `Repeat ceiling`, os sítios de chamada e os mutantes
  `rc-*`. Conferido pelo planejador: os arquivos sumiram e a junção não conflitou com o SL-3.
- **Harnesses** (relato; mesmas contagens antes e depois): `policy-harness` 89 → 64 s, `clear-cover-harness` 38 → 17 s,
  `cq-harness` 80 → 49 s; variáveis `POLICY_JOBS`, `CLEAR_COVER_JOBS`, `CQ_JOBS`.
- **`RingPublish model`** (`20ea4e82`): a Frente tirava a primeira decisão antes de a trás ficar ociosa; o teste agora
  espera esse estado antes de começar. Relato: 15 falhas em 30 antes, 0 em 40 depois (ASan e TSan); a mutação derruba.
- **Achado, preexistente:** `back-stats-harness` falha 1 de 38 casos em `dae6b1af`: a tabela de linhas do relatório em
  `tools/back-stats-harness/cases.cpp` não tem as linhas do SL-1 e do SL-2. Pedido a um subagente.
- **Armadilha:** dois codadores em paralelo dividem `/tmp/frame-stats-harness`; cada um usa `FRAME_STATS_OUT` próprio.


<!-- moved from docs/draw-path-plan.md -->

### 32.131 SP-T retirado: leitura da partida `181128` e do parecer 32.130 (planejador, 2026-11-22; sobre `558694d8`)

- **Medido (`181128`, `2a7dfb7b`, Base parada, janela 55 a 75 s, 27,1 FPS; `logs/2026-11-22-fatia-censo-2a7dfb7/`).**
  130 esperas forçadas por segundo, 1,08 ms cada: **139 ms/s, 5,1 ms por quadro**. A próxima leitura de palavra vem
  10 µs depois (p95 16 µs) e o E consome 0,15 ms/s nesse intervalo: fatia de 1,3 ms/s, 0,05 ms por quadro.
- **O que a medida vale.** Esses 10 µs são o poll da mesma submissão, que o desenho pularia (32.130 SP-T-D3): o número
  sozinho não é teto do desenho. Quem fecha a questão é o próprio 32.130: a chamada adiada de fim de lista, enviada
  quando o `Step` para no acquire, já é portão, e só a escrita escalar que entra no `method_sink` passa antes da
  entrega. O E não recebe draw, dispatch nem consumo do sink com o marcador aberto.
- **Decisão: SP-T `retirado`.** SP-T-B1 de 32.130 procede e não ganha delta: com as guardas que a segurança exige, o
  passo não alimenta o E, e é o E com fome o que ele atacava. O que o retomaria: uma prova por efeito que libere draw
  ou dispatch antes da entrega, que é o desenho parado de 1A (32.117).
- **O que fica de útil.** A espera forçada custa 5,1 ms por quadro, mais do que os 3,5 ms do teste com `idle`. A linha
  `Forced fence wait slice` fica como contador dessa espera.
- **Próxima medida, NAF-M (sem mudar comportamento; classe localizada).** Em cada espera forçada, na thread de fences:
  quanto tempo passa entre a conclusão do último fence que já estava na fila antes do marcador e a conclusão do
  marcador, e se o fence do marcador era real ou stub. É a parte da espera que existe só porque o marcador fecha um
  lote novo no fim da fila. Se ela for 1,5 ms por quadro ou mais, cabe um desenho pequeno: esperar só o que já estava
  comitado, com a Frente bloqueada como hoje (sem concorrência nova), e conferir a imagem. Abaixo disso, a espera
  forçada só cai com 1A.

### 32.139 Leitura da NAF-M em `185338`: a espera forçada é toda de fences já na fila (planejador, 2026-11-22; `4abf9cdd`)

- **Medido (Base parada, 48 a 68 s, 26,7 FPS; linha de antes do delta NAF-M-D1).** 123 a 128 esperas/s de 0,99 ms:
  **fences à frente 0,97 ms; cauda depois deles 1 µs (p95 4 µs)**; emissão 8 µs; despertar 9 µs. O marcador é stub em
  100% das esperas: no acquire não atendido não há nada por comitar.
- **Leitura.** A hipótese de 32.131 cai: a espera não existe por causa de um lote novo no fim da fila. Ela é a GPU
  terminando fences reais que já estavam enfileirados. "Esperar só o que já estava comitado" é o que já acontece; o
  desenho pequeno não abre. Os defeitos do diff (32.135) não mudam essa leitura: a cauda é mil vezes menor que a espera.
- **O que sobra para os 5 ms por quadro.** Saber o que esses fences à frente entregam em cada espera. Se uma parte
  das esperas não entrega buffer nem textura (só queries), cabe a regra da referência: não esperar o host quando não
  há download pendente (`OneFollowerFenceClean`). A linha `Acquire fence waits (D5)` já conta isso no nível `full` do
  grupo `split`: **uma partida parada, sem código**, com `EDEN_BACK_THREAD_STATS=2,split`.
- **NAF-M-D1** continua no lote do codador só para a linha ficar correta; não decide mais nada.

### 32.142 Relato: XP-3 C2-1 a C2-4 entregues, C2-5 não (codador, 2026-11-22; verificado no código e nos harnesses, não medido em jogo)

Tudo age só com `render_thread=on` (opt-in); com a política no padrão o caminho é o de antes. Contadores: linha
`Render thread packets (XP-3)` (split, `medium`). Um commit por item.

- **C2-1.** A metade do E de um draw postado entra direto em `ConfigureSplitImpl` sem a checagem de VPRS (que a metade
  do R do mesmo draw faz) e sem preparar o que só o lado de textura lê (`views`, `samplers`, memo de samplers).
- **C2-2.** O pacote leva `shader_stages` inteiro só num seed (primeiro pacote a uma visão, `delta.seed`); nos outros,
  só as ligações de cbuf que mudaram desde o último pacote à mesma visão, comparando com uma sombra no E
  (`RenderViewState::FillStages`), seja quem for que escreveu (funil de bind, troca de canal, macro HLE). O `raised`
  continua (não tirei).
- **C2-3.** As palavras de handle capturadas ficam na ordem em que o E leu (ordem dos descritores): o E não ordena mais; o
  R lê a próxima palavra do fluxo e só ordena uma cópia, uma vez por draw, quando uma leitura sai da ordem (contado).
  Os blocos e registros continuam por chave.
- **C2-4.** Upload inline sobre páginas todas quietas (nenhum cache tem nada nelas, sem remoção de shader pendente, sem a
  comparação das estatísticas) é escrito pelo E sem alcançar o R; o resto alcança como antes.
- **C2-5, não feito.** Postar o dispatch pede um retrato do estado do compute (QMD, registradores, cbufs) e a ordem do
  cache de buffers entre E e R (o E segue gravando uploads de draws depois do dispatch, que o R rodaria depois). Não é
  um mecanismo que dê para portar sem desenho: improvisado, a imagem errada viria do experimento, não da ideia.
  Emprestar (o E parado enquanto o R roda o dispatch) não ganha nada sobre o alcance de hoje. Fica para decisão.
- **Lacunas decididas.**
  1. C2-2: a sombra supõe que cada atualização preenchida é aplicada uma vez e em ordem (verificado nos quatro pares
     `Fill`/`ApplyViewUpdate` de hoje; `WaitForIdle` e `CarriedOnly` não preenchem). Um `Fill` sem aplicação deixaria o R
     com uma ligação velha.
  2. C2-3: a leitura pelo cursor devolve a entrada da posição; uma palavra lida duas vezes pelo E com valores diferentes
     dentro do mesmo draw dá a segunda (antes, a primeira).
  3. C2-4: os bits quietos são lidos antes da escrita; um cache que se arme na mesma página pelo R entre a leitura e a
     escrita veria as palavras novas. `EDEN_INLINE_DEFER` ligado mantém o caminho de antes.
  4. Os contadores do C2-5 (dispatches postados e no E) estão na linha e ficam em zero.

### 32.145 Leitura da rodada do lote XP: `direct` retirado, camada 2 fica, `posted` sem medida própria (planejador, 2026-11-23; `fa696baa`)

Ocarina, sacada, parado, sem stats, uma partida por braço; números lidos do overlay nas capturas do usuário (média do
frametime), não de CSV. Ruído entre dias no mesmo perfil: ~1 ms (Combo 39,5 e 40,7 ms).

| Perfil | Build | Quadro | Imagem |
| --- | --- | ---: | --- |
| Base (`pin`, `keep`) | `3dd39272` | 35,3 ms | certa |
| Combo | `3dd39272` | 40,7 ms | certa |
| Combo, com XP-3 (C2-1 a C2-4) | `fa696baa` | 38,2 ms | certa |
| Base + `acquire_answer=direct` | `fa696baa` | 50,2 ms | folhas, galhos e sombras somem ao girar a câmera |
| Combo + `direct` | `fa696baa` | 51,6 ms | idem |
| Combo + `direct` + `native_acquire_fences=posted` | `fa696baa` | 65,8 ms | idem |

- **XP-2 `acquire_answer=direct`: `retirado`.** Sozinho custa ~15 ms na Base e quebra a imagem. O código sai; o alarme
  de 2 s (32.144) fica. Previsto −1 a −2 ms; medido +15 ms.
- **XP-3 (C2-1 a C2-4): fica, com ganho de 1,3 a 2,5 ms** (previsto ~5 ms no E; o quadro do Combo segue acima da Base).
  Imagem certa. Promoção só se o Combo virar o caminho mais rápido; até lá segue atrás de `render_thread=on`.
- **XP-1 `native_acquire_fences=posted`: sem medida própria.** Só rodou junto com `direct`, onde soma 14 ms. Uma
  partida da Base só com `posted` decide; sem ganho, sai.
- **Retirado:** a previsão do conjunto (Combo em 27 a 31 ms) e a premissa de 32.140 de que a forma da referência cabia
  numa política: no `xFritchx` o pouso dos reports vai à thread de render como operação própria, com as contagens de
  oclusão sincronizadas em buffers (`vk_rasterizer.cpp`, ramo `OneF::PostFenceOn`), não é só deixar de esperar.
  Retirada também a hipótese, dita ao usuário, de que a camada 2 quebrava a imagem.
- **Próximo:** parar de mexer na sincronização e medir o teto de duas ideias que tiram trabalho (32.145 XP-4, no
  pedido do codador): draws cujo estado resolvido repete o do quadro anterior, e palavras de command list repetidas.

### 32.146 Leitura: `posted` sozinho trava; XP-1 retirado (planejador, 2026-11-23; `fa696baa`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Verificado em dois logs (Base, `posted`, `acquire_answer=noted`, sem stats; o usuário relata três travamentos).** O
  jogo para antes de chegar à cena: 130 e 354 imagens na sessão, silêncio de 18,5 e 22,6 s até o `ForceStop`. O alarme
  de 32.144 disparou 4 e 5 vezes: canais 2, 3 e 5 esperam `== 0x81` (e `== 0x161`) com a palavra uma unidade abaixo;
  o gerente de fences está vazio em tudo (nada em voo, nada por comitar, nenhum release adiado), latch `none`.
- **Leitura.** O release que esses canais esperam não está em fila nenhuma: ou se perdeu no caminho adiado, ou quem
  o emite é o jogo, parado à espera de outra coisa. Não é a causa de 32.144 (slot liberado), que foi corrigida.
- **Decisão: XP-1 `native_acquire_fences=posted` `retirado`; o código sai.** Não chegou a ter medida de quadro; o teto
  conhecido é o de `idle` (3,5 ms na Base, 32.116); duas correções seguidas não o fizeram chegar ao jogo; e a premissa
  caiu em 32.145. O que derrubaria a retirada: o mecanismo inteiro da referência (pouso dos reports na thread de
  render), que é item de desenho próprio, não uma política.
- **Fica:** o alarme `[AcquireAlarm]`, que deu a causa em uma partida.

### 32.148 Leitura do XP-4 e do par do `keep`: os dois tetos caem (planejador, 2026-11-23; `20167ffd`, `docs/logs/2026-11-22-xp-3dd3927/`)

- **Medido (`220805`, Base `pin` e `keep`, stats `medium`, parado, 19 janelas; a linha é estável em todas).** Draws:
  2.690 por quadro, **0,0%** com a assinatura inteira no quadro anterior; por parte: pipeline 98,0%, texturas 53,7%,
  **buffers 0,0%**. Command lists: 8.700 listas e 270 mil palavras por quadro; **33,7%** das palavras em listas
  repetidas; 48,2% das palavras são chamadas de macro. A partida não mede quadro: com os contadores ligados deu 52,6 ms.
- **Decisão: as duas ideias de reaproveitamento caem** (o critério de 32.145 era 70%). O draw nunca se repete porque
  as ligações de buffer mudam todo quadro (endereços); o pipeline repete, mas já vem do cache. A lista repetida cobre
  um terço das palavras. Retirado do `backlog.md`; fica a gravação Vulkan em paralelo.
- **Os contadores saem do código** (`AGENTS.md` 5.7): estão no nível `medium` do grupo `work` e custam ~12 ms por
  quadro com stats, o que estraga qualquer partida com stats daqui em diante. Pedido ao codador.
- **Par do `keep`, sem stats, overlay, uma partida cada:** Base `pin` com `keep` 37,2 ms; sem `keep` 36,9 ms. **Sem
  ganho demonstrado** (a diferença é menor que o ruído de ~1 ms). O +2,5 ms de `220158` era custo da estatística com
  `keep` ligado. `keep` sai dos perfis de medida; a retirada do código vai ao `backlog.md`, e o que a derrubaria é um
  par no Combo.
- **Observação aberta:** a Base sem stats deu 36,9 a 37,2 ms em `20167ffd` contra 35,3 ms em `3dd39272` (mesma noite,
  uma partida cada, overlay ainda assentando). Pode ser ruído ou custo no caminho comum das entregas do XP-3; confere-se
  na próxima rodada, que já mede a Base de controle.

### 32.149 Relato: SL-1 e SL-2 entregues, experimentos desligados (codador, 2026-11-23; verificado no código e nos harnesses, não medido em jogo)

- **SL-1, `front_wake=event`** (`video_core/front_wake.h`; laço da Frente em `gpu_thread.cpp`). Com canal suspenso e fila
  vazia a Frente espera um evento. Acordam-na `ThreadManager::PushCommand` e a escrita que pousa numa palavra esperada com
  valor que atende (`FrontWake::OnLanded`, chamado em `PublishLanded` e `PublishLandedReport`, na trás ou na thread de
  fences). A palavra esperada é registrada na suspensão (`Puller::BeginSuspension`) e sai na retomada. Por 500 us depois do
  último progresso (canal retomado ou comando tirado da fila) a Frente olha de novo a cada 20 us (a escrita da CPU do jogo
  não avisa); depois dorme 500 us de cada vez. Linha `Front wake (SL-1)`.
- **SL-2, `release_landing=fenced`.** (a) Report marcado como fence (`QueryCacheBase::CounterReportAt`) e release de QMD
  com soma (`kepler_compute.cpp`) vão atrás de um fence próprio (`RasterizerInterface::SignalFenceBehind`, que é
  `SignalFence(func, true)`), registrados até pousar; pousam na thread de fences depois do `PopAsyncFlushes` desse fence.
  (b) O acquire não atendido, no acquire e no turno ocioso, troca a espera forçada por `ReleaseFences(false)` e suspende.
  (c) O pouso publica a palavra com o produtor e a posição que a trás teria usado (o `PublishScope` da entrada, levado na
  operação) e acende o latch do SL-1. (d) Com isso o publicado só vale depois do pouso; a nota na fila segue respondendo
  (`MetByQueued`) como já fazia. Linha `Release landing (SL-2)`.
- **Item 3.** Report adiado descartado por `QueryPublication::FinishReport` (`Invalidated`, `Suppressed`) conta em qualquer
  modo e loga `[ReleaseLanding]` quando um canal suspenso espera aquela palavra (precisa do registro do SL-1).
- **Lacunas decididas.**
  1. Thread: a tabela `PublishedWords` passa a ter dois escritores (a trás e, com `fenced`, a thread de fences). Cada valor é
     atômico, mas o par valor e meta (posição, produtor) pode misturar duas escritas; e um pouso atrasado pode sobrescrever
     um valor mais novo que a trás publicou na mesma palavra.
  2. Thread: o escopo de publicação (`AcquireAnswer::publishing`, `thread_local`) é posto e restaurado na thread de fences em
     volta da operação.
  3. Custo: um fence (e o submit que ele pede) por release marcado; o pedido é o mecanismo da referência.
  4. A sondagem de 20 us gira com `yield`, não com espera de hardware nem leitura das palavras: cada volta chama o
     `ResumePending` inteiro (que drena conforme o `acquire_answer`).
  5. `SuspendedWords` guarda até 64 canais; cheia, o canal não acorda a Frente pelo latch (a sondagem ainda o acha). A
     operação de máscara nunca acende o latch.
  6. As duas políticas são independentes no código; o SL-2 sem o SL-1 deixa a Frente no sono de 1 ms (8.5 diz por que só
     valem juntas).
- **Medida:** Base e Combo, com `front_wake=event,release_landing=fenced` e sem. Derruba (8.6): brilho ou vegetação
  diferentes, ganho abaixo de 2,5 ms na Base, canal preso (o `[AcquireAlarm]` diz).

### 32.152 SL-4 e a tabela de palavras publicadas, entregues por subagentes e juntos no `dev` (planejador, 2026-11-23; `e4df0841`, `04182582`, `77f6a649`; relato, não medido em jogo)

- **SL-4, `front_release_notes=all`** (padrão `inline`; `critical-path-study.md` 8.6). Parte A: a Frente anota ao enviar o
  report 3D (`Maxwell3D::FrontNoteReport`) e o semáforo da cópia (`DmaPusher::NoteCopyWrites`). Parte B: a Frente roda o
  escalonador de QMD numa tabela própria (`video_core/front_qmd.h`, `FrontQmdView`; `NativeQmdScheduler` ganhou
  `BeginAttempt`, `Commit`, `Rollback`) e anota o release dos QMDs por sinal; a trás confere cada previsão e conta
  `mispredicted`. Linha `Front release notes (SL-4)`.
- **Difere da referência (decisão do codador):** sinal em espera não é valorado depois (perde a tabela até a retomada);
  QMD remendado por upload na fila não é lido; uma tabela por engine de compute; a soma segue a nossa regra de base, sem
  ler a palavra na memória.
- **Tabela `PublishedWords` com dois escritores** (`77f6a649`; lacuna 1 de 32.149): cada slot virou um seqlock; se a outra
  thread publica um valor diferente na mesma palavra, o slot fica inválido e a Frente drena, até quem escreveu por
  último publicar de novo. Custo no caminho padrão: uma troca atômica a mais por publicação, não medido.
- **Junção (planejador):** `acquire_equal` ficou no índice 40 e `front_release_notes` no 41 do registro; a tabela do
  `back-stats-harness` ganhou a linha nova. Na árvore junta: `policy-harness` e `back-stats-harness` (38 casos) passam;
  `frame-stats-harness` 506 casos em `o2` e `tsan`; `msvc-check` contra `dae6b1af`, ver `validation-log.md`.
- **Achado, preexistente:** `render_thread.cpp:1042` (`WaitForAllPosted`) falha 2 em 7 no build ASan, em código que a
  noite não tocou. **Resolvido em `ff388cae`:** era o teste (a Frente chegava à espera depois de o R já ter retirado o
  pacote); o canal não tem defeito. 0 falhas em 250 no ASan e no TSan (relato).
- **Na partida:** `acquire_answer=verify` com as políticas novas tem de dar zero erros, e `mispredicted` zero.


<!-- moved from docs/draw-path-plan.md -->

### 32.116 SP: pipeline sem parada global — rascunho de desenho (sessão de revisão "Vetor", 2026-11-22; sobre `976d487b`)

Rascunho para a rodada única de revisão; o planejador fecha. Classe **contrato**. A evidência e as discordâncias com as
leituras anteriores estão em `PlanoCompartilhado.md`, seção "Vetor"; aqui fica só o que o desenho precisa.

**Problema (medido, uma partida por braço).** Na Base o quadro é o trabalho do E mais a fome do E: 24 a 27 ms mais 9 a
12 ms num quadro de ~36,5 ms (perfil `095547`). A fome não se moveu em três marcos (8,9 → 10,9 → 8,2 ms por quadro com
stats em `970b780`, `824fb44`, `99a68c0`), embora os drenos tenham caído dez vezes. No Combo, ~17 ms do quadro de 39,5
ms são estágios que não se sobrepõem, e o maior estágio é o E com ~22,3 ms (perfil `100521`). O Fritchii v6.2 roda F
16,2 / E 16,7 / R 16,6 ms ao mesmo tempo, num quadro de 18,7 ms.

**Duas grandezas de saída, por build:** **fome do E** (ms por quadro em que o E não tem o que fazer ou espera a GPU) e
**maior estágio** (ms de trabalho por quadro do estágio mais carregado). Conta: trabalho do estágio = uso da thread no
perfil sem stats × quadro × (1 − parcela de giro), com giro em `GpuSplit::WaitForPosition` e `WaitListCutSlow` (F),
`BackLoopImpl` próprio e `Channel<64>::Park` (E, limite superior) e `Channel<64>::Loop` próprio (R). Com stats, a fome é
a linha `Back thread: idle`. Proposta mecânica ao planejador: o `tools/perf-report --summary` imprimir as duas.

**Regras (o que o desenho fechado tem de manter):**

1. **Uma espera nomeia o que precisa:** uma posição do anel do E, um tíquete de entrega ou um tick de cópia. No caminho
   do acquire deixam de existir o `GpuSplit::Drain` total (que hoje também espera o R, `RenderThread::WaitForRenderAtDrain`)
   e o `WaitPendingFences(true)`.
2. **Quem responde o acquire é quem executa os releases:** o E, na ordem do anel. A Frente só segue sem perguntar quando
   prova (nota de release na fila que satisfaz; `gequal` já publicado), como hoje.
3. **Um release não fica visível à CPU do jogo antes dos downloads gravados antes dele.**
4. **A Frente não lê palavra que a GPU ainda vai produzir:** a trás consome a referência, ou o canal suspende até o tick.
5. Nada por jogo. Cada relaxamento é política com contador, modo no log e exato selecionável (`AGENTS.md` 4).

#### Etapa 0 — rodada sem código (build `99a68c0`)

Ocarina, save da sacada, 60 s parado, fechar pelo menu (`measurement.md` 1). **Os controles são as partidas já
arquivadas do mesmo build** (usuário, 2026-11-22: não se repete o que já existe): Base `095412` (37,6 ms) e Combo
`095246` (41,9 ms). Cada partida nova usa o perfil exato do seu controle mais uma variável. Como controle e teto são de
dias diferentes, diferença abaixo de ~1,5 ms por quadro não decide. O texto da coluna "Perfil" é o que se cola no
`Custom:` do `vibeden.ps1`.

| # | Partida | Perfil | Decide |
| --- | --- | --- | --- |
| 1 | Base sem listas (a folhagem some: só teto) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,gpu_written_lists=off` | teto do item 1C; abaixo de 1,5 ms por quadro contra `095412`, 1C vai para o fim |
| 2 | Combo sem listas | `EDEN_BACK_THREAD_STATS=2;EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,uniform_stream_reuse=keep-verify,gpu_written_lists=off` | teto do item 1C no Combo, contra `095246` |
| 3 | Base sem gravar draws (imagem errada de propósito) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,diag_skip=draws` | quanto do trabalho do E é gravar draw; dimensiona a camada 2 |
| 4 | Base sem draws nem dispatches | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin,diag_skip=draws-dispatches` | piso do E sem draw e sem compute |
| 5 | Opcional: Base numa thread só | `EDEN_GPU_SPLIT=0;EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin` | o modelo prevê 41 a 45 ms com stats; até 38 ms quer dizer que a divisão F/E não rende nada hoje e o teto da camada 1 é maior do que o estimado |
| 6 | Opcional: Base andando (um trajeto fixo de ~60 s) | `EDEN_BACK_THREAD_STATS=2;EDEN_TEXTURE_TABLE_STATS=1;EDEN_POLICY=gpu_thread_placement=pin` | a fome do E e o quadro fora da sacada parada |

O `diag_skip` zera as queries e o jogo corta ~1/3 dos draws (`env-switches.md`): as partidas 3 e 4 são teto, não
previsão. Já medido e reaproveitado: `native_acquire_fences=idle` rende 3,5 ms na Base e ~5 ms no Combo, com a imagem
errada (`PlanoCompartilhado.md`, Auditor Extra 4): é o teto do item 1A.

#### Camada 1 — ninguém para o mundo (saída: fome do E até 2 ms por quadro)

**1A. Entrega ordenada (política nova `release_delivery=ordered|ordered-buffers|at-once`; padrão `at-once` até a medida).**

- **Problema (verificado).** Com fences não atrasados, `FenceManager::SignalFenceCoalesced` roda o release na hora
  (`fence_manager.h:100-115`), antes de a GPU do host executar o trabalho que ele sucede e antes de os downloads gravados
  antes pousarem. Quem entrega esses downloads a tempo, neste jogo, é a espera forçada do acquire não atendido
  (`ForceFencesForAcquire`, `puller.cpp:261-278`): 189 vezes/s, 130 ms/s com F e E parados (`095412`), e 0 acquires
  satisfeitos por ela. Fence sem download já é stub; a espera custa porque o fence da cauda é quase sempre real
  (`ShouldFlush()` inclui o cache de queries).
- **Referência.** No Lichii o release marcado como fence nunca roda na hora: entra na fila do fence e roda depois do
  `PopAsyncFlushes` dele (`xLichx` `1d471c6`, `query_cache/query_cache.h:399-402`, `fence_manager.h:88-97`; o comentário
  de lá diz que, rodando na hora, o Ocarina lê um report errado). Não seguimos igual em dois pontos: lá todo release
  marcado espera o seu fence, aqui só quando há entrega pendente antes dele; e lá o acquire espera o pouso, aqui o
  fluxo do canal segue pela ordem da trás e só a CPU do jogo espera o pouso (regra 4 cobre o resto).
- **Mecanismo.**
  1. O gerente de fences mantém `deliveries_pending`: downloads de buffer e de textura e resultados de query já
     comitados num fence da fila e ainda não entregues, mais os ainda não comitados. É o que a espera forçada cobre
     hoje. O modo `ordered-buffers` deixa as queries de fora (experimento: mais barato, pode ler report velho).
  2. Release visível ao jogo com `deliveries_pending == 0`: roda na hora, como hoje.
  3. Com entrega pendente: a escrita na memória do jogo entra em `uncommitted_operations` pelo caminho que já existe
     (`SignalFenceCoalescedDeferred`) e pousa depois do `PopAsyncFlushes` do fence que a leva. Nenhum submit a mais por
     release.
  4. A publicação para o canal (`PublishedWords::Publish`) e o teste de latch (1B) continuam **na execução**, na thread
     de trás, que segue sendo o único escritor: a ordem dos comandos na trás já garante o fluxo do canal; o pouso
     adiado só atrasa o que a CPU do jogo vê. A sonda do E (1B) usa o valor executado da palavra enquanto o pouso está
     pendente.
  5. Canal suspenso numa palavra com pouso pendente: a Frente pede o fence (entrada no anel, sem esperar), para a
     latência não depender do temporizador de 4 ms da coalescência.
  6. Com `ordered`, o acquire não força: `native_acquire_fences` fica sem efeito e o log diz isso.
- **Não muda:** os modos de fence atrasado (High, Balanced, Accurate); `native_acquire_fences=force|quiet|idle` com
  `release_delivery=at-once`; a ordem das operações dentro de um fence.
- **Contadores:** releases na hora e adiados por segundo; latência do pouso (média e máxima); esperas forçadas no
  acquire (0 em `ordered`).
- **Testes:** casos no `query-publication-harness` e no harness do gerente de fences (os de QC-1): release com download
  comitado antes pousa depois dele; sem entrega pendente roda na hora; a mutação "roda na hora sempre" derruba o
  primeiro. `policy-harness` para os modos.
- **A fechar no desenho fechado:** a lista de quem hoje depende da espera forçada sem dizer. Conhecidos: a leitura de
  report pela macro `0x142` na trás (política `macro_query_reads`), as listas escritas pela GPU (corte) e as leituras
  da CPU do jogo (flush reativo). Cada um precisa da sua espera nomeada (regra 1) antes de a forçada sair.
- **Previsto:** Base −2,0 a −3,5 ms por quadro; Combo −3 a −5 ms. **Derruba:** o brilho ou a folhagem do Ocarina
  mudarem em `ordered` (roteiro do `speed-round.md` V1.5), ou menos de 1,5 ms na Base.
- **Risco declarado:** a CPU do jogo passa a ver o release adiado só no pouso. Se a latência média do pouso vezes os
  adiados por quadro passar de ~2 ms, quem limita vira o jogo esperando e o ganho some; os dois contadores dizem isso
  na primeira partida.

**1B. Acquire respondido pelo E, com latch (política `acquire_answer` ganha `ordered`; `noted`, `drain` e `verify` ficam).**

- **Problema (verificado e medido).** O que a Frente não prova, drena: 1.970 acquires novos/s e 1.215 polls/s em
  `095412`, e 91% dos novos estão prontos logo depois do dreno, porque o release já estava na fila do E.
  `met by a queued release` é 0/s: a Frente só anota release do puller e de QMD inline sem dependência; os que o jogo
  espera saem do escalonador de QMD, na trás. O poll de `AcquireEqual` drena sempre (`acquire_answer.h`, `OnPoll`),
  por causa do contador que passa de N a N+1 (`Lote1-B1`). No Combo cada dreno para também o R.
- **Referência.** Fritchii `c36d853`: palavra não satisfeita suspende o canal sem dreno (`engines/puller.cpp:2569-2572`),
  o `ReleaseFences` vai adiado na fila da trás (`:1770-1781`), e `Nx2SemaphoreWaiters::OnWrite` acende o latch na
  escrita (`nx2.h:634-650`). Não seguimos a leitura direta da palavra na Frente (C3-B1: corrida de dados com a trás e
  com a CPU do jogo) nem a válvula de 1 ms.
- **Mecanismo.**
  1. Acquire novo que a Frente prova: segue, como em `noted`.
  2. Senão a Frente registra um waiter `{canal, palavra de dispositivo, operação, alvo}` (tabela fixa, atômicos; função
     pura em `acquire_answer.h`) e envia ao anel uma entrada de sonda. Não chama `Drain`, não usa o rasterizador, não
     espera fence.
  3. O E, ao chegar na sonda, lê a palavra como `ReadNativeSemaphoreWord` lê hoje depois do dreno (ou o valor executado
     com pouso pendente, 1A) e, se satisfaz, acende o latch do waiter e acorda a Frente. Se não, o waiter fica armado.
  4. Toda escrita da trás numa palavra de semáforo (os pontos que hoje chamam `PublishedWords::Publish`) testa os
     waiters armados e acende o latch no ato. Isso fecha o N a N+1 do `Lote1-B1` sem dreno por poll e sem válvula.
  5. Release pela CPU do jogo: com canal suspenso, a Frente reenvia a sonda a cada volta do escalonador, no máximo uma
     a cada 100 µs por canal (entrada barata, sem espera). Nenhuma leitura de memória na Frente.
  6. `Scheduler::ResumePending` olha só os latches; `Puller::CanResumeNativeAcquire` deixa de drenar.
  7. Dois modos, para separar risco: **`ordered`** mantém a ordem de hoje (a Frente espera a posição da sonda só no E
     antes de atender outro canal; o `GpuSplit::WaitUntil` de hoje também espera o R, e o desenho fechado separa as
     duas esperas); **`ordered-async`** deixa a Frente atender os outros canais enquanto a sonda não volta
     (experimento declarado; muda a intercalação entre canais).
- **Dono e thread:** a tabela de waiters é escrita pela Frente (registro, remoção) e pela trás (latch); o E nunca
  espera por um acquire, só marca. A suspensão por canal no Puller e a retomada pelo `Scheduler` não mudam.
- **Alarme:** waiter armado há mais de 2 s cuja palavra satisfaz na sonda seguinte vira erro no log com canal e
  palavra (nada falha em silêncio), e a retomada acontece por essa sonda.
- **Testes:** casos puros da tabela (registro, latch na escrita exata, N a N+1 entre duas sondas, remoção);
  `acquire_answer=verify` estendido compara a resposta da sonda com a do dreno; mutações: latch só na sonda (perde o
  N a N+1), sonda sem reenvio (trava em release da CPU).
- **Previsto:** Base −1 a −2 ms por quadro (as secas, até 2,3 ms com stats, e a retomada no release em vez do fim da
  fila). Combo: sem previsão; o teto são os ~17 ms sem sobreposição, e a medida de saída é a sobreposição depois do
  item. **Derruba:** canal preso; `verify` com resposta diferente; fome do E acima de 5 ms por quadro depois de 1A e 1B.

**1C. Listas sem leitura de volta** (porte de `xLichx` `nx2_list_indirect.h` e, para a contagem de draw de macro 3D, de
`xFritchx` `nx2_indirect_grid.h`). Só abre com o teto de 0.1 em 1,5 ms por quadro ou mais. A Frente carrega marcadores
no lugar das palavras que a GPU produziu, a trás copia as palavras para um slot no host no lugar da lista e despacha
indireto; qualquer outro uso concretiza (lê de volta, como hoje). Tira do caminho o corte, o
`WaitSubmittedListCopyTick`, o `Finish` da trás por lista e a classe de divergência de `094916`. Classe contrato, com
desenho próprio depois da medida; até lá vale a Etapa 1 do `32.115` para a correção.

**1D. Escalonador de QMD também na Frente** (porte de `xLichx` `front_qmd.h`). Condicional: só se, depois de 1A e 1B, a
Frente passar mais de 15% do tempo esperando sondas com o E ocupado **e** a camada 2 já tiver baixado o E (na Base a
espera da Frente pelo E não custa quadro). Retoma a previsão retirada em 30.7 com o mecanismo que faltava: a tabela
própria do escalonador, não regra por caso.

#### Camada 2 — três estágios equilibrados (saída: maior estágio até 17 ms)

Só começa com a camada 1 medida no Combo, porque hoje o corte não aparece: o E do Combo trabalha ~22,3 ms contra ~24 a
27 ms na Base, e o R acrescenta ~10,8 ms.

- **2A (medida).** Perfil sem stats do Combo depois da camada 1: trabalho de F, E e R e a sobreposição.
- **2B (o corte).** Referência: o "one follower" do Fritchii (`one_follower.h`): o E aplica registradores, escreve a
  memória do jogo, preenche os buffers do draw e acha o pipeline; o R mantém uma visão própria dos registradores por
  deltas (`SpanDelta`) e roda o `Draw` inteiro. Aqui o caminho de postar o draw ainda custa ao E 39,7% das amostras
  dele em `100521` (`TryPostDraw`, inclusivo; ~10,8 ms por quadro), com `SimpleStorageSpec` (13,0%),
  `SimpleVertexFragmentSpec` (8,2%), `CaptureHandles` (5,6%), `RenderViewState::Fill` (5,1%) e `CurrentGraphicsPipeline`
  (2,5%) entre os maiores. O desenho fechado decide item a item o que passa ao R, com o mapa do que cada um lê do E que
  o pacote não leva. Meta: E do Combo em até 17 ms (tirar ~5,5 ms dos ~10,8).
- **2C (emprestados viram postados).** Clear, dispatch, query e fence, na ordem do custo medido em 2A; o Fritchii posta
  o fence (`FRITCHII_ONEF_POST_FENCE`) e empresta o resto.
- **Previsto:** quadro de 18 a 22 ms. **Derruba:** E do Combo acima de 20 ms depois de 2B.

#### Camada 3 — não iniciar antes das duas

VulkanWorker serial (52 submits por quadro, 30% ocupado); custo da Frente (`Maxwell3D::FrontWrite` é ~19% dela);
PGO do MSVC e `clang-cl`, que valem para os três estágios e medem melhor depois do corte.

#### Ordem, portões e o que sai da fila

| Passo | Entra quando | Sai quando |
| --- | --- | --- |
| Etapa 0 | já | tetos anotados aqui, com "previsto X, medido Y" |
| 1A | já (teto medido de 3,5 ms) | imagem igual e ganho medido; padrão no `dev` |
| 1B | já, em commits próprios; pode ir no mesmo build de 1A, com políticas separadas | `verify` limpo; fome do E medida |
| 1C | teto de 0.1 em 1,5 ms ou mais | zero leituras de volta na sacada; Bananza certo |
| 2A a 2C | camada 1 medida no Combo | maior estágio até 17 ms |

Proposta do que sai da fila (o planejador decide no fechamento): `C3-Latch` com válvula (vira 1B, sem a válvula);
`NAF-deliver` como "esperar menos no acquire" (vira 1A, sem espera); a Etapa 3 do `32.115` (a espera de 9,26 ms é do
Combo e passa a ser tratada por 1A, 1B e 1C). `TC-M2`, `BC-U3` e PGO continuam válidos, mas movem só o maior estágio
da Base e ficam para depois da camada 1.

**Pare se:** 1A em `ordered` mudar a imagem; 1B exigir que o E espere por um acquire; a fome do E cair para
até 2 ms e o quadro da Base não descer de 33 ms (o modelo "quadro = trabalho do E + fome do E" cai, e a retirada vai
para `PlanoCompartilhado.md`).

### 32.117 Parecer do desenho SP (32.116) sobre `11bf501d` (revisor, 2026-11-22)

**Veredito:** bloqueado. [B] abertos: SP-B1 a SP-B4. Etapa 0 tem utilidade independente. Camada 2 aprovada
como direção, com desenho próprio depois da medida.

- **[B] SP-B1 — 1A precisa ordenar releases entre si e dar um valor coerente às operações dependentes.**
  `SignalFenceCoalescedDeferred` põe a operação em `uncommitted_operations`; a thread de fences roda as
  operações depois de `PopAsyncFlushes` (`fence_manager.h:124–132,338–357`). Se a contagem cobre só
  downloads e resultados, D pode terminar enquanto o release L1 segue sem fence própria. L2 vê zero, escreve na
  hora, e L1 pousa por último. Para QMD add há outra quebra: a operação lê e soma a palavra da RAM no callback
  (`kepler_compute.cpp:193–215`), então separar execução e pouso exige a base da soma e a ordem contra resets
  e escritas da CPU, além do payload. `PublishedWords` hoje publica o que **pousou**, via escopo TLS, e o
  consumidor `Decide` usa essa prova. **Fecha quando:** o ponto de execução e o de entrega têm identidade
  e ordem definidas, o caminho imediato considera releases anteriores ainda pendentes (incluindo callback em
  curso), a prova rápida conserva seu significado, e o desenho dá uma rota exata para add e produtores
  excluídos. Testar D → L1 → L2 na mesma palavra e set → add com pouso atrasado. Declarar como 1A funciona
  sozinha com `acquire_answer=noted|drain` antes de 1B e quais combinações de políticas são efetivas.

- **[B] SP-B2 — a posição do E prova só consumo do anel.** A leitura atual da palavra chama
  `MustFlushRegion` e às vezes `FlushRegion` (`puller.cpp:43–57`); ambos passam por
  `CatchUpRender` em Vulkan, e o segundo baixa a faixa (`vk_rasterizer.cpp:3283–3315,3381–3390`).
  Copiá-la para E importaria a espera de R; ler RAM diretamente pode devolver o valor velho. O caminho atual
  também lê o shim de syncpoint via host1x (`memory_manager.cpp:331–345`), admite MASK
  (`native_semaphore.h:15–22`) e pode reler a palavra após `ReleaseFences(true)`. Um zero de
  `ready after releasing fences` em `095412` vale para aquela partida. **Fecha quando:** matriz por
  fonte — CPU, buffer escrito pela GPU, query/release de fence, shim e palavra remapeada — dá versão/posição,
  dono e fallback exato para cada op (incluindo MASK). Tratar leitura concorrente com CPU e fencing, binding
  de canal/espaço, geração e faixa inválida. O `verify` compara no mesmo corte ou marca amostras de cortes
  diferentes, com caso em que um produtor posterior escreve entre sonda e dreno.

- **[B] SP-B3 — posição da sonda inicial não preserva ordem nem garante progresso de waiters.**
  `ResumeReadyNativeChannels` intercala testar B com despachar A, e a checagem exata de B drena o que
  A acabou de enviar (`native_semaphore.h:30–43`, `scheduler.cpp:55–66`, `puller.cpp:428–434`).
  Na sonda com esse helper, A zera uma palavra de B latched em 1: a checagem por turno despacha A;
  o latch antigo despacha A e B. Além disso, `PublishScope` é TLS e o callback de fence normalmente fica
  fora dele (`acquire_answer.h:322–375`); igualdade transitória escrita por fence ou CPU pode passar
  entre sondas. A Frente hoje dorme 1 ms com canal pendente (`gpu_thread.cpp:51–69`); limitar sondas a
  100 µs não cria um acordar, e o ramo idle que envia `OnGpuThreadIdle` é outro. **Fecha quando:**
  definir versão do latch por suspensão, registro antes/publicação simultânea, cancelamento em reset/remap/
  teardown, saturação da tabela/anel, acordar sem perder evento e progresso da entrega com todos os canais
  suspensos. `ordered` tem de preservar a decisão no turno de cada canal ou explicitar a mudança como
  experimento com exato selecionável. Cobrir A/B, N → N+1 na CPU e na fence, e publicação com a Frente dormindo.

- **[B] SP-B4 — falta contrato de visibilidade para os consumidores que seguem o acquire.** Inventário mínimo:
  (a) entrada **e sufixo de GPFIFO retomado**, incluindo argumentos de macro/inline já no span
  (`DmaPusher::Step`, `dma_pusher.cpp:192–241,331–346,737–755`); (b) `ReadMacroMemory` e o hit do MD, com
  seu escopo de flush/stale (`maxwell_3d.cpp:367–375,1320–1351`); (c) os consumidores fora da Frente,
  em especial leitura/adição de QMD e a leitura reativa da CPU, cuja requisição aplica escritas retidas antes
  do download (`kepler_compute.cpp:173–206`, `gpu.cpp:406–423`). `NoteQueuedRelease` já estende
  `cut_target`, mas não muda a época do snapshot (`gpu_split.h:212–218`); esperar o E não entrega bytes de
  GPU/host. **Fecha quando:** para cada caminho que perde a espera anterior, especificar a versão consumida,
  o tíquete/flush preciso ou o fallback, mais invalidação por CPU, GPU e remap. Provar que 1A/1B podem
  rodar antes de 1C com o corte exato e sem reusar snapshot de antes da dependência. Testar acquire no
  meio da entrada com sufixo alterado, macro e CPU leitora. O QMD inline da Frente usa registradores,
  não é hoje leitor de descritor na RAM (`kepler_compute.cpp:559–575`).

- **[D] SP-D1 — medir esperas em E separadas da falta de entrada.** `Back thread: idle` vem do laço
  sem comando (`gpu_split.cpp:646–682`); uma sonda que espera R/GPU dentro de uma entrada pode reduzir
  idle só por deslocar a espera. Medir por quadro falta de entrada, espera interna e trabalho útil,
  com custo de sondas/pacotes e cauda. Na Etapa 0, usar os controles arquivados `095412` e `095246`
  como triagem de tetos, com a ressalva de dias diferentes da 32.116. Em camada 2, validar a propriedade
  dos recursos e a versão dos
  registradores por pacote antes de migrar cada trecho; manter as guardas de `critical-path-study.md` 7.
  Os ~17 ms sem sobreposição são teto de investigação, sujeitos à medição após a camada 1.

**Rodou** leitura do código e do log `095412`, e uma sonda C++ de dois canais com o helper de retomada real.
**Não rodou** a Etapa 0, harnesses de uma implementação ainda inexistente ou sessões com os forks.

### 32.119 Leitura da Etapa 0 e delta do desenho SP: resposta aos pareceres 32.117 e 32.118 (planejador, 2026-11-22; sobre `2e769235`)

#### 1. Etapa 0: previsto e medido

Ocarina na sacada, `99a68c0`, stats `medium`, uma partida por braço, todas de 2026-11-22; números do `perf_report`
(ms por quadro). Pasta: `logs/2026-11-22-etapa0-99a68c0/`; controles em `logs/2026-11-22-blocos1-4-99a68c0/`.

| Partida | Quadro | Draws/quadro | E ocupado | E sem trabalho | F esperando o E |
| --- | ---: | ---: | ---: | ---: | ---: |
| `095412` Base, controle | 37,5 | 2.882 | 29,2 | 8,2 | 16,1 |
| `164805` Base sem listas | 34,4 | 2.771 | 27,7 | 6,7 | 16,0 |
| `165110` Base, `diag_skip=draws` | 26,9 | 2.089 | 14,9 | 12,1 | 3,5 |
| `165313` Base, `diag_skip=draws-dispatches` | 18,6 | 2.104 | 11,8 | 6,8 | 1,2 |
| `165445` Base, `EDEN_GPU_SPLIT=0` | 50,2 | — | — | — | — |
| `095246` Combo, controle | 42,4 | — | 31,4 | 11,0 | 17,1 |
| `164933` Combo sem listas | 44,5 | — | 38,2 | 6,3 | 26,2 |

- **Listas (teto de 1C): −3,1 ms, dos quais ~1,1 ms são 111 draws a menos.** O teto real fica perto de 2 ms: passa o
  portão de 1,5 ms por pouco e 1C fica atrás dos outros.
- **Combo sem listas piorou (+2,1 ms; E ocupado +6,8 ms).** Não serve de teto; a causa não foi investigada.
- **Sem gravar draws o E cai para 14,9 ms e o quadro para em 26,9 ms**, porque a fome sobe para 12,1 ms: o limite passa
  a ser a Frente (`front otherwise busy` 86,4%), com `releasing fences` em 164 ms/s (4,4 ms por quadro), o corte de
  lista em 47 ms/s e o `Finish` do E em 59 ms/s. É o teto da camada 2 sozinha: −10,6 ms.
- **Sem draws nem dispatches: 18,6 ms (53,8 FPS), com a Frente ocupada 88,7%.** O piso de hoje é a Frente. As idas e
  voltas à GPU que os dispatches causam custam 8,3 ms por quadro (26,9 → 18,6): é o teto da camada 1 depois da 2.
- **`EDEN_GPU_SPLIT=0`: previsto 41 a 45 ms, medido 50,2 ms.** A divisão F/E rende 12,7 ms hoje. O modelo subestimou
  o estágio da Frente: ~13 ms é o trabalho dela; com as esperas o estágio tem 18,6 a 21 ms.
- **`165700`, Base andando:** trecho com 28,8 FPS de média, 329 quadros acima de 40 ms por minuto, `1% low` 8,2 FPS; a
  memória de vídeo vai de 5,4 a 10,7 GB em 68 s (`gpu-contract-inventory.md` 7.10.38).

Escada medida: 37,5 ms hoje → 26,9 ms com o E sem gravar draw → 18,6 ms sem ida e volta à GPU → abaixo disso só
cortando a Frente. O `diag_skip` zera as queries e corta ~27% dos draws: são tetos, não previsões.

#### 2. Decisão dos bloqueios do 32.117

Os quatro procedem; não há contra-evidência.

- **SP-B1** (ordem entre releases, base do QMD add, significado de `PublishedWords`): 1A separa execução e pouso sem
  dar identidade nem ordem aos dois. **1A fica `parado`**; retoma com o que o "Fecha quando" do SP-B1 pede.
- **SP-B2** (a sonda no E não lê o que o dreno lê) e **SP-B3** (ordem entre canais, latch, acordar): **1B fica
  `parado`**; retoma com a matriz por fonte e o contrato do latch.
- **SP-B4** (visibilidade dos consumidores): vale inteiro para 1A e 1B. No passo novo vira a relaxação declarada da
  seção 3, restrita aos outros canais.
- **SP-D1:** incorporada. O passo novo conta por quadro, em separado, falta de entrada do E, espera interna do E e
  trabalho.
- **SP-D2** (o teto do `idle` prioriza 1A; a espera pode só mudar de dono): incorporada. O SP-T é julgado por quadro
  e cauda sem stats, com imagem igual, e os contadores dele separam a espera da Frente, a espera interna do E e a
  latência da entrega.
- **SP-D3** (1B, 1C e 1D pedem evidência própria): incorporada. 1B `parado`; 1C tem teto medido de ~2 ms (seção 1) e
  fica atrás; 1D segue condicional.
- **SP-D4** (2B necessária e com pouca margem; medir 2A cedo, também na Base; o maior estágio pode virar o R ou o
  worker): incorporada. A camada 2 ganha desenho próprio que começa pela medida. A Etapa 0 já dá dois números: o E
  sem gravar draw (14,9 ms) e o piso da Frente (18,6 ms). Com esse piso, a meta de 17 ms por estágio vale 45 a 55
  FPS; 60 pede cortar a Frente.
- **Critério da revisão** (ganho por braço na mesma build; média, `1% low` e quadros acima de 40 ms sem stats; trajeto
  fixo): adotado como critério de saída do SP-T.

#### 3. SP-T: a espera forçada vira tíquete (`native_acquire_fences=ticket`; mitigação declarada; classe contrato)

- **Problema (medido).** Em `095412` a espera forçada do acquire custa 130 ms/s com F e E parados e nunca satisfaz o
  acquire (`ready after releasing fences 0/s`): a palavra dos polls não atendidos é publicada por report 3D
  (1.123/s), então o release ainda depende de a Frente enviar mais comandos. A espera serve só para entregar. O teto
  é o do `idle`: 3,5 ms na Base e ~5 ms no Combo; o `idle` quebra o brilho porque retoma o canal sem entrega nenhuma.
- **Mecanismo.**
  1. No acquire não atendido depois do dreno (o sítio do `force`), a Frente cria o mesmo fence que
     `FenceManager::WaitPendingFences(true)` cria hoje (`SignalFence(func, true)`), mas não espera por ele. A
     operação desse fence grava um número de entrega (atômico, só cresce) e sinaliza um evento da Frente. O número
     pedido é o **tíquete** da suspensão.
  2. O canal suspende com o tíquete. Os polls seguem como hoje (dreno e leitura da palavra), nos mesmos pontos.
  3. Poll com a palavra atendida e o tíquete entregue: retoma, como hoje.
  4. Poll com a palavra atendida e o tíquete pendente: a Frente espera o tíquete ali, bloqueada como no `force`, só
     pelo que falta, e retoma. A ordem entre canais é a do `force`.
  5. O `sleep_for` de 1 ms da Frente com canal suspenso (`gpu_thread.cpp`, laço do `ThreadManager`) vira espera do
     evento com o mesmo teto; a entrega e uma submissão nova acordam.
- **Igual ao `force`:** o canal suspenso só continua depois de entregue tudo o que o gerente de fences segurava no
  acquire; a ordem de retomada; releases, `PublishedWords`, `acquire_answer`, QMD add e a leitura da palavra não mudam.
- **O que relaxa (`planner.md` 5).** Com o tíquete pendente, a Frente processa os outros canais e as submissões novas:
  os comandos deles deixam de esperar a entrega que o `force` impunha de passagem. Exato selecionável: `force`. Modo
  no log; contadores abaixo. Juiz: a imagem (brilho do `speed-round.md` V1.5, folhagem) e `gpu_list_reads=verify`.
  O que derrubaria: um consumidor de outro canal que dependia dessa entrega sem dizer.
- **Dono e thread.** O tíquete é da suspensão (thread da Frente). O número de entrega é escrito pela thread de fences
  e lido pela Frente. Reset do canal, parada do split e fim de sessão descartam o tíquete; sem gerente de fences ele
  conta como entregue.
- **Contadores.** Tíquetes por segundo; latência da entrega (média e máxima); polls com a palavra atendida e o tíquete
  pendente, e o tempo esperado neles; acordares por entrega; e as três parcelas do SP-D1.
- **Testes.** Casos puros em `native_acquire_fences.h` para o modo novo (ação no acquire e no poll), com a mutação
  "retoma sem tíquete" derrubada; no harness do gerente de fences, a operação do tíquete roda depois do
  `PopAsyncFlushes` do seu fence e de todos os anteriores; `policy-harness`.
- **Previsto:** Base −2,5 a −3,5 ms por quadro; Combo −3 a −5 ms. **Derruba:** brilho ou folhagem diferentes do
  `force`; menos de 1,5 ms na Base; divergência nova em `verify`.
- **Pare se:** o passo 4 acontecer em mais de 20% dos tíquetes (a palavra chega antes da entrega e o ganho some).

#### 4. Ordem depois da Etapa 0

1. **SP-T** (seção 3), ao revisor.
2. **Camada 2**, que deixa de esperar a camada 1: o teto dela é o maior (−10,6 ms). Desenho próprio, começando por que
   o E do Combo não cai (`TryPostDraw`, 39,7% das amostras do E em `100521`).
3. **1A e 1B** `parado`; **1C** atrás (teto de ~2 ms).
4. **Piso da Frente** (18,6 ms): vira item quando o quadro chegar perto de 22 ms.

### 32.136 SP camada 2: a Trás mais leve com a Render ligada — rascunho de desenho (planejador, 2026-11-22; sobre `604db688`)

Rascunho para a rodada única de revisão. Tudo aqui age só com `render_thread=on`, que segue opt-in: o padrão não muda.
O mapa do código foi levantado por subagente e conferido por amostra (`vk_rasterizer.cpp` `RenderViewState::Fill`,
`AccelerateInlineToMemory`, `DispatchCompute`; `vk_graphics_pipeline.cpp` `ConfigureSplitImpl`; `render_view.h` `Seal`).

#### 1. O que a divisão faz hoje (medido, perfis sem stats de `99a68c0`, por quadro)

| | Base (`095547`) | Combo (`100521`) |
| --- | ---: | ---: |
| Draws no E | 13,4 ms (`DrawDirect`) | 10,7 ms (`TryPostDraw`) |
| Draws no R | — | 9,2 ms (`PlayDraw`) |
| E, trabalho | ~23,9 ms | ~22,3 ms |
| E fora da CPU | 9,0 ms | 12,3 ms |
| Quadro | 36 a 37 ms | 39,5 ms |

- **A divisão acrescenta 6,5 ms de CPU de draw e tira 2,7 ms do E.** O lado de buffers não saiu do E (4,9 ms na Base;
  5,8 ms no Combo, com o prólogo) e não sai na referência; o que o E ganhou de novo foram ~3,3 ms de captura, cópia da visão e contabilidade.
- **O R sobra:** trabalha ~10,8 ms por quadro e gira o resto; com stats fica 74% ocioso (`095246`).
- **A fome do E é maior no Combo** (+2,8 a +3,3 ms): cada dreno da Frente espera também o R
  (`RenderThread::WaitForRenderAtDrain`), e a palavra de um report só pousa quando o R o toca.

#### 2. Retirada

A faixa "18 a 22 ms" de 32.116 para a camada 2 cai. O teto de 10,6 ms da Etapa 0 supunha tirar do E toda a gravação
de draw; o lado de buffers (4,9 ms), a busca de pipeline (0,7 ms) e a avaliação de handles ficam no E, como no
Fritchii. O que a camada 2 pode tirar do E são ~5 ms. Sozinha ela leva o Combo a ~34 ms, perto da Base de hoje; o
resto da distância é fome do E (camada 1).

#### 3. Itens, do mais barato ao mais arriscado

| Item | O que muda | Tira do E | Classe | A referência faz? |
| --- | --- | ---: | --- | --- |
| C2-1 | O E entra direto na metade de buffers, sem o prólogo de `ConfigureImpl`/`ConfigureSplitImpl` | 0,5 a 0,9 ms | localizada | sim (o E nem entra em Configure) |
| C2-2 | Visão enxuta: o pacote deixa de levar os 2.560 B de `shader_stages` por draw e o `raised` que ninguém lê em `on`; vão só as ligações de cbuf que mudaram, e o R guarda as dele | ~1,4 ms (e ~0,3 no R) | contrato | sim (`SpanBinds` só na mudança) |
| C2-3 | Handles em fluxo plano na ordem dos descritores, sem chave de endereço, sem `stable_sort` e sem busca por palavra no R | 0,8 a 1,0 ms (e as buscas no R) | contrato | sim (`FillGraphicsHandleValues`) |
| C2-4 | Upload inline sem alcançar o R: o E escreve a memória e a parte de buffers; a parte de textura, query e pipeline vai postada, ou emprestada só quando a faixa acerta | 0,8 ms e 163 alcances/s | contrato | sim |
| C2-5 | Dispatch postado ao R | até 1,7 ms | contrato | sim (posta ou empresta) |

- **Fica de fora: mover o lado de buffers para o R.** Seria o maior corte (~5,8 ms), mas o R teria de ser dono único
  do cache de buffers, com toda escrita do jogo roteada por ele em ordem; a referência não faz.
- **Riscos por item (do mapa).** C2-2: quem escreve `shader_stages` fora do funil de bind (troca de canal, macro HLE).
  C2-3: E e R têm de concordar na ordem dos descritores; a conferência de tabela escrita pela GPU fica. C2-4: a
  invalidação de textura e de query é do R; comandos de buffer fora de draw têm de ir num pacote. C2-5: escritas de
  storage que o lado de buffers do E e os downloads leem depois.
- **Ordem:** C2-1, C2-2 e C2-3 num lote (o "pacote do draw"), depois C2-4, depois C2-5. Cada um em commit próprio.

#### 4. Medida que acompanha (antes do primeiro item)

**C2-M**, no relatório do R, nível `medium`, sem mudar comportamento: por quadro, o tempo que a Frente espera o R
depois de o E já ter drenado (a parcela do R na fome), e o tempo do E parado em cada alcance por sítio (existe em
parte: `E park sleep by site`; falta o giro). É o que diz se, depois dos itens, vale abrir a sobreposição (seção 6).

#### 5. Saída, previsão e o que derruba

- **Saída:** trabalho do E no Combo de ~22,3 para até 18 ms por quadro (perfil sem stats, mesma conta de 32.116), com
  o R abaixo de 14 ms.
- **Previsto no quadro:** Combo de 39,5 para 33 a 35 ms. É paridade com a Base, não o salto.
- **Derruba:** E do Combo acima de 20 ms depois do lote C2-1 a C2-3; imagem diferente de `render_thread=off`; alarme de
  dono (`owner checks`) diferente de zero.
- **Testes:** os harnesses de `render_view` e de pacote já existentes ganham os casos de cada item (ligação de cbuf
  alterada fora do funil; ordem de descritores trocada entre E e R; upload inline sobre página de textura, de query e
  de shader; dispatch que escreve o que o draw seguinte lê), cada um com a mutação que o derruba.

#### 6. O que a camada 2 não resolve (e de quem é)

- **A parcela do R na fome (+2,8 a +3,3 ms):** os releases de report são escritos pelo R. A referência os escreve no E
  (`FRITCHII_ONEF_SEM_E`) e a Frente espera só a posição do E. Aqui isso reabre a matriz do SP-B2 (o que a leitura da
  palavra exige), e só entra depois da C2-M.
- **A espera forçada (5,1 ms por quadro):** depende da NAF-M (32.133). A referência não espera o host quando não há
  download pendente (`OneFollowerFenceClean`); o nosso `quiet` nunca pula porque conta fences em voo e queries.
- **O piso da Frente (18,6 ms):** camada 3.

### 32.153 SL-5 (parte de compute) entregue por subagente e junto no `dev`; quadro da rodada (planejador, 2026-11-23; `2b068cec` a `f0417f70`; relato, não medido em jogo)

- **`gpu_written_lists=indirect`** (padrão segue `cut`; `critical-path-study.md` 8.6, SL-5). **Levada sem leitura de volta:**
  a entrada de 1 a 3 palavras que é toda a chamada de uma macro de compute (0xe74 no Ocarina); as palavras ficam num slot
  no host (`renderer_vulkan/vk_list_slots`), o dispatch sai indireto do slot e a palavra tomada por upload inline pousa
  no cache de buffers. **Cai no `cut`, contado por motivo:** a chamada de macro 3D de 2 palavras (0xe62, o draw) e todo o
  resto. Linha `Indirect lists (SL-5)`. `gpu_list_reads=verify` compara cada entrada levada com a leitura do `cut`.
- **Falta (decisão do codador de parar num ponto coerente):** o tipo draw. Enquanto ele não existe, um corte com entrada
  0xe62 ainda drena e espera a cópia: o ganho é parcial (hipótese).
- **Conferido pelo planejador na árvore junta:** `msvc-check` contra `dae6b1af`, 44 arquivos, 0 achados; `policy-harness`;
  `back-stats-harness`; `frame-stats-harness` 506 casos nos três builds. Relato do subagente: `gpu-written-lists-harness`
  89 casos e 22 de gancho; `command-list-harness`. **Não compilado na nuvem:** os arquivos Vulkan, `kepler_compute.cpp`,
  `buffer_cache.h`. `storage-cache-harness` já não compilava em `c9529fe3` (preexistente; vai ao `backlog.md`).
- **Rodada do Windows (uma política por vez sobre a anterior; Base e Combo; sem stats; 60 s na sacada):**
  controle; `front_wake=event,release_landing=fenced`; mais `acquire_equal=latched`; mais `front_release_notes=all`; mais
  `gpu_written_lists=indirect`. Uma partida com `acquire_answer=verify` e outra com `gpu_list_reads=verify`, com stats,
  para os contadores de erro (têm de dar zero). Derruba cada passo: imagem, canal preso (`[AcquireAlarm]`), ou sem ganho.

### 32.154 Leitura da primeira rodada SL: `fenced` trava e não ganha; `latched` não abre (planejador, 2026-11-23; `db835a32`, `docs/logs/2026-11-23-sl-db835a3/`)

- **Compilou no Windows** (primeira compilação completa de SL-1 a SL-5).
- **Medido, overlay, uma partida cada, sem stats:** Base `pin` 36,2 ms (controle). Base com `front_wake=event,
  release_landing=fenced`: 36,9 ms entre as quedas, com quedas a 8 a 11 FPS (máximo 183 ms, `1% low` 3,3 FPS); sem `pin`,
  uma partida não abriu. Com `acquire_equal=latched` somado: não abriu nenhuma vez.
- **Verificado nos logs.** (1) `fenced`, sem `pin`: três linhas `[ReleaseLanding]`, "a report ... which a suspended channel
  waits for, was dropped (a newer report won the address)"; o valor nunca pousa. É o descarte silencioso suspeitado em
  `critical-path-study.md` 8.5, agora visto. (2) Nos dois travamentos o `[AcquireAlarm]` mostra canal suspenso com a
  palavra **já no alvo** (canal 1, `>= 0x4d6` com 0x4d6; no `latched`, canais 5 e 1, `== 0x1` com 0x1), com o gerente de
  fences vazio. É a mesma assinatura do travamento do `posted` (32.146): a rechecagem não retoma um canal já atendido.
  (3) A partida chamada "full" rodou com `release_landing=at-once`: não mede o `fenced`.
- **Desvio da referência achado na leitura:** o SL-2 pôs atrás de fence também o release de QMD com soma; no `xLichx` esse
  pousa na execução (`front_qmd.h:591-592`, `FenceLanding()`), e só o release marcado como fence espera. São 31 acquires
  por quadro sobre soma.
- **Decisão:** não é ainda a medida justa do SL-2 (o modo perde releases e desvia da referência). Um delta de
  correção, e a medida seguinte decide: se, corrigido e com a imagem certa, ganhar menos de 2,5 ms, a alavanca cai
  (`critical-path-study.md` 8.7). SL-3 a SL-5 esperam.

### 32.155 Correção dos travamentos do `fenced` e do `latched`, por subagente, junta no `dev` (planejador, 2026-11-23; `2bec995f`, `a83f0e1c`, `43680d3d`; relato, não medido em jogo)

- **Causa do canal atendido que não retoma (verificada no código pelo codador; os alarmes batem):** uma retomada olha
  o canal duas vezes, o predicado de `Scheduler::ResumePending` e depois o passo em `Puller::ResumeNativeAcquire`. A
  primeira olhada gasta o que a tornou atendida (fecha a válvula ao drenar, ou toma o latch); a segunda decide de novo,
  acha "espere" e devolve falso. Todo turno repete o par. **Conserto:** `AcquireAnswer::ResumeMemo` guarda a resposta
  atendida até o passo, só com `release_landing=fenced` ou `acquire_equal=latched`. É a mesma assinatura do `posted`
  (32.146).
- **Report descartado:** em `QueryCacheBase::CounterReportAt` um report mais novo marcava o anterior como reescrito e o
  valor não pousava. Em `fenced`, report marcado sobre report marcado não reescreve: os dois pousam em ordem
  (`QueryPublication::Supersede`, `InOrderReports`) e cada um acende o latch. Seguem possíveis, com `[ReleaseLanding]`:
  invalidação e escritor fora de ordem.
- **Soma de QMD volta a pousar na execução**, como na referência (`front_qmd.h:591-592`). Atrás de fence ficam: release
  do puller com o bit de fence, release plano de QMD, report 3D com o bit, semáforo da cópia.
- **Conferido pelo planejador na junção:** `msvc-check` contra `78a9ad04`, 10 arquivos, 0 achados; `frame-stats-harness`
  `o2`, 508 casos. Relato: os três builds, `policy`, `back-stats`, `command-list`, `query-publication` (14 e 16 casos); os
  casos novos falham sem o conserto.
- **Deixas do codador:** (1) no padrão (`noted`), um "maior ou igual" atendido só por escritor que não publica (CPU do
  jogo) cairia no mesmo laço; nunca visto em jogo; o memo está desligado no padrão. (2) O release "máximo" de QMD
  (bit 19) aqui é tratado como plano; a referência faz `max(palavra, payload)` na execução.


<!-- moved from docs/draw-path-plan.md -->

### 32.160 Desenho BAL: o que falta para o Combo render (planejador, 2026-11-23; rascunho; sobre `275aac08`)

Pedido do usuário: desenhar o equilíbrio E ~17 ms e R ~16 ms. Dois mapas de código por subagentes (o nosso e o do
`xFritchx` `c36d853`), com as linhas-chave conferidas pelo planejador. **O alvo de 32.159 muda com o que os mapas mostram.**

#### 1. O que os mapas mostram (verificado)

- **A divisão do draw já é a mesma da referência.** Lá o E faz `FlushCaching`, a busca do pipeline (padrão
  `FRITCHII_ONEF_E_PIPELINE=1`), os valores de handle e a metade de buffers; o R faz texturas, descritores, estado
  dinâmico e gravação (`one_follower.h:8-14`; `vk_one_follower_draw.cpp`, `FillAndPush`). Aqui é igual (`TryPostDraw`,
  `PlayDraw`).
- **Parte do "16,7 e 16,6" é contabilidade.** Lá o que não se posta é **emprestado**: o E dorme e o R executa a
  chamada. No modo rápido deles (`FRITCHII_ONEF_LEAN`) o dispatch de compute e o upload inline seguem emprestados
  (`OP_DISPATCH` e `COPY_E` são padrão 0). Aqui a mesma operação espera o R e roda no E (`CatchUpRender`). O tempo de
  parede é o mesmo; só muda em qual thread a CPU aparece. **Postar o compute (C2-5) não é o que a referência usa para
  chegar a 55 FPS.** Retirado de 32.159: "mudar de lado ~5 ms".
- **O E quase não espera o R:** 44 ms/s no total, 1,85 ms por quadro (`095246`, `E waited for R by site`: query 0,8;
  leitura de memória 0,55; corpo emprestado 0,25; o resto 0,25). Não é aí que o Combo perde.
- **A Frente espera o R em todo dreno, sem condição:** `GpuSplit::Drain`, `WaitUntil` e `WaitListCutSlow` chamam
  `RenderThread::WaitForRenderAtDrain` (`gpu_split.cpp:358`, `:385`, `:441`). Na referência, com `WAITS_E=1` (do modo
  rápido), os drenos que leem coisa do E (palavra de semáforo, listas, QMD, DMA de macro) esperam só a posição do E,
  mais o R até o último report que escreve na memória do jogo (`gpu_split.cpp:696-742`, `GuestWriteOpMark`).
- **Onde o Combo perdia antes das políticas SL (kernel, 8.1 do estudo):** o E dormia 11,55 ms por quadro esperando a
  Frente, presa em fence (5,6) e no driver (3,9; a cópia de lista, que no Combo passa por E, R e worker).

#### 2. Itens, cada um atrás de política desligada

| Item | O quê | Base | Teto |
| --- | --- | --- | --- |
| BAL-M | Uma partida do Combo com as cinco políticas e stats, e um perfil de CPU. Mais um contador: tempo da Frente esperando o R depois de o E já ter drenado, por sítio | não existe medida do Combo com as políticas SL | decide a ordem do resto |
| BAL-1 | Dreno da Frente sem esperar o R: `Drain`, `WaitUntil` e `WaitListCutSlow` esperam só o E; a entrada do rasterizador que precisar do R o alcança na hora (`CatchUpRender` na Frente já faz isso), e a marca do último report postado cobre a leitura de palavra. Rota `e` dos sítios de dreno na tabela do BAL-0 | referência, `WAITS_E=1`; a espera incondicional daqui | não medido; 32.136 estimava 2,8 a 3,3 ms |
| BAL-2 | Draw levado pelo slot (`DrawCarried`, SL-5) postado ao R em vez de emprestado | hoje todo draw levado estaciona o E com `render_thread=on` (32.158) | não medido |
| BAL-3 | As listas no Combo: conferir no log da BAL-M se `indirect` zerou a espera da cópia | 3,9 ms por quadro no kernel antes do SL-5 | até 3,9 ms |

- **Não entram:** postar o dispatch (C2-5) e o upload inline, pelo que está em 1; mover a metade de buffers para o R.
- **Risco do BAL-1:** depois de um dreno a Frente usa o rasterizador supondo o R em dia (`EnterFrontDrain`,
  `CheckThirdThread`). Em `lazy` esse estado só vale depois de a Frente alcançar o R de fato; cada entrada que hoje
  confia no dreno precisa do alcance explícito. Contador de dono (`owner_third`) tem de ficar em zero.
- **Derruba:** imagem diferente de `render_thread=off`; `owner checks` diferente de zero; Combo com tudo ligado acima da
  Base com tudo ligado depois de BAL-1 e BAL-2.

#### 3. Caminho mínimo em série e peças móveis (usuário, 2026-11-23: "um desenho que fique fácil de movimentar as partes")

- **O caminho mínimo é de mão única:** jogo → Frente (decodifica) → E (registradores, memória do jogo, buffers) → R
  (texturas, descritores, gravação) → worker (submit) → GPU → thread de fences → memória do jogo. Em mão única o quadro
  tende ao estágio mais longo.
- **A única volta que o jogo exige** é a última: o valor que só existe depois de a GPU terminar (report marcado como
  fence, download) pousa na memória e o jogo, ou o canal suspenso nele, segue. Isso custa a latência do tubo algumas
  vezes por quadro e não se tira.
- **Toda outra volta é serialização nossa**, e é a lista do que falta tirar: Frente esperando o E (dreno de acquire,
  lista, leitura de macro), Frente esperando o R (todo dreno, hoje), E esperando o R (`CatchUpRender`, 1,85 ms), E ou
  Frente esperando a GPU (`Finish`, fence forçado, cópia de lista).
- **BAL-0, tabela de rotas** (a peça que torna as outras móveis). Um lugar só (`video_core/render_route.h`) declara,
  por tipo de operação fora de draw e por sítio de dreno da Frente: o que lê e escreve (do E: cache de buffers, memória
  do jogo, motores; do R: caches de textura e de query, scheduler, fences) e a **rota**: `e` (roda no E depois de
  alcançar o R, o de hoje), `lend` (o R roda, o E dorme), `post` (o R roda, o E segue); para dreno: `e+r` (hoje) ou `e`.
  A política `render_route=<operação>:<rota>,...` escolhe; rota não implementada para uma operação é recusada com erro
  na linha `[Policy]`. Uma linha de stats por operação e por sítio: quantas, e o tempo esperado. Mover uma peça passa a
  ser trocar uma palavra e medir; BAL-1 e BAL-2 viram entradas da tabela, e a BAL-M sai da mesma linha.

#### 4. O que não sei

Sem a BAL-M não sei onde estão hoje os ~37 ms do Combo com as políticas ligadas. A leitura de que são as listas e a
espera da Frente pelo R é hipótese, apoiada no kernel de antes das políticas e no que aconteceu na Base (32.157).

### 32.161 BAL-0, BAL-1 e BAL-2 entregues por subagente e juntos no `dev` (planejador, 2026-11-23; `641f7213`, `eeb30718`, `0cb18723`, merge `d05ef686`; relato, não medido em jogo)

Experimentos de 4.1: desligados por padrão, sem revisão prévia. Estado: `entregue`, sem build do Windows e sem partida.

- **Desvio do desenho (aceito):** o registro de políticas só tem modos fixos, então é uma política por linha móvel,
  `route_<linha>`, e não `render_route=...`; a rota `e+r` é o modo `e-r`. São 12: onze drenos (`e-r`/`e`) e
  `route_carried_draw` (`lend`/`post`). A tabela é `kTable` de `video_core/render_route.h`; mover uma parte é trocar
  a rota da linha. Só agem com `render_thread=on`; o log diz `[RenderRoute] routes: ...`, ou avisa que estão inativas.
- **Drenos que ficam em `e-r`** (a tabela nem lista `e`): `bind` (escreve estado que o R lê), `front_3d` (não
  auditado), `front_compute` (uma vez por estado), `other`, `back_macro_verify`. As operações do E (`op_*`) estão na
  tabela só com a rota de hoje: `lend` e `post` listados e recusados.
- **BAL-1:** com a rota `e`, `GpuSplit::Drain`, `WaitUntil` e `WaitListCutSlow` não esperam o R; a Frente entra num
  intervalo "E drenado" (`RenderThread::EnterFrontEDrain`) e a primeira entrada do rasterizador que toca estado do R
  o alcança em `RasterizerVulkan::CatchUpRender` e promove o intervalo. Só `MustFlushRegion` com a parte do cache de
  buffers deixou de alcançar. Relato do codador: fences, listas, slots e leituras de macro continuam alcançando, então o
  ganho de `list_cut` e `gpu_written_list` deve ser pequeno; a marca `GuestWriteOpMark` da referência não foi portada,
  porque report postado só escreve na memória do jogo por uma entrada de fence, que alcança o R.
- **BAL-2:** `RasterizerVulkan::DrawCarried` posta pelo `TryPostDraw` com o slot; o R grava `vkCmdDrawIndirect`. O
  que o `TryPostDraw` recusa é emprestado como antes. A cópia para o slot ficou no E.
- **Conferido por mim no diff:** com tudo desligado, os três sítios de dreno chamam `WaitForRenderAtDrain` e
  `EnterFrontDrain` como antes, `CatchUpRender` e `MustFlushRegion` não mudam de caminho, e `DrawCarried` empresta.
- **Linha nova** `Routes (BAL)`, depois de `Render thread`: drenos por sítio com a rota e a espera pelo R, a espera
  adiada ("later"), as esperas do E pelo R por operação, e postados e emprestados do draw levado.
- **Resíduos declarados (hipótese, sem caso):** com `release_landing=fenced`, um acquire de rota `e` pode ler a
  palavra velha uma vez e consultar de novo; sem streamer de samples, a escrita imediata no R não está coberta.
- **Falta:** postar a cópia do slot ao R (hoje o E espera o R em cada entrada levada) e a BAL-M. Perfis prontos em
  `tools/windows/vibeden.profiles.psd1`: `combo-sl` (controle) e `combo-bal`.
- **O que derrubaria:** `Routes (BAL)` com a espera "later" igual à que saiu do dreno (a espera só mudou de lugar
  pela terceira vez), ou quadro igual entre `combo-sl` e `combo-bal`.

### 32.163 P-4, escritas de macro em bloco, entregue por subagente e junto no `dev` (planejador, 2026-11-23; `33354e4f`, `bf005548`, `c3dcf6a0`, merge `082b3e83`; relato, não medido em jogo)

Experimento de 4.1: política `macro_write_batch=off|on|verify`, **`off` por padrão**. Estado: `entregue`, sem build do
Windows e sem partida. Pré-desenho: `ocarina-walk-design.md` 5.

- **Forma:** só entra a escrita de macro 3D que a Frente já marca quieta (`ring_shortcuts=on`, método fora da máscara de
  execução). Sozinha, sai como a entrada de hoje; se a seguinte chega com ela ainda aberta e não publicada, a entrada
  vira no lugar um `Kind::MacroBlock` e as próximas entram no fim (`MacroWriteBatch::Append`, `video_core/macro_write_batch.h`).
  Fecha em qualquer outra entrada, na publicação, em 256 pares, no fim do anel ou na falta de espaço.
- **Na trás:** `GpuSplit::ExecuteMacroBlock` consome o sink uma vez e `Maxwell3D::ApplyQuietMacroWriteBlock` aplica par a
  par, em ordem, refazendo a checagem de rota; o par recusado vai por `CallMethod` e é contado. O `view_epoch` sobe por par.
- **A referência faz parecido** (`PairWrite` e `pairs_header` no `xFritchx`, relato do codador): lá o bloco adia a
  publicação; aqui não, para não mexer em `front_publish`, então a publicação a cada 8 palavras corta blocos.
- **Conferido por mim no diff:** com `off`, `Maxwell3D::FrontWrite` chama `GpuSplit::MacroWrite` como antes, atrás de um
  teste de `bool`; o `case` novo de `GpuSplit::Execute` não é atingido.
- **`verify`:** aplica cada par como entrada própria e confere rota, registrador, sombra e flags de sujo; conta e loga as
  16 primeiras diferenças. Não serve para medir.
- **Linha nova** `Macro write batch (P-4)`: blocos/s, escritas por bloco, quietas sozinhas, pares que a trás recusou.
- **Estimativa do codador (hipótese):** ~26 mil escritas por quadro em ~9 mil blocos (base: partida `084040`, 2,16
  escritas por corrida), ~17 mil despachos a menos; ganho no E de **0,2 a 0,7 ms**, abaixo do 1,0 a 1,5 de 32.162, porque o
  trabalho de `ApplyQuietMacroWrite` continua e só o despacho por entrada sai.
- **O que derrubaria:** `escritas por bloco` perto de 2 com o quadro igual; ou diferença no `verify`.

### 32.164 Leitura da rodada BAL e P-4: sem ganho, os dois caem (planejador, 2026-11-23; `95637bee`, `docs/logs/2026-11-23-bal-95637be/`; uma partida por braço)

O build compilou de primeira (BAL, P-4, overlay por thread, estatísticas por nível). Imagem certa nas três partidas.

| Braço (Combo com as políticas SL, sem stats, overlay) | Quadro | Frente | Trás | Render |
| --- | --- | --- | --- | --- |
| `combo-sl`, build `64b0137f` (controle; outro build, mesmo dia) | 38,9 ms | 15,2 (+7,9 de giro) | 24,3 (+3,5) | 10,2 (+10,7) |
| `combo-bal`, `184217` | 42,2 ms | 17,9 (+8,6) | 28,4 (+3,9) | 11,4 (+12,4) |
| `combo-bal p4`, `184411` | 43,9 ms | 19,4 (+9,3) | 30,1 (+4,4) | 13,1 (+12,5) |

- **BAL-1 fez o que devia e o quadro piorou ~3 ms** (ruído de uma partida ~1,5). Em `184549`, a linha `Routes (BAL)`
  mostra os drenos de rota `e` com espera pelo R de 0,0 ms/s e a espera adiada em 0,2 ms/s: a espera da Frente pelo R no
  dreno não era o custo. **Retirada** da premissa de 32.160 ("a Frente espera o R em todo dreno" como perda do Combo).
- **BAL-2 não agiu:** `carried_draw post: posted 0/s, lent 0/s`. Na sacada não há draw levado pelo slot; o tipo draw do
  SL-5 (32.158) também não tem o que fazer nessa cena.
- **P-4 funciona e não rende:** 338 mil blocos/s, 2,74 escritas por bloco, 928 mil escritas em bloco/s, 0 recusadas pela
  trás; o quadro e o trabalho da trás não baixaram (30,1 contra 28,4 ms, na mesma proporção do quadro).
- **O que a rodada mostra de novo (medido, `184549`, com stats médio):** a trás trabalha 73% da janela e gira mais 10%;
  a Frente espera a trás em 761 a 775 drenos/s, 290 ms/s; o E alcança o R 2.727 vezes/s, com `op_memory_flush` 65 a 68
  ms/s e `op_query` 31 a 32 ms/s. **No Combo o trabalho da trás (24 a 28 ms sem stats) é o mesmo da Base (23,8 ms,
  32.162): a thread de render não tirou trabalho da trás, só acrescentou o dela.**
- **Decisão (`AGENTS.md` 4.1):** BAL-0, BAL-1, BAL-2 e P-4 `retirado`; o código saiu (`7237cf5f`, `e07dd911`, merge `74a91e9d`). Ficam o
  overlay por thread e as estatísticas por nível, que funcionaram.
- **O que derrubaria esta leitura:** o controle `combo-sl` repetido no build `95637bee` dar ~42 ms (a diferença seria
  do build ou do dia, não do BAL).

### 32.165 Retirada da leitura de 32.164 sobre o BAL: o controle e os braços eram de tipos de build diferentes (planejador, 2026-11-23)

- **Verificado nos `.info`:** o controle `combo-sl` (`64b0137f`) é `BuildType: Release`; as três partidas de `95637bee`
  são `BuildType: RelWithDebInfo` (a configuração local do usuário mudou entre os dois builds). O projeto só põe as
  opções de otimização do MSVC no `Release`; `RelWithDebInfo` fica com `/Ob1` e é mais lento (`vibeden.ps1` avisa no
  configure). Eu não conferi o `.info` antes de comparar (`AGENTS.md` 7: os dois braços na mesma configuração).
- **Cai:** "o BAL piorou o quadro ~3 ms" e "no Combo a trás trabalha 24 a 28 ms" (o 28 é do build lento; o 24,3 do
  `Release` fica). **O código do BAL voltou ao `dev`** (reversão da retirada `e07dd911`).
- **Fica:** o P-4 sem ganho (42,2 contra 43,9 ms, os dois no mesmo build, uma partida cada) e fora do `dev`; a BAL-2
  sem ação na sacada (0 draws levados por segundo); a espera pelo R no dreno em 0,0 ms/s com a rota `e`.
- **Falta, para decidir o BAL:** `combo-sl` e `combo-bal` no mesmo build `Release` (`windows-pending.md`).

### 32.166 O par do BAL no mesmo build: empate, o BAL cai (planejador, 2026-11-23; `eda23223`; duas capturas do overlay, sem `.info`)

| Braço (mesmo build, sem stats) | Quadro (média) | Frente | Trás | Render | >40 ms | 1% low |
| --- | --- | --- | --- | --- | --- | --- |
| `combo-sl` | 37,6 ms | 15,3 (+8,0 de giro) | 25,1 (+3,8) | 10,9 (+10,6) | 472/min | 21,2 FPS |
| `combo-bal` | 37,7 ms | 14,7 (+7,7) | 23,5 (+3,4) | 9,6 (+10,2) | 293/min | 22,1 FPS |

- **Sem ganho de quadro** (0,1 ms, dentro do ruído). O trabalho por thread cai ~1 ms em cada uma e a cauda parece um
  pouco melhor, com uma partida por braço: não basta para manter 1.100 linhas. **BAL `retirado`; o código saiu de novo.**
- O tipo de build das duas não foi conferido (vieram só as capturas); as duas são do mesmo executável, o que basta para o par.
- Fica do BAL o que ele mediu: a espera da Frente pelo R no dreno não é custo do Combo.


<!-- moved from docs/draw-path-plan.md -->

### 32.156 Leitura da segunda rodada SL: a escada roda, o ganho médio não passa do ruído (planejador, 2026-11-23; `42c12d4f`)

Ocarina, sacada, Base `pin`, sem stats, overlay (média, `1% low`, quadros acima de 40 ms por minuto), uma partida por
degrau, capturas do usuário com a janela ainda assentando. Ruído do controle no mesmo dia: 36,2 e 37,7 ms.

| Degrau (cada um soma ao anterior) | Quadro | `1% low` | >40 ms/min |
| --- | ---: | ---: | ---: |
| controle | 37,7 ms | 22,8 | 177,7 |
| `front_wake=event,release_landing=fenced` | 35,3 ms | 25,0 | 3,7 |
| `acquire_equal=latched` | 36,0 ms | 25,7 | 0,0 |
| `front_release_notes=all` | 34,7 ms | 25,7 | 1,7 |
| `gpu_written_lists=indirect` | 36,0 ms | 24,4 | 21,6 |

- **Os travamentos acabaram** (32.155): os cinco degraus abrem, rodam 60 s e a imagem parada está certa nas capturas.
- **Média: previsto 32 a 33 ms no segundo degrau, medido 35,3 ms** (−2,4 ms contra o controle da rodada, −0,9 ms contra
  o da manhã). Abaixo do critério de 2,5 ms de `critical-path-study.md` 8.7 e dentro do ruído. A escada inteira fica
  entre 34,7 e 36,0 ms. **O ganho previsto pelo estudo não foi demonstrado.**
- **Cauda:** os degraus 2 a 4 ficam com `1% low` de 25 a 25,7 FPS e 0 a 3,7 quadros acima de 40 ms por minuto, que é a
  meta do `AGENTS.md` 1 para o trecho parado; mas o controle variou de 8,0 a 177,7 por minuto no mesmo dia, então também
  não está demonstrado.
- **Combo (mesma rodada, uma partida cada):** controle 37,4 ms (`1% low` 22,9; 116/min acima de 40 ms); com as cinco
  políticas 37,2 ms (22,3; 110/min). **Sem ganho nenhum.**
- **Conclusão:** o plano SL não rendeu quadro na Base nem no Combo. A conta do estudo (tempo morto medido) está de pé
  como medida, mas tirar a espera forçada não devolveu o tempo: a previsão de `critical-path-study.md` 8.6 caiu.
- **Falta para ler o porquê:** uma partida com stats em `event,fenced` (a espera forçada foi a zero? a fome do E caiu?) e
  o par do Combo. Sem isso não se sabe se a espera só mudou de lugar (o jogo esperando o pouso atrás do fence).

### 32.157 Por que a escada SL não rendeu: a espera mudou de lugar duas vezes e a Base é limitada pelo E (planejador, 2026-11-23; `42c12d4f`; `082940`, `084511`)

Base `pin`, stats `medium`, parado, uma partida por coluna; por quadro (mediana das 6 últimas janelas).

| | controle `095412` | `event,fenced` `082940` | mais `latched` e notas `084511` |
| --- | ---: | ---: | ---: |
| Quadro | 37,3 ms | 36,5 ms | 35,9 ms |
| E ocupado | 29,1 | 28,4 | 29,8 |
| E parado (dormindo + giro) | 8,2 (5,8 + 2,4) | 8,0 (4,8 + 3,3) | 6,1 (2,7 + 3,4) |
| F na espera forçada de fence | 5,0 | 0,3 | 0,3 |
| Drenos de acquire (quantos; F parada) | 107; 15,9 ms | 104; 15,7 ms | 28; 7,0 ms |
| Suspensões | 7,1 | 29,3 | 20,4 |
| Corte e leitura de lista (quantos; F parada) | 23; 1,5 ms | 38; 1,7 ms | 71; 10,5 ms |
| F no caminho de listas | 2,8 ms | 1,2 ms | 6,4 ms |

- **O SL-2 fez o que devia e a espera mudou de lugar:** a espera forçada foi a zero (767 puladas por segundo), mas cada
  release atrás do fence leva 562 µs para pousar (1.788 por segundo) e os canais passam a suspender quatro vezes mais.
- **SL-3 e SL-4 também fizeram o que deviam:** os drenos de acquire caem de 104 para 28 por quadro (413 acquires de
  igualdade por segundo respondidos sem dreno; 970 atendidos por release na fila; 7.088 sinais de QMD valorados por
  segundo, `mispredicted` 0 na janela). **E a espera mudou de lugar de novo:** com a F correndo solta, ela bate nas listas
  escritas pela GPU, 71 vezes por quadro e 10,5 ms parada, contra 23 e 1,5 ms.
- **A Base é limitada pelo E:** o quadro é E ocupado mais E parado. Com tudo ligado sobram 6,1 ms de E parado; mesmo
  zerando, o quadro com stats fica em ~30 ms. O ganho que restava nas esperas era de no máximo 8 ms, e 2 vieram.
- **O que os números apontam:** (1) as listas são a espera que sobrou na F (o tipo draw do SL-5 não foi feito e o modo
  `indirect` de hoje não mexe nisso); (2) depois, só o trabalho do E (23,3 ms na CPU mais ~4 ms bloqueado dentro do
  trabalho) separa a Base da referência sem render thread (23,0 ms num quadro de 24,4).
- **Sobre "sem thread, 20 contra 41":** os 20 FPS daqui são com o split inteiro desligado (`EDEN_GPU_SPLIT=0`, uma thread
  só); os 41 do Fritchii são com Frente e Trás separadas e só o render thread desligado. O par comparável é 28 contra 41.

### 32.158 SL-5, tipo draw, entregue por subagente e junto no `dev` (planejador, 2026-11-23; `9beddfdb` a `655fe485`; relato, não medido em jogo)

- **Levado sem leitura de volta em `gpu_written_lists=indirect`:** a chamada de macro 3D de duas palavras (0xe62) que só
  move as duas para a contagem e o primeiro vértice. A Frente põe marcadores (`Maxwell3D::FrontTakeListDraw`,
  `DmaPusher::CarryDrawEntry`); a trás copia as palavras para o slot, monta o comando de draw (contagem, 1, primeiro, 0)
  e desenha com `vkCmdDrawIndirect` (`RasterizerVulkan::DrawCarried`). Sem dreno de corte, espera da cópia nem `Finish`.
- **Cai no caminho antigo, contado por motivo:** instanciado ou instância base diferente de zero, quads, transform
  feedback, pipeline de mesh, leitura do parâmetro por outra macro, `macro_on_back`. Com `render_thread=on` o draw é
  emprestado, não postado. Um corte de render pass por draw levado.
- **Risco declarado pelo codador:** com marcadores, a checagem de pipeline assíncrono vê uma contagem enorme e pode pular
  um draw durante a compilação de shader (hipótese).
- **Conferido pelo planejador na junção:** `msvc-check` contra `60b347c1`, 17 arquivos, 0 achados; `frame-stats-harness`
  `o2` 508 casos; `back-stats-harness`. Relato: `gpu-written-lists-harness` 98 casos, 21 mutantes mortos;
  `command-list-harness`; `policy-harness`. Sem teste do caminho Vulkan nem partida.
- **Para medir, numa rodada só, quando o usuário quiser:** Base com as cinco políticas contra o controle; olhar grama e
  vegetação (foi onde o draw indireto antigo do Fritchii falhou).

### 32.159 Alvo do Combo: E em ~17 ms e R em ~16 ms; o que ainda está do lado do E (planejador, 2026-11-23; perfil `100521`, de antes da camada 2)

- **Alvo (usuário, 2026-11-23):** a divisão do Fritchii, E 16,7 e R 16,6 ms. A soma daqui já é a mesma (E ~22 + R ~11 =
  33 ms): trata-se de mudar de lado ~5 ms por quadro, não de acelerar o código.
- **Onde estão os ~22 ms do E no Combo (medido, por quadro; a camada 2 já mexeu em parte):** `TryPostDraw` 10,9 ms (a
  metade de buffers de `ConfigureSplitImpl` ~5,8; captura de handles ~1,5; `RenderViewState::Fill` e `Pack` ~1,8; o
  resto, pipeline e registradores); compute 4,0 ms (`DispatchCompute` 1,7 e upload inline 1,7); resto do `Maxwell3D`
  ~4,8 ms. Fora do trabalho: giro do laço 3,6 ms e `Park` esperando o R 1,5 ms.
- **O que pode mudar de lado (hipótese):** o dispatch de compute e o upload inline postados ao R (o C2-5 de 32.136, que o
  codador recusou sem desenho: pede o retrato do estado do compute e a ordem do cache de buffers entre E e R), ~3,4 ms;
  o resíduo de captura e de empacotamento, 1,5 a 3 ms. A metade de buffers do draw fica no E, como na referência.
- **Condições para virar quadro:** a F cabe em ~17 ms sem esperas (as políticas SL servem aqui) e E e R deixam de se
  esperar (`Park`, `CatchUpRender` em upload, compute e leitura de lista).
- **Antes de desenhar:** um perfil de CPU do Combo no build atual diria quanto a camada 2 já tirou; sem ele os números
  acima são de antes dela. Não pedido ao usuário agora.

### 32.162 Onde está o trabalho do E na Base, pelo perfil sem stats, e o lote de cortes (planejador, 2026-11-23; perfil `095547`, `99a68c06`; levantamento por subagente, tabelas conferidas contra `critical-path-study.md` 8.2)

Medido numa partida, amostragem de 1 ms, 12.211 amostras da `GPUBack` em 16,3 s; ruído ~±0,1 ms por balde. O JSON poda
a árvore em 0,5% da thread: metade do tempo próprio está em folhas podadas e entra no balde do pai.

- **E na Base: 27,1 ms de CPU por quadro, dos quais 3,2 são giro do laço** (`GpuSplit::BackLoopImpl` em `Pause`: espera,
  não trabalho). Trabalho de verdade ~23,8 ms: preparar draw 12,6 (buffers 3,3; texturas e views 3,1; uniformes 1,6;
  pipeline 0,8; descritores 0,8; clear 0,7; resto 2,2), registradores e macros 3,6, compute 3,2, query e sync 2,2,
  alocação e cópia 1,6, gravação Vulkan 0,2. Nenhuma função passa de 1,0 ms de tempo próprio.
- **Combo:** E com registradores 4,4, draw 10,1 (3,4 são captura e empacotamento para o R), compute 3,7, giro 3,7,
  `Park` 1,3. **R: 10,3 ms de giro em ~21 de CPU**, draw 7,9.
- **Candidatos parados, conferidos no código** (teto no E; "realista" é hipótese): **P-4, escritas de macro em bloco**
  (`GpuSplit::MacroWrite` ainda manda uma entrada por escrita): teto 2,9, realista 1,0 a 1,5. E7 (LRU de imagem) 0,3 a
  0,5. DT 0,2 a 0,4. CQ3 0,1 a 0,2. FA 0,1 a 0,3: **retirada** da premissa de ~2% de 2026-11-15 (nenhum nó de alocação
  passa de 0,5% no E). CQ1, E1 a E6: feitos ou invisíveis.
- **Fora da lista:** contadores de query por draw (`ProcessQueryGet` 1,0, `StartCounter` 0,4 chamado em todo draw,
  `SyncWrites` 0,3 com dois `std::vector` por pacote): realista 0,4 a 0,8. `RasterizerVulkan::FlushRegion` em toda
  leitura de memória de macro (duas travas): 0,2 a 0,3. `GpuToCpuAddress` 0,6 e `TouchBuffer` 0,4, pulverizados: 0,3 a
  0,5. Imagem criada por quadro no `Clear`: 0,2 a 0,4 (causa em hipótese). Cópia de UBO por draw 1,8: o `keep` já não rendeu.
- **Leitura.** A soma central é ~2 ms por quadro e a otimista ~3,5: nenhum item passa sozinho do ruído de uma partida
  (1,5 ms). Entram como lote, medido pelo perfil e por uma partida do conjunto; o P-4 primeiro, por ser o maior e por
  cortar também entradas enviadas pela Frente.
- **O que derrubaria:** o quadro não acompanhar o corte (o E já espera a Frente ~9 a 12 ms por quadro, giro incluído:
  cortar trabalho do E pode só virar mais espera).


<!-- moved from docs/draw-path-plan.md -->

### 32.167 A divisão entre Trás e Render volta à mesa; QR-1 entregue (planejador, 2026-11-24; ETLs em `docs/logs/2026-11-23-cv-40bfb48/`; QR-1 `eaf8fa02`..`a5afd98a`, merge `30a517d3`)

**Retirada de 32.160, parte 1** ("a divisão do draw já é igual à da referência; mover trabalho do E para o R é artefato
de contabilidade"). Era leitura de código, sem medida por thread. Medido agora, ms por quadro: Fritchii v6.2 na CPU,
frente 15,5, trás 15,3, render 16,0, e dormindo 1,0, 2,2 e 1,5; nós com `combo-sl`, na CPU 21,3, 28,2 e 19,9, com a trás
em 24 a 25 de trabalho e a render em ~10 (overlay). **São duas coisas ao mesmo tempo, espera e divisão; o BAL só mexeu
na espera e empatou (32.166).** O alvo de 32.159 (trás ~17, render ~16) volta a valer.

**Espera: QR-1, `qmd_read` (`entregue`, desligado, sem build do Windows).** Pilha medida do sono da trás (~7 por quadro,
~5 ms): `KeplerCompute::ProcessNativeMethod` no `0x107` grava o QMD inline com `AccelerateInlineToMemory` e o relê pelo
caminho coerente, que baixa da GPU com `Scheduler::Finish`. Modos: `flush` (padrão), `inline` (essa releitura vem dos
registradores; exato por construção), `direct` (mais as outras leituras sem flush; relaxado), `verify` (compara por
escopo). Linha `QMD reads (qmd_read, QR-1)`. Perfis `qmdi`, `qmd`, `qmdv`.

**Divisão: comparar por função, com nomes.** As amostras do `fritchii.exe` saem como endereço na nuvem; a conversão roda
no Windows com os PDBs (`tools/diagsession-json` aceita o `.etl` do kernel: testado aqui sem símbolos, 17.239 amostras
em 2,1 s). **Marca de decisão, antes de medir:** a lista tem de explicar pelo menos ~6 ms da diferença da trás; se as
primeiras linhas não chegarem a isso, a diferença é de configuração (o modo LEAN e a busca de pipeline na trás, lá) e
testa-se a configuração direto, sem mais desenho.

**Primeiro candidato, sem código:** `macro_on_back=on` (padrão) roda as macros 3D na trás e ainda bloqueia o tipo draw
do SL-5 (`Maxwell3D::FrontTakeListDraw`, saída `MacroOnBack`). Teste: `combo-sl` contra `combo-sl mob0`, lido no overlay
por thread. Ressalva: a Frente passa a carregar esse trabalho e pode virar ela o limite; `macro_on_back=on` valeu −3,2 ms
quando entrou, sem a render ligada.

### 32.168 A trás do Fritchii v6.2 por função (planejador, 2026-11-24; ETL do usuário, 2,1 s, 120 quadros; símbolos do PDB público da v6.2, 4.819 amostras resolvidas e 4 não; `docs/logs/2026-11-23-cv-40bfb48/anexo-perfil-por-funcao-fritchii-v62.txt`)

Amostragem de 1 ms; ~1.850 amostras por thread, então ±0,1 ms por linha. Tempo inclusivo, ms por quadro de 17,5 ms.

| Thread dele | Na CPU | O que faz |
| --- | --- | --- |
| Trás | 15,4 | `GpuSplit::Execute` 14,0: `Maxwell3D::CallMethod` 9,2, do qual `RasterizerVulkan::Draw` 7,9 (`OneFollowerDraw::FillRing` 6,6, `MemStage::FillDrawHere` 5,3); compute 1,9 (`NativeQmdScheduler::Signal` 1,8); `ApplyPairs` 0,5 e `CallConstBufferWords` 0,5; giro do laço ~1,0 |
| Render | 16,0 | `RenderMain` 15,1, mas `PlayDraw` só 4,7 (`PrepareDraw` 4,4), clears e queries ~2: **o resto, ~7 a 8 ms, é giro** |
| Frente | 15,1 | `DmaPusher::Step` 12,2: `FrontCallMultiMethod` 6,0, **macros na Frente** (`FrontRunMacroFeatures` 3,1), `FrontDmaRead` 3,0, `GpuSplit::WaitFor` 2,5 |

- **A render deles não trabalha mais que a nossa** (~7 a 8 ms contra ~10): "render 15,8" no overlay deles é CPU com giro.
  **A diferença é a trás: ~14,4 ms de trabalho lá contra 24 a 25 aqui.**
- **Contra os nossos baldes do Combo (32.162, perfil `100521`, build antigo, de antes da camada 2):** draw 10,1 aqui contra
  7,9 lá; registradores e macros 4,4 contra ~2 (lá as macros 3D rodam na Frente); compute 3,7 contra 1,9; mais `Park` 1,3
  e query, sync e alocação (~4) aqui. Os três primeiros somam ~6,4 ms: **passa a marca de decisão de 32.167**, com a
  ressalva de que o nosso lado é de um build antigo. Falta o nosso ETL de hoje com símbolos para fechar a tabela.
- **Não é uma função só:** a diferença está espalhada por draw, registradores e compute, como em 32.162.
- **Há código por título lá:** `OotMacros::Detail::E02` e `OotFrontContext` na Frente (macros do Ocarina compiladas à mão).
  Não se copia (`AGENTS.md` 4); o que vale é a forma geral, as macros na Frente.
- **Reforça o teste `mob0`** (`macro_on_back=off`) de 32.167.


### 32.169 Leitura da rodada de 32.167: `inline` empata, `mob0` piora, e a releitura do QMD baixa a página, não o QMD (planejador, 2026-11-24; `aece14ca`, `Release` em todos os `.info`; `docs/logs/2026-11-24-qr1-aece14c/`; uma partida por braço, Ocarina na sacada)

Overlay por thread, ms por quadro, trabalho (+giro):

| Braço | Quadro | Frente | Trás | Render |
| --- | --- | --- | --- | --- |
| `combo-sl`, controle de ontem (`eda23223`, 32.166) | 37,6 | 15,3 (+8,0) | 25,1 (+3,8) | 10,9 (+10,6) |
| `combo-sl` de hoje (`070857`), **sob captura do Concurrency Visualizer** | 37,0 a 41,7 | 13,4 a 16,2 | 23,4 a 26,1 | 9,6 a 10,7 |
| `combo-sl qmdi` (`070033`) | 37,2 | 14,5 (+7,5) | 24,4 (+4,2) | 10,0 (+10,2) |
| `combo-sl mob0` (`070255`; `065725` igual) | 47,6 a 55,5 | 15,3 (+10,8) | 24,1 (+5,4) | 10,5 (+15,0) |
| `medio combo-sl qmdv` (`070456`) | 38,9 | 13,9 (+7,8) | 24,5 (+3,8) | 10,9 (+10,0) |

- **`qmd_read=inline`: não foi demonstrado ganho** (37,2 contra 37,6 de ontem; o controle de hoje rodou sob captura e não
  serve de par). A trás fica fora da CPU o mesmo tanto (~8,6 ms por quadro nos dois).
- **`verify`: zero diferenças nos dois escopos**, 21 janelas, ~7.300 leituras/s no inline e ~1.180/s no outro. E **a
  região lida nunca está marcada como escrita pela GPU (0/s nos dois)**, com `Finish` a 290/s e 185 ms/s (~7 ms por
  quadro) na mesma partida.
- **Por quê (verificado no código):** `MemoryManager::ReadBlock` chama `FlushRegion`, e o download do cache de buffers
  anda por página de 4 KiB (`MemoryTracker::ForEachDownloadRangeAndClear`, `word_manager.h`); `DownloadBufferMemory`
  baixa todo intervalo escrito pela GPU nessas páginas. O contador pergunta pelos 256 bytes exatos
  (`IsRegionGpuModified`). **A releitura paga o download dos vizinhos de página, nunca do QMD.**
- **Hipótese para o empate do `inline`:** a página segue suja e a leitura seguinte do outro escopo (ainda com flush)
  paga o mesmo `Finish`. Sem contagem de `Finish` no braço `qmdi` (rodou sem stats), é hipótese. **Decide o `direct`**
  (`qmd`), liberado pelo `verify` zerado: com ele, `Finish` tem de cair; se ficar em ~290/s, vem de outro leitor e o
  QR-1 sai. Se render, a forma a promover é exata e geral: não baixar quando os bytes pedidos não estão no conjunto
  escrito pela GPU.
- **`macro_on_back=off` no Combo: +10 a +18 ms, descartado.** O trabalho da trás não cai (24,1 contra 24,4) e o da Frente
  sobe 0,8: executar as macros custa menos de 1 ms; os "registradores e macros 4,4" de 32.168 são aplicar as escritas,
  que ficam na trás de qualquer forma. O que sobe é giro (frente +3,3, render +4,8). Macros na Frente, na forma de hoje,
  não é a divisão que falta.
- **Captura nova para o perfil por função:** `vibeden_2026-11-24_070836` (kernel 99 MB), de `combo-sl` neste build. O
  usuário não conseguiu converter no Windows (sem a mensagem de erro); o PDB de `aece14ca` vale enquanto não houver
  outro `all`.

### 32.170 Leitura da rodada de 32.169: `inline` zera o `Finish` sozinho e o quadro não muda; a espera foi para a Frente (planejador, 2026-11-24; `aece14ca`, `Release` nos quatro `.info`; `docs/logs/2026-11-24-qr1-aece14c/`; uma partida por braço)

| Braço | Quadro (overlay) | `Finish` da trás | Trás ociosa | Frente dormindo em canal suspenso | Submits |
| --- | --- | --- | --- | --- | --- |
| `combo-sl` (`073052`) | 38,0 ms médio (janelas de 33,3 a 38,5) | sem stats | | | |
| `combo-sl qmd` (`073237`) | 36,5 ms médio (35,7 a 40,0) | sem stats | | | |
| `medio combo-sl qmdv` (`070456`, 32.169) | 38,9 | 285/s, 194 ms/s | 10,4% | 56 ms/s | 1.727/s |
| `medio combo-sl qmdi` (`073405`) | 34,5 a 35,7 | 0,5 a 2/s | 26,3% | 207 ms/s | 1.326/s |
| `medio combo-sl qmd` (`073538`) | 37,0 a 38,5 | 0,5 a 3/s | 27,4% | 223 ms/s | 1.249/s |

- **Retirada da hipótese de 32.169** ("com `inline`, a leitura do outro escopo paga o mesmo `Finish`"): o `inline` sozinho leva
  o `Finish` de ~290/s a ~1/s. O `direct` não acrescenta nada medido; o modo relaxado não é preciso.
- **Não foi demonstrado ganho de quadro** (36,5 contra 38,0 ms, com janelas que variam 5 ms dentro de uma partida). **A
  espera mudou de lugar pela terceira vez** (32.157): a trás deixou de dormir no `Finish` e passou a ficar ociosa; a Frente
  passou a dormir ~8 ms por quadro em canal suspenso, à espera do release que o SL-2 pousa atrás de um fence
  (`Release landing (SL-2)`: 1.748 releases/s atrás de fence próprio, **1,33 ms em média do release ao pouso**; 587
  acquires nativos suspensos por segundo). Antes, o `Finish` da trás adiantava esses pousos de carona.
- **Ninguém está saturado:** Frente 54% ocupada, 24% esperando dreno, 22% dormindo em canal suspenso; trás 73% ocupada.
  O quadro é a cadeia Frente → trás → GPU → Frente, ~22 voltas por quadro.
- **Próximo teste, sem código (hipótese):** com o `Finish` fora, o pouso `at-once` (padrão; o release pousa quando a trás
  o roda) deixa de ter espera de GPU no caminho. Braços: `pin combo ind qmdi` e `pin combo ind sl134 qmdi` (SL-1, 3 e 4
  sem o SL-2) contra `combo-sl qmdi`. Derruba: quadro igual com a Frente esperando dreno no lugar do canal suspenso.
- **QR-1 fica no `dev`, desligado, até esse teste**: sozinho não rende, mas é a condição dele. Os perfis `qmd`, `qmdv` e
  `mob0` saíram do script.

### 32.172 O par de 32.170 (ajuste 1 da outra sessão): sem o pouso `fenced` do SL-2 o quadro cai ~1 ms (2026-11-24; `52a8d3af`, `Release`; `docs/logs/2026-11-24-par-sl134-52a8d3a/`; duas partidas por braço, alternadas, dirigidas pelo agente pelo servidor de depuração, `debug-server.md`)

Ocarina na sacada, câmera erguida até o ponto de FPS mais baixo (direcional direito para cima 8 e 3 quadros a partir da
vista do load; mesma vista dos prints arquivados de `824fb44`), sem stats. Medida: `frame_times` de 60 s (intervalo
entre presents do vi2), 5 s depois de parar a câmera. **Não se compara em absoluto** com o overlay das rodadas
anteriores (outra grandeza e outra vista; 32.170 deu 38,0 ms no overlay para `combo-sl`).

| Braço | Partidas (ordem) | Média | p50 | p99 | Máximo |
| --- | --- | --- | --- | --- | --- |
| `combo-sl qmdi` | 1 e 3 | 42,6 e 43,2 ms | 42,4 e 43,0 | 49,0 e 49,0 | 56 e 64 |
| `pin combo ind sl134 qmdi` | 2 e 4 | 42,1 e 41,8 ms | 41,9 e 41,5 | 48,8 e 48,9 | **154 e 165** |

- **Medido:** sem o SL-2 o quadro fica ~1,0 ms menor (42,9 contra 41,9 ms de média dos braços; 2,3%), nos dois pares
  (0,55 e 1,39 ms). O ruído dentro do braço é de 0,3 a 0,6 ms: a diferença é real, mas pequena.
- **Novo sem o SL-2:** um engasgo de ~150 ms por minuto, nas duas partidas; com o SL-2 o máximo fica em 64 ms. Hipótese
  sem evidência sobre a causa.
- **Não se sabe para onde foi a espera:** os braços `medio` de 32.170 (`Finish`, canal suspenso, drenos) não rodaram. O
  critério de derrubada de 32.170 (quadro igual, com a Frente esperando dreno) não foi testado; o quadro não ficou igual.
- **O que derrubaria:** um terceiro par na mesma sessão invertendo a ordem e sem a diferença.


<!-- moved from docs/draw-path-plan.md -->

### 32.173 Os braços `medio` do par: sem o SL-2 a Frente deixa de dormir em canal suspenso e passa a esperar no dreno de acquire nativo (2026-11-24; `52a8d3af`; mesma pasta de logs; uma partida por braço, mesma vista e roteiro de 32.172)

Média dos 5 últimos relatórios da cena (sem o derradeiro); ms de espera da Frente por segundo de relógio.

| | `medio combo-sl qmdi` (`205307`) | `medio pin combo ind sl134 qmdi` (`205534`) |
| --- | --- | --- |
| Quadro (`FrameStats`, médio) | 42,8 ms | 41,8 ms |
| Frente dormindo em canal suspenso | 238 ms/s | **0** |
| Dreno: acquire nativo | 6 ms/s | **82 ms/s** |
| Dreno: acquire de semáforo | 195 ms/s | 186 ms/s |
| Dreno: corte de lista | 113 ms/s | 96 ms/s |
| Dreno: lista escrita pela GPU | 78 ms/s | 6 ms/s |
| Espera forçada de fence no acquire (`Forced fence wait tail`) | 0 | **247 ms/s** (111/s, 2,2 ms cada) |
| Trás ociosa | 28,4% | 29,6% |
| `Finish` da trás | ~1/s | 0 |
| Submits | 1.195/s | 842/s |
| Giro: Frente / trás / render (% do quadro) | 18,3 / 10,3 / 26,5 | 12,3 / 7,0 / 25,7 |
| `[ThreadBudget]`: Frente / trás / render (ms) | ~16 / ~28,5 / ~12 | ~16 / ~26,6 / ~12 |

- **Medido (uma partida por braço):** sem o SL-2 somem os 238 ms/s de sono em canal suspenso; o dreno de acquire
  nativo sobe 76 ms/s; o da lista escrita pela GPU cai 72; os submits caem 30%; a trás trabalha ~2 ms a menos por
  quadro. O quadro cai 1 ms (32.172).
- **O critério de derrubada de 32.170 bateu em parte:** a espera da Frente mudou de lugar pela quarta vez (agora o
  acquire nativo), e o quadro quase não mudou. A soma das esperas medidas caiu, mas a cadeia segue com a Frente
  esperando a GPU em 360 ms/s de drenos: o que limita é a ida e volta Frente → trás → GPU, não um ponto só.
- **O engasgo sem o SL-2 é a Frente sem comando do jogo (planejador, 2026-11-25; `205534`, uma partida):** na janela
  seguinte à do quadro de 168,7 ms, `front waiting for guest submissions` marca 33,4 ms/s, ~134 ms em 4 s, o excesso do
  quadro; nas vizinhas, 0,5 a 3,4 ms/s, e com o SL-2 é 0 em todas. Frente, trás e GPU ficaram ociosas: quem parou foi
  o jogo. **Hipótese:** ele esperava algo que o emulador lhe deve (syncpoint ou evento de fence) e que só chegou por
  tempo esgotado. Sem compilação de shader nem `Finish` relevante no trecho.
- **Correção (2026-11-25, apontada por outra sessão e conferida no log e no código):** a tabela omitia a espera
  forçada. Sem o SL-2, `puller.cpp` volta a chamar `ForceFencesForAcquire` (`force_at_acquire && !ReleaseLandingFenced()`):
  247 ms/s de espera de GPU no lugar dos 238 do canal suspenso. **O braço `sl134` nunca rodou sem espera de GPU**, e a
  trás fica ~29% ociosa nos dois. Falta o teto: `pin combo ind sl134 qmdi` com `native_acquire_fences=idle` (quebra o
  brilho; só teto). Se o quadro cair 8 a 10 ms e a trás saturar, a espera volta à frente dos passos de 32.174.

### 32.174 Ordem aprovada: tirar trabalho da trás em três passos, a espera por último (usuário, 2026-11-25; proposta trazida pelo usuário, parecer do planejador; substitui a ordem de 32.171)

**Por quê:** quatro rodadas atacando a espera (SL, BAL, QR-1, o par sem o SL-2) só a mudaram de lugar (32.157, 32.170,
32.173). A trás é a thread que limita e o custo de cada drenagem cresce com a fila dela (relato da proposta: 163, 40 e
11 µs por drenagem conforme a fila encolhe; não conferido aqui). **Meta (hipótese):** quadro de 37 para 20 a 24 ms, com a
trás de ~24 para 15 a 16 ms de trabalho e de ~8,6 para ~2 ms parada.

| Passo | O quê | Tira da trás (perfil de 32.171) | Passa ao próximo quando |
| --- | --- | --- | --- |
| 1 | Queries, reports, resets de contador e criação de fence fora da trás (para a render) ou baratos; inclui agrupar o fence por release do SL-2 (`SignalFenceBehind`) | ~3 ms | trabalho da trás −2,5 ms ou mais; balde de query da trás ≤ 0,5 ms no perfil |
| 2 | Menos escrita chegando à trás: (a) filtrar na Frente a escrita que repete o valor presente; escrita de uniforme, registrador e macro mais barata; (b) upload inline fora da trás | ~3 ms | trás −2,5 ms ou mais |
| 3 | Preparo do draw numa passada: vista para a render, captura de handles e busca de pipeline juntos | ~2 ms | trás em 16 a 17 ms de trabalho |
| 4 | O revezamento Frente e trás: cortes de lista (SL-5 de draw com `macro_on_back=on`) e drenagens de acquire só até a posição do release | trás parada de ~8,6 para ~2 ms | quadro ≤ 24 ms |

- **Base fixa: `combo-sl` com `qmd_read=inline`.** O par de 32.172 mediu a base sem o SL-2: ~1 ms a menos, com um
  engasgo de ~150 ms por minuto sem causa; não paga a troca. O `inline` é exato e fica.
- **Medida de cada passo, um passo por build:** duas partidas por braço, alternadas, sem stats (roteiro e vista de
  32.172, `debug-server.md`); e um perfil por função, convertido antes do `all` seguinte (o PDB tem de ser o do build
  medido), para conferir que o balde certo encolheu.
- **Derruba a ordem:** um passo que tira 2,5 ms ou mais do trabalho da trás sem o quadro cair. Então o passo 4 sobe.
- **Vigiar a render** (ajuste do planejador): ela gira 9,75 ms, mas toca os draws em 8,9 contra 4,7 lá, e os passos 1 e
  2 jogam trabalho nela. Giro da render abaixo de ~3 ms: o corte seguinte é nela.
- **O passo 2 mede (a) e (b) separados, (a) primeiro** (ajuste do planejador): o filtro é localizado; o upload inline
  mexe no dono da escrita e na ordem com o compute que a lê.
- **Fora até o passo 4:** política nova de sincronização, PGO e compilador, `macro_on_back=off`, `qmd_read=direct`.
- **Da referência, a forma:** o código por título dela não entra (`AGENTS.md` 4).
- **Classe:** cada passo entra como experimento atrás de política, desligado (`AGENTS.md` 4.1); promoção com desenho e
  revisão depois da medida.

