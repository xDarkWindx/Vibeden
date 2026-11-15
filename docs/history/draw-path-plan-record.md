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

