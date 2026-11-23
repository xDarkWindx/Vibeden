# Registro de `l4-policy-design.md`

Seções movidas de `docs/l4-policy-design.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/l4-policy-design.md -->

## 2. O que existe hoje (verificado em `ce2bac0`)

Leituras de `EDEN_*` no código de produção (`getenv`):

| Variável | Onde | Natureza provável (o desenho confirma) |
| --- | --- | --- |
| `EDEN_DIRTY_GRAIN` | `core/gpu_dirty_memory_manager.h` | política (`held_write_grain`); resolvedor de três estados já existe |
| `EDEN_HELD_WRITE_MERGE` | `video_core/held_write_merge.h` | política (junção das escritas seguradas) |
| `EDEN_GPU_SPLIT` | `video_core/gpu_split.cpp` | política (`split`); muda em fronteira de execução (`MaybeStart`) |
| `EDEN_GPU_HIGH_PARTS` | `video_core/accuracy_parts.h` | partes do nível High; interage com `gpu_accuracy` (dinâmico) |
| `EDEN_NX2_MACRO_REFRESH` | `video_core/accuracy_parts.h` | política opt-in (`macro_params`) |
| `EDEN_FLUSH_DRAWS` | `renderer_vulkan/vk_rasterizer.cpp` | política numérica, padrão por classe de título |
| `EDEN_MME_JIT` | `video_core/gpu_split.cpp`, `macro_turing_jit.h` | política (interpretador ou JIT) |
| `EDEN_NATIVE_FRONTEND` | `shader_recompiler/frontend/ampere/translate.cpp` | política (frontend de shaders) |
| `EDEN_INLINE_DEFER` | `renderer_vulkan/vk_rasterizer.cpp` | experimento |
| `EDEN_NX2_RESETFIX` | `renderer_vulkan/vk_rasterizer.cpp` | a confirmar |
| `EDEN_NX2_VDEC_EOS_RELEASE_NOW` | `core/hle/service/am/service/native_video_decoder.cpp` | a confirmar |
| `EDEN_NO_HEAP_REUSE` | `texture_cache/compact_texture_table.h` | ferramenta de investigação |
| `EDEN_CPU_WRITE_PAGES` | `core/memory.cpp` | experimento **rejeitado** (`env-switches.md`); **removido** em `eb1ebc0` (2026-11-09) |
| `EDEN_BACK_THREAD_STATS`, `EDEN_TEXTURE_TABLE_STATS`, `EDEN_LIST_DIAG*` | vários | diagnóstico, não política |
| `EDEN_WINDOW_TITLE` | frontend SDL | interno do frontend |

Também é escolha efetiva, mas vem das configurações do usuário, não do ambiente: `gpu_accuracy` (High desliga o split e
liga as partes de `accuracy_parts.h`), `disable_buffer_reorder` e as demais de `Settings`. Os efeitos do nível High estão
listados em `architecture-plan.md` 3.5.

Fronteiras já conhecidas (`implementation-plan-audit.md` A7): `SessionHeldWriteGrain` e `SessionHeldWriteMerge` são fixos
por processo; `HighAccuracyPartsMask` é estático, mas o nível High é consultado a cada uso; `GpuSplit::MaybeStart` checa o
nível e pode parar e reiniciar o split.

## 3. O que o desenho decide

1. **Inventário completo:** cada chave acima, mais as de `Settings` que selecionam comportamento de GPU e memória. Para
   cada uma: natureza (política, experimento, diagnóstico, interna); modos que **existem de fato**; padrão (inclusive o que
   depende da classe de título, como `EDEN_FLUSH_DRAWS`); quando é lida; quem consome; e em que fronteira pode mudar
   (processo, partida, ponto quiescente, a cada uso).
2. **O recorte mínimo:**
   - o que entra agora: no mínimo `held_write_grain`, com `EDEN_DIRTY_GRAIN` como apelido (`architecture-plan.md` 5.1);
   - o que fica para depois, com o motivo.

   Um critério possível para entrar agora: escolhas já fixas por processo ou por partida, cujo consumo dá para trocar sem
   mexer em fronteira de execução. O nível `gpu_accuracy` e o split **não entram como migração** se exigirem redesenhar
   fronteiras. Se não entrarem, aparecem no resumo efetivo como leitura.
3. **O registro:** nome estável; modos implementados; padrão; classificação (compatibilidade, experimental, garantia
   validada); restrições entre modos; fronteira.
4. **A resolução:** preset, `EDEN_POLICY`, apelidos e `Settings`, com precedência explícita e testada.
   - Reaproveite o padrão de três estados já validado (ausência, valor válido, erro que desliga ou falha visível), do
     `ResolveHeldWriteGrain` e de `list-diag-design.md` 12.2. Não nasce um segundo parser com outra semântica.
   - Opção desconhecida, modo inexistente ou combinação não suportada: erro claro, no nível certo (`AGENTS.md` 5.1).
     Nunca é ignorada, nem aplicada pela metade.
5. **O consumo:** campos tipados, resolvidos fora do caminho quente. Nada de busca por string, nem mapa por draw. Diga o
   que muda em cada consumidor migrado e prove que o valor efetivo é o mesmo de hoje.
6. **A observação:** a linha (ou bloco) de configuração efetiva, onde é emitida, em que nível e como o `vibeden.ps1`/`.info`
   a encontra. Saber o modo ativo não exige contador por uso.
7. **Testes no harness:**
   - resolução (precedência, apelido contra `EDEN_POLICY`, erro, combinação proibida);
   - equivalência do preset com os valores de hoje, para cada política migrada;
   - duas partidas no mesmo processo, quando a fronteira for por partida;
   - cada teste falha sem o código correspondente (`AGENTS.md` 5.3), com mutações.
8. **Validação no Windows:** sem variável, o log mostra o preset e o comportamento é o de hoje. Com
   `EDEN_POLICY=held_write_grain=legacy-64`, o efeito é igual ao de `EDEN_DIRTY_GRAIN=64`. Com uma opção inválida, o erro
   aparece. A/B do caminho comum (`dev` antes contra depois, FE, tempo da trás por draw), porque o consumo troca de fonte.
9. **Destino das chaves:** cada chave temporária ganha destino registrado (`AGENTS.md` 5.7). O `EDEN_CPU_WRITE_PAGES`
   rejeitado é removido ou fica marcado como rejeitado. Os apelidos têm data ou condição de saída.

**Não faz:** mudar padrão de comportamento; aposentar `EDEN_GPU_HIGH_PARTS` ou redefinir o preset `accurate` (só depois de
mapear todos os efeitos do High, `architecture-plan.md` 3.5); a L5; o roteiro do agente (é documentação; o planejador o
escreve depois do registro existir).

## 4. Leitura para o codador

`AGENTS.md`; `docs/handoff-coder.md`; `architecture-plan.md` 3.5 e 5.1; `implementation-plan-audit.md` A7; `env-switches.md`;
`list-diag-design.md` 12.2 (o resolvedor de configuração de três estados); `core/gpu_dirty_memory_manager.h`
(`ResolveHeldWriteGrain`, `SessionHeldWriteGrain`).

### 5.1 O que o código faz hoje (verificado)

- **Dezenove** chamadas a `getenv` de `EDEN_*` em código de produção (fora de testes), de **quinze** variáveis, mais o resolvedor próprio do diagnóstico (`video_core/list_diag/config.h`, `list-diag-design.md` 12.2).
  `EDEN_NATIVE_AMPERE_KEYS` (`video_core/shader_environment.cpp:569`) e `EDEN_CORE_SPREAD` (`core/hardware_properties.h:57`) são **só comentário**: nada as lê.
  `EDEN_NATIVE_SHADER_FIXTURES`, `_SPIRV_CHECK`, `_DESCRIPTOR_REPORT` e `_ARITHMETIC_REPORT` só existem em `tests/video_core/native_shader.cpp`.
- Cada uma resolve a seu modo, e **seis** caem em silêncio num padrão quando o valor é inválido (`AGENTS.md` 5.1): `EDEN_GPU_SPLIT` com um caractere que não é `0`/`1`/`2` desliga o split sem avisar
  (`gpu_split.cpp:40-46` devolve o caractere e `MaybeStart` o trata como desligado, `:70-73`); `EDEN_NATIVE_FRONTEND` desconhecido vira `lower` (`ampere/translate.cpp:26-31`);
  `EDEN_GPU_HIGH_PARTS` ilegível vira 0 (`accuracy_parts.h:25-26`, `strtoul` sem conferir o fim); `EDEN_FLUSH_DRAWS` ilegível vira o padrão (`vk_rasterizer.cpp:1334-1337`);
  `EDEN_INLINE_DEFER` fora de `1`/`2` vira 0 (`:1240-1243`); `EDEN_HELD_WRITE_MERGE` com qualquer texto que não começa por `0` liga (`held_write_merge.h:16-18`).
  O `EDEN_DIRTY_GRAIN` é a exceção: três estados e `LOG_ERROR` (`gpu_dirty_memory_manager.h:69-87`, `gpu.cpp:266-271`).
- **Duas leituras da mesma variável com cachês diferentes:** `EDEN_MME_JIT` é lida a **cada** `MaybeStart` em `gpu_split.cpp:100` e uma vez (`static`) em `macro_turing_jit.h:23-27`, com a mesma regra; hoje
  concordam por acaso (o ambiente não muda no processo). `EDEN_BACK_THREAD_STATS` também é lida em dois lugares, mas pela mesma função (`StatsEnvEnabled`, `gpu_dirty_memory_manager.h:128-130`).
- O anúncio do grão fica no `GPU::Start` (`gpu.cpp:262-271`) porque o log não existe quando o `System` é construído; o valor foi resolvido antes, no primeiro uso (`core.cpp:308` chama `SessionHeldWriteMerge()` e
  `SessionDirtyGrain()`). A linha de estatísticas repete o grão (`back_thread_stats.cpp:382-391`).

### 5.10 Validação no Windows (item 8)

Perfis novos no `vibeden.local.psd1` (exemplo em `vibeden.local.example.psd1`): `pol-default` (`EDEN_BACK_THREAD_STATS=1`), `pol-alias64` (`EDEN_DIRTY_GRAIN=64`), `pol-policy64` (`EDEN_POLICY=held_write_grain=legacy-64`),
`pol-merge0` (`EDEN_POLICY=held_write_merge=off`), `pol-aliasmerge0` (`EDEN_HELD_WRITE_MERGE=0`), `pol-conflict` (`EDEN_DIRTY_GRAIN=64` e `EDEN_POLICY=held_write_grain=grain-4`), `pol-bad` (`EDEN_POLICY=held_write_grain=grain-8`) e o `invalid8` que já existe.

| Perfil | O log tem de mostrar | Comportamento |
| --- | --- | --- |
| `pol-default` | `[Policy] effective: ... grain-4 (origin: default ...), held_write_merge=on (origin: default ...)` e a linha antiga `held_write_grain = grain-4 (origin: default ...)` **idêntica** à de antes | o de hoje |
| `pol-alias64` e `pol-policy64` | `held_write_grain=legacy-64`, origem diferente (apelido / `EDEN_POLICY`) | a linha de estatísticas diz `64 B, transformation 2048 B` nos dois, **igual** à de `EDEN_DIRTY_GRAIN=64` de antes |
| `pol-merge0` e `pol-aliasmerge0` | `held_write_merge=off` nos dois | as "Invalidation batches" sem junção (o relatório de hoje) |
| `pol-conflict` | `WARNING ... overrides EDEN_DIRTY_GRAIN=64`; vale `grain-4` | grão de 4 B |
| `pol-bad`, `invalid8` | `ERROR` com valor recebido, motivo, o aceito e `NOT applied`; `invalid8` mantém o texto de erro de hoje | grão padrão, o resto intacto |

**A/B** (`AGENTS.md` 7): `pai` = o `dev` imediatamente antes do primeiro commit de código da L4; `novo` = o commit final. FE, tempo da trás por draw (`busy` ÷ draws/s, ruído de 0,3% a 0,5%), mais FPS/p99/1% low do CSV de quadros; **uma rodada por braço** é triagem, repetir alternando
se algo for inesperado (não "sem custo": o consumo troca de fonte, mas nenhum caminho por draw é tocado; a **hipótese** é custo não mensurável). Conferir o `.info` de cada log (commit, árvore) e o `[Policy]` pelas linhas, não pelo nome do arquivo.

### 5.11 Plano de commits para o prompt de implementação (sugestão)

1. `common/policy.h` + `tests/common/policy.cpp` + `tools/policy-harness` (puro, compila e roda na nuvem), com as mutações.
2. Migração do grão (`gpu_dirty_memory_manager.h`), com o `list-diag-harness` rodando de novo.
3. Migração da junção (`held_write_merge.h`), com o D1.
4. O anúncio no `GPU::Start` e o `.info` do `vibeden.ps1` (mecânico, junto de 5.7).
5. Perfis de exemplo, `env-switches.md`, handoff.

**Não compila na nuvem** (o build do usuário é a primeira compilação): `core/core.cpp`, `video_core/gpu.cpp`, `video_core/back_thread_stats.cpp` (consumidores e anúncio). Compilam e rodam aqui: `common/policy.h`, o teste, `gpu_dirty_memory_manager.h` (pelo harness do diagnóstico). Classe: **contrato**; fluxo: este desenho revisado, depois revisão do diff e a validação de 5.10.

### 5.12 Perguntas ao revisor

1. Todo-ou-nada **por entrada** (decisão 3) ou "qualquer erro volta tudo ao padrão"? Escolhi por entrada para preservar o comportamento do `EDEN_DIRTY_GRAIN` inválido de hoje.
2. O D1 (junção estrita) é aceito? A alternativa mantém o silêncio de 5.1.
3. `common/policy.h` ou `video_core/policy.h`? A segunda faz o `core/` incluir `video_core`.
4. Classificar `grain-4` como `experimental` (é uma mitigação, sem garantia validada) está certo, apesar de ser o padrão?
5. Deixar o `split` fora da onda 1, mesmo sendo o modo fixo por processo? A onda 1 não o migra porque o estado efetivo muda (5.3).
6. Manter as linhas antigas junto do `[Policy]` por ora, ou cortar já?

### 5.13 Conferência do planejador (sobre `82ef726`, antes do revisor)

**Conferido no código (bate com o desenho):**
- a regra de hoje de `EDEN_HELD_WRITE_MERGE`, pelo primeiro caractere (`video_core/held_write_merge.h:16-18`);
- o `EDEN_GPU_SPLIT`, que só testa o primeiro caractere, e o `MaybeStart`, que trata outro valor como desligado
  (`gpu_split.cpp:40-46`, `:70-73`);
- o uso dos dois valores no `core.cpp:308-309`, antes de o log existir, e o anúncio no `GPU::Start` (`gpu.cpp:262-271`);
- as duas leituras do `EDEN_MME_JIT` (`gpu_split.cpp:100`, `macro_turing_jit.h:23-27`);
- nenhum perfil do exemplo usa um valor de `EDEN_HELD_WRITE_MERGE` que o D1 mudaria (`vibeden.local.example.psd1`).

**Pontos para o revisor decidir:**
1. **Camadas.** `HeldWriteGrain`, `HeldWriteGrainOrigin` e `ResolveHeldWriteGrain` ficam em `core/gpu_dirty_memory_manager.h`
   (`:39`, `:60`, `:69`). Pelo desenho, o registro em `common/policy.h` usa esse resolvedor como analisador do apelido, e o
   instantâneo tem um `enum class HeldWriteGrain` próprio. São duas coisas a evitar: o `common` incluir o `core`, e dois tipos
   para o mesmo grão. Uma divisão possível é a máquina genérica (gramática, três estados, precedência, `requires`, fronteira,
   texto) em `common/policy.h`, sem nenhuma política. As entradas de produção, o instantâneo tipado e o `Session()` ficariam
   num header que já pode ver o `core` e o `video_core`, por exemplo `core/policy_registry.h`. A pergunta 3 de 5.12 fica
   dentro desta.
2. **A linha `observed`** relê o ambiente das variáveis que a L4 não possui. O valor bruto pode contradizer o efeito, como
   em `EDEN_GPU_SPLIT=x`, que desliga o split em silêncio. O desenho já não afirma efeito. Proposta: deixar isso escrito na
   própria linha (por exemplo, `raw values, effect not interpreted`), para ninguém ler `EDEN_GPU_SPLIT=x` como "split x".
3. **A/B.** O consumo troca de fonte, mas nada por draw muda (5.6). Uma rodada por braço no FE como triagem, sem repetição
   alternada se não houver surpresa: é proporcional ao risco, diferente do T4.3, que mudava sincronização.
4. **`vibeden.ps1`:** a mudança do `.info` (5.7) só chega ao usuário quando ele copiar o script para `vibeden-tools`
   (`AGENTS.md` 7). A entrega precisa dizer isso, e a validação de 5.10 não depende dela, porque as linhas estão no log.

### 5.15 Resultado da onda 1 (codador, 2026-11-07)

**Implementado, aguardando revisão do diff e validação Windows de 5.10.** Base/pai do A/B:
`e4b5fd4`, imediatamente anterior ao primeiro código L4. O branch da sessão é `work`, partido
de `origin/dev`. **Publicação bloqueada no fetch final:** `origin/dev` avançou de `e4b5fd4`
para `12c3db1` durante a implementação e divergiu de `work`. Conforme `AGENTS.md` 3, não foi
feito merge, rebase nem push: os commits desta entrega permanecem no branch local `work`.
Nenhum padrão foi alterado. D1 e D2 abaixo são os desvios delimitados pela revisão 5.14.

#### 5.15.1 Código e contrato

- `d00ff60`: máquina pura em `src/common/policy.h`, folha `core/held_write_policy.h`, registro
  `core/policy_registry.h`, oráculo e harness. A extração da folha antecede a troca da fonte
  do gerenciador; só existe um enum semântico de grão em produção, `Core::DirtyGrain`.
- `43bb89d`: migração de `SessionHeldWriteGrain` / `SessionDirtyGrain` e do construtor default
  do gerenciador, preservando assinaturas. Consumo real em dois arquivos de teste, sem cópia
  do gerenciador. O list-diag limpa Policy/alias merge herdados e apaga binários antes do build.
- `e92b467`: wrapper de merge encaminha ao registro e ao analisador da folha, sem static/getenv
  próprios; D1 e prova de captura D2 pelos consumidores reais. O teste do list-diag substitui
  explicitamente `00 -> off` por on + erro; as três falhas residuais não são removidas.
- `dd9c133`: adaptador do anúncio em `gpu.cpp:68`, chamado no Start (`:297`), depois da linha
  antiga e antes do diagnóstico. O `.info` faz `Select-String -SimpleMatch` no log **copiado**,
  preserva todas as linhas e timestamps na ordem, inclusive várias partidas e problemas.
- O commit de docs traz os perfis de 5.10, `env-switches.md`, este resultado e o registro
  completo das mutações em `history/coder-l4-mutants.md`. O handoff é o último commit da sessão.

**Verificado por execução dos headers reais:** resolução todo-ou-nada por entrada; precedência
padrão < alias válido < Policy válido; erro de alias separado da origem efetiva; validade do
candidato completo com requires em ambas as ordens e rollback; metadados inválidos não geram
índices utilizáveis. As entradas de produção têm requires vazio e fronteira process. Isso
**não demonstra suporte geral a interações entre vários aliases/presets com restrições**;
essa extensão continua exigindo desenho próprio, conforme 5.14.3.

A prova byte a byte do grão usa o oráculo congelado de `e4b5fd4` nos cenários antigos sem
novo override efetivo; Policy tem esperados novos próprios. `HeldWriteGrainOrigin::Policy`
é tratado no texto, no nome da origem e na decisão do nível. O erro de um alias rejeitado
continua ERROR quando outro input válido seleciona o campo; a linha efetiva não afirma
"default kept" se Policy selecionou legacy-64. Classificação, nota, níveis, observed e Settings
são comparados por texto; Settings diferentes em outra partida não alteram o bloco efetivo L4.

**D1:** todo alias de merge presente diferente de exatamente `0`/`1` é erro, inclusive vazio.
A diferença de efeito frente ao legado é a classe inteira que começa com `0` sem ser exatamente
`0`; os testes amostram `00`, `0abc`, `0 `, `0x0` e `00000`. Sem override válido, fica on por
fallback; outros textos inválidos já davam on, agora com ERROR. A tabela finita é amostragem,
não prova exaustiva sobre todas as strings.

**D2:** o primeiro acesso a qualquer uma das duas políticas congela ambas. A prova dedicada
começa via `Core::SessionDirtyGrain`, muda ambos os aliases/Policy, consulta pela primeira vez
o wrapper de merge, compara a identidade do snapshot entre duas unidades de tradução e cria
outro gerenciador. Todos mantêm os valores originais. Não há setter/reset de produção nem
promessa de reconfiguração por alterações programáticas do ambiente. O perfil do script já
é aplicado antes de iniciar o processo.

**Fora do recorte:** split, Settings, High, MME JIT e demais chaves não foram migrados;
`EDEN_CPU_WRITE_PAGES` continua implementado, rejeitado e observado como raw. Não foram alterados
Collect/Gather, caches, sincronização nem algoritmos de junção. `observed` se identifica como
`raw values, effect not interpreted; not owned by registry`; Settings são só uma seleção no início.

#### 5.15.2 Execuções na nuvem e contagens

Debian 13, GCC 14.2.0, C++20, Catch2 3.7.1. Dependências instaladas localmente em `work/deps`
(sem sudo disponível), com `CPLUS_INCLUDE_PATH` / `LIBRARY_PATH` apontando para essa árvore.
Os comandos normais continuam os documentados em `tools/policy-harness/README.md`.
Nenhuma falha de compilação ou seleção vazia conta como prova aprovada.

`sh tools/policy-harness/run.sh`: seis processos puros por rodada, nesta ordem:
-O2 declarada, -O2 aleatória 11, -O2 aleatória 12, ASan+UBSan declarada,
ASan+UBSan aleatória 11, ASan+UBSan aleatória 12.

| Rodada completa | Casos/asserções em **cada** uma das seis execuções puras | Processos de ambiente real (um caso cada) | Captura dedicada (um caso) |
| --- | --- | --- | --- |
| Estrutura inicial, antes do caso simétrico de alias inválido | 37 / 298 | 14, cada um com 9 asserções | 10 asserções |
| Estrutura com caso simétrico | 38 / 304 | 14, cada um com 9 asserções | 10 asserções |
| Após migração do grão | 38 / 304 | 14, cada um com 13 asserções | 14 asserções |
| Após migração da junção (código final) | **38 / 304** | **15**, cada um com **15** asserções | **16** asserções |

Todas passaram, sem relatórios de ASan/UBSan. A rodada final tem 244 execuções de casos
(6 x 38 + 15 + 1), 40 casos distintos: 38 puros e dois casos em processos isolados.
O caso de ambiente roda quinze vezes com esperados externos literais, não só comparações
entre APIs da implementação. Os cenários finais são: default; alias64; Policy64; invalid8;
alias merge off; Policy merge off; conflito; concordância; alias grain inválido independente;
rollback da transação; override de alias grain inválido; override de alias merge inválido;
alias merge inválido independente; D1 vazio; Policy inválida. Antes de cada processo, o harness
limpa explicitamente os três inputs L4 e todos os `POLICY_EXPECT_*` herdados.

Também compilado com `-Wshadow -Wmissing-declarations -Werror`: bateria pura **38 casos /
304 asserções**, aprovada. Um controle negativo selecionou um nome inexistente (**zero casos**):
o executor recusou o resultado, como exigido; zero casos não é aprovação.

`sh tools/list-diag-harness/run.sh` rodou novamente depois do grão e depois da junção.
Cada rodada usa 3000 avisos por núcleo no -O2 e 600 nos sanitizers. A segunda foi iniciada
com `EDEN_POLICY=held_write_merge=off` e `EDEN_HELD_WRITE_MERGE=0` herdados de propósito:
o script os limpa, preservando os cenários históricos dos dois grãos.

| Execução em cada rodada | Grão | Casos / aprovados / falhas esperadas |
| --- | --- | --- |
| -O2, declarada | 4 B | 135 / 132 / 3 |
| -O2, declarada | 64 B | 135 / 132 / 3 |
| TSan, declarada | 4 B | 135 / 132 / 3 |
| TSan, declarada | 64 B | 135 / 132 / 3 |
| ASan+UBSan, declarada | 4 B | 135 / 132 / 3 |
| ASan+UBSan, declarada | 64 B | 135 / 132 / 3 |
| -O2, aleatória 11 | 4 B | 135 / 132 / 3 |
| -O2, aleatória 11 | 64 B | 135 / 132 / 3 |
| -O2, aleatória 12 | 4 B | 135 / 132 / 3 |
| -O2, aleatória 12 | 64 B | 135 / 132 / 3 |

**As duas rodadas completas passaram:** 20 execuções, cada uma com 135/132/3, sem relatórios de
TSan, ASan ou UBSan. As tags `[!shouldfail]` residuais continuam no teste; não são erros de parser.

#### 5.15.3 Mutações

**Ressalva do revisor (5.16) e correção R1/R2 (codador, 2026-11-07):** a rodada original aceitava duas
combinações (`ignore-alias`, `permissive-merge` no caso D1) que terminavam em SIGSEGV, e o executor aceitava
qualquer aborto. **R1:** a cardinalidade de `problems` no D1 agora é `REQUIRE`, antes de indexar o vetor.
**R2:** `mutants.py` usa o relatório XML do Catch2 e só conta como derrubada a falha normal de
`CHECK`/`REQUIRE` (código de retorno = nº de asserções falhas, um caso, sem `FatalErrorCondition`,
`Exception` ou `Failure`); sinal, exceção, seleção vazia, relatório ilegível e falha de ferramenta são
erro do executor (saída 2, sem linha de conclusão). Oito controles rodam antes de qualquer mutação
(`mutants.sh --controls`): passa, `CHECK` falso, `REQUIRE` falso, SIGSEGV **sem** `CHECK`/`REQUIRE`,
`CHECK` falso seguido de SIGSEGV, exceção, caso sem asserção e seleção vazia, mais binário ausente: 9/9
classificados como esperado. **Rodada repetida (árvore com R1/R2):** `run.sh` 6 execuções puras de
**38 casos / 304 asserções**, 15 processos reais de 15 asserções, captura D2 16; **35 mutações**
compiladas, 40 alvos isolados cada (1400 execuções), controle sem mutação 0/40; **182 derrubadas, todas
por falha normal de asserção**; as 35 listas por nome coincidem com `history/coder-l4-mutants.md`.
`ignore-alias` (15/40) e `permissive-merge` (3/40) agora derrubam o D1 por `REQUIRE`, sem SIGSEGV.

`sh tools/policy-harness/mutants.sh` executou 34 mutações; a migração do wrapper de merge foi
verificada separadamente com `sh tools/policy-harness/mutants.sh merge-wrapper-old-getenv`.
**35 distintas: todas aplicadas, compiladas e derrubadas.** Cada uma rodou **40 casos alvo
um a um**, total 1400 execuções mutadas. Os dois controles sem mutação rodaram os mesmos
40 casos cada: **0/40 falhas** em ambos. Foram observadas 182 combinações mutação/caso
com falha de asserção. Contagens e **todos os nomes dos casos derrubados**, por mutação:
`history/coder-l4-mutants.md`.

As provas de migração são próprias: voltar `SessionHeldWriteGrain` ao getenv antigo derrubou
1/40; voltar `SessionDirtyGrain`, 2/40; retirar o registro do construtor default, 2/40;
voltar `SessionHeldWriteMerge` ao getenv antigo, 2/40. Todos derrubam o cenário com **apenas
Policy** selecionando 64 B/off. Snapshot privado por TU derruba 2/40; releitura derruba 1/40.
Os casos alvo dessas mutações incluem a identidade da referência e a captura D2; não são
substituídos por uma mutação de índice ou parser.

#### 5.15.4 O que ainda depende do usuário

**Não compilados nesta nuvem:** `src/video_core/gpu.cpp` (arquivo alterado; adaptador de anúncio
e consumidor de merge), `src/core/core.cpp` (sem diff; entrada do diagnóstico recebe os wrappers
migrados), `src/video_core/back_thread_stats.cpp` (sem diff; lê grão/origem dos mesmos wrappers).
Os respectivos `src/common/CMakeLists.txt`, `src/core/CMakeLists.txt` e `src/tests/CMakeLists.txt`
foram atualizados por leitura; o alvo integrado do emulador não foi configurado/compilado aqui.
Não há outro .cpp de produção alterado. Headers de produção, os dois .cpp de política e o
`src/tests/video_core/list_diag.cpp` real **compilaram e rodaram** nos harnesses, com o stub
restrito de device memory do list-diag. Não confundir isso com compilar os consumidores GPU
inteiros. Os arquivos `.ps1`/`.psd1` foram conferidos por leitura; sem execução de PowerShell.

O build MSVC é a primeira compilação desses consumidores com o novo registro e das listas
CMake integradas. Configurar com `YUZU_TESTS=ON`, compilar o alvo **`tests`** e executar
`tests.exe "[policy-pure]"`; os cenários de processo podem ser rodados com
`python tools/policy-harness/scenarios.py <caminho/para/tests.exe>`. Não misturar a seleção
de captura com outra que já inicializou o snapshot no mesmo processo.

**Copiar o novo `tools/windows/vibeden.ps1` para `E:\GitRepos\vibeden-tools`** e incorporar
os perfis novos de `vibeden.local.example.psd1` ao arquivo local. Só então o `.info` terá a
extração nova; o log do emulador continua sendo a referência mesmo com script antigo.
A execução real de 5.10 confirma log/níveis no lugar certo, origem correta no anúncio e no
relatório periódico, equivalência alias64/Policy64 e merge0, erros e override, várias partidas,
e extração de todas as linhas/timestamps pelo PowerShell 5.1/7. O encaminhamento do adaptador
foi conferido no diff, não executado como GPU na nuvem; a prova do formatador não o substitui.

**A/B pendente:** pai `e4b5fd4`, novo = HEAD final da entrega, perfil equivalente com
`EDEN_BACK_THREAD_STATS=1` nos dois, FE parado ~25 s após carregar o save. Um par é triagem
proporcional (5.14.1): primeiro relatório acima de 40 mil draws/s descartado, cinco seguintes;
tempo da thread de trás por draw (ruído ~0,3–0,5%), draws/s e FPS/p99/1% low do CSV na mesma
janela. Conferir commit/árvore no `.info` e valores nas linhas, não no nome do arquivo.
Repetir alternando se houver surpresa, ambiguidade ou ruído que não resolva o orçamento de 5%.

**Custo conhecido por leitura:** resolução, validação e strings/erros são trabalho frio no
primeiro acesso; o anúncio formata strings por partida. Cada acesso ao snapshot ainda pode
checar a guarda do static. O gerenciador consulta o grão na construção; merge consulta uma
referência/campo por lote de invalidação, sem busca por string/mapa e sem consulta nova por
draw. Uma instância a menos não prova uma guarda a menos nem redução de custo. Só o A/B
permite dizer, no máximo, "não foi demonstrada regressão na janela"; nada foi medido no jogo aqui.

### 5.16 Revisão independente do diff da onda 1 (revisor, sobre `3166661`, 2026-11-07)

**Veredito: produção aceita por leitura no escopo de 5.14; entrega completa ainda não aprovada por R1/R2
na validação.** Nenhum defeito de produção encontrado nesta revisão. Os dois ajustes são localizados
no teste/executor; não reabrem o desenho nem exigem alterar o registro. O `logic_error` de metadados é
aceitável nesta onda. Só documentação foi alterada; sondagens ficaram em cópias fora da árvore.
Registro e reprodução em `history/reviewer-2026-11.md` **11**.

#### 5.16.1 Hashes atuais e base de comparação

| Citado em 5.15 antes do rebase | Revisado | Conteúdo |
| --- | --- | --- |
| `d00ff60` | `16e9b16` | Máquina, folha, registro, testes e ferramentas |
| `43bb89d` | `906fdcd` | Migração do grão e gerenciador |
| `e92b467` | `fe42285` | Migração da junção, D1/D2 |
| `dd9c133` | `2a3d17b` | Anúncio e extração para `.info` |
| `35156bd` | `5a457cc` | Documentação/perfis e resultado |

O pai imediato do primeiro código agora é **`12c3db1`**; o `e4b5fd4` original tem a mesma produção
(entre eles só muda o CI). Preferir o pai atual no novo roteiro, sem invalidar uma rodada no equivalente
original, desde que o hash efetivo seja identificado. `3166661` contém a produção revisada; correções
apenas de testes/docs não mudam o braço novo de produção para o A/B.

#### 5.16.2 Fidelidade a 5.14

- **Camadas/instância:** common só inclui stdlib; folha contém o único `Core::DirtyGrain`, helpers do
  grão e parser estrito da junção. Registro inclui common + folha, nunca seus consumidores. Wrappers do
  gerenciador (`gpu_dirty_memory_manager.h:24-29`, `:73`) e da junção (`held_write_merge.h:11-17`) usam
  o registro, sem segundo cache/getenv. `Session` tem linkage externo inline e `static const` único
  (`policy_registry.h:103-107`); identidade entre duas TUs e consumidores posteriores foi executada.
- **Tabela 5.14.3:** default, aliases independentes, rollback integral da Policy inválida, conflito,
  concordância e override de aliases inválidos conferidos nos testes puros e em processos reais.
  O erro rejeitado persiste, mas o campo selecionado por Policy tem origem Policy; não imprime
  "default kept: grain-4" quando o final é 64 B. Strings de ambiente/problemas são possuídas pelo snapshot.
- **D1:** `held_write_policy.h:128-135` aceita só ausência/`0`/`1`; todo outro valor presente é inválido,
  com fallback on sem override. O teste compara representantes da classe de diferença com o legado.
  A regra de produção está correta; o problema R1 é a segurança do teste quando o mutante omite problemas.
- **D2:** primeiro acesso pelo grão congela também merge; após mudar aliases/Policy, a primeira leitura
  de merge e um gerenciador novo mantêm os valores iniciais. Processo dedicado, incluindo identidade
  do objeto na segunda TU. Não há setter/reset de produção ou nova fronteira por partida.
- **Textos antigos:** comparação byte a byte executada nos cenários antigos da tabela de equivalência.
  Os seis helpers do oráculo congelado e seu parser de merge também foram comparados por tokens com
  o pai real `12c3db1`, preservando os literais: correspondem ao legado, não à implementação nova.
  Os três ramos antigos do descritor permanecem; o ramo Policy é novo. O formato periódico em
  `back_thread_stats.cpp:382-391` não tem diff e chama os mesmos helpers/wrappers. Sua emissão real é
  limite Windows, não execução comprovada pelo teste puro.
- **Anúncio:** adaptador de `gpu.cpp:68-89` coleta Settings/raw, usa o formatador real e encaminha cada
  nível corretamente; Start o chama depois do anúncio antigo, antes de `ListDiag::LogStartup`
  (`:287-302`). `observed` diz raw/não interpretado e não finge desativar o experimento rejeitado.
  Settings ficam fora do snapshot. O `.info` usa busca literal no log copiado, todas as linhas na ordem
  (`vibeden.ps1:276-284`); PowerShell foi só lido, não executado aqui.

Não há mudança em Collect/Gather, algoritmo de junção, caches, sincronização ou políticas fora da onda 1.
`requires` continua vazio em produção; casos sintéticos não aprovam interações gerais futuras de aliases.

#### 5.16.3 `logic_error` em metadados: aceito, não é erro de configuração do usuário

`Common::Policy::Resolve` valida metadados antes de fornecer índices (`common/policy.h:181-188`) e
recusa índice inválido retornado por parser (`:200-205`). O adaptador tipado verifica `registry_errors`
**antes** de usar `selected[0/1]` (`core/policy_registry.h:69-74`) e lança `std::logic_error`. A tabela
atual é válida; os parsers de produção só retornam 0/1 ou rejeição. Entrada inválida do usuário vai para
`problems` com base válida e **não** dispara esse caminho de metadados.

Sondagem independente: default → snapshot 4 B, sem problema; alias `8` + Policy `unknown=x` → snapshot
4 B, dois problemas, sem exceção. Alterar **só em cópia** o índice default do grão para 9 compila, mas
`Session` lança com `held_write_grain: invalid default index or absent modes`, antes de devolver snapshot.
O programa da sondagem capturou a exceção; não foi necessário provocar falha no emulador.

Uma checagem estrutural `constexpr`/`static_assert` na tabela fixa seria melhoria: pegaria erros de
edição antes do primeiro uso, que pode ocorrer antes do logger. **Não é condição de aceite desta onda**:
o comportamento atual falha fechado, tem validação de metadados e não causa um fallback enganoso. Não
duplicar regras para acrescentá-la nem retirar a validação necessária às entradas sintéticas/retornos
dos parsers. Erro de metadados é erro do programa, não deve ser convertido em "default kept" para seguir.

#### 5.16.4 R1/R2: corrigir a validação sem tocar produção

**R1 — acesso fora do vetor no teste D1.** `src/tests/common/policy.cpp:269` usa `CHECK` na cardinalidade;
ele registra a falha e continua. Se um mutante deixa `problems` vazio, o acesso `[0]` de `:271` é inválido.
Reproduzido em `ignore-alias` e `permissive-merge`: primeiro falham asserções normais, depois SIGSEGV,
retorno **−11** em ambos. Exigir cardinalidade com asserção que interrompa o caso antes de indexar
(`REQUIRE` ou guarda equivalente). Manter os representantes D1, asserções e mutações; não apagar cobertura.

**R2 — o executor classifica aborto como falha normativa.** `tools/policy-harness/mutants.py:98-104`
aceita qualquer retorno não zero com resumo `1 failed`. Catch2 emite esse resumo também para sinais.
Controle independente: um TU Catch2 contendo apenas um caso com `std::raise(SIGSEGV)`, **sem CHECK/REQUIRE**,
executado pelo `exercise` original, limitado àquele alvo, retorna `(1, ['fatal without assertion'])`:
é contado como caso que derrubou o mutante. Não houve mudança no corpo de `exercise` nessa sondagem.

Exigir classificação de **falha normal de asserção**, recusando sinal, condição fatal, exceção inesperada,
falha de execução/listagem e seleção vazia como erro da rodada. Considerar também status/relatórios no
Windows; testar só `returncode < 0` não é uma solução portátil. Pode usar relatório estruturado ou
classificação equivalente que distinga essas causas. Acrescentar controles do executor: sucesso normal,
asserção falsa normal, fatal/sinal, exceção inesperada e zero casos. A falha normal é sensibilidade;
as demais falhas não viram aprovação do mutante. O mutador deve parar sem anunciar rodada completa válida.

Após os ajustes, repetir o harness e as 35 mutações, registrar contagens/nomes e atualizar 5.15/histórico
sem preservar a afirmação de 182 terminações normais. Não é preciso redesenhar ou modificar produção.
**Sugestão operacional para esse retorno delimitado:** Terra low/Standard; medium se a distinção portátil
de relatórios exigir investigação. Não elevar automaticamente para um modelo maior por ser validação.

#### 5.16.5 Execução independente e limites

Árvore `3166661`, GCC 14.2.0/Catch2 3.8.1, Linux:

- Policy: **38 casos / 304 asserções** em cada uma das seis execuções puras (`-O2`, ASan+UBSan,
  declarada e aleatória 11/12); 15 cenários reais **15 asserções cada**, captura D2 **16**. Tudo passa.
- Mutador: controle **0/40**, 35 mutações compiladas, 40 alvos isolados por mutação (**1400** execuções).
  As 35 listas ordenadas coincidem exatamente com `history/coder-l4-mutants.md`: 182 combinações marcadas.
  **180 terminam com falhas normais e duas com asserções seguidas de SIGSEGV**. Todas as 35 possuem
  pelo menos um caso com falha normal, inclusive as duas mutações com aborto em D1; não se conclui que as provas de sensibilidade
  eram inválidas. O defeito é aceitar os dois abortos e permitir o falso positivo do controle R2.
- List-diag: dez execuções completas, `-O2`, TSan, ASan+UBSan, dois grãos e ordens/sementes previstas,
  **135 / 132 passam / 3 falham como esperado** em todas, sem relatório de sanitizer. Rodada iniciada com
  overrides Policy/merge herdados de propósito; o script os limpa. A primeira tentativa não compilou
  por Boost ausente: não contou como rodada; dependências foram preparadas em área local e a rodada completa passou.

Não compilados como emulador nesta nuvem: **`video_core/gpu.cpp`, `core/core.cpp` e
`video_core/back_thread_stats.cpp`**, pelos headers novos; o anúncio e seus consumidores reais foram
lidos. Sem execução PowerShell, MSVC, jogo ou A/B. Depois de R1/R2: revisão do delta, Windows/`tests`
com os filtros e cenários isolados de 5.15, perfis funcionais/log real e A/B FE conforme 5.14.
O custo continua não medido e o marco L4 não foi concluído. `main` não foi alterado nesta revisão.

### 5.17 Validação no Windows e A/B (usuário, 2026-11-07; análise do planejador)

Build `Release`, `Main` em `89e974c` (produção igual à de `5a457cc`), `Pai` em `e4b5fd4`; FE. Conferido pelo `.info` e pelas
linhas do log, não pelo nome do arquivo. O `.info` já traz as linhas `[Policy]` (o `vibeden.ps1` novo foi copiado).

**5.10, os oito perfis: todos como esperado.**
- `pol-default`: `[Policy] effective: held_write_grain=grain-4 (origin: default ...), held_write_merge=on (origin: default ...)`;
  a linha antiga `held_write_grain = grain-4 (origin: default, EDEN_DIRTY_GRAIN not set; ...)` é **idêntica** à do `Pai`.
- `pol-alias64` e `pol-policy64`: `legacy-64`, origens `EDEN_DIRTY_GRAIN` e `EDEN_POLICY`; o relatório diz `64 B,
  transformation 2048 B`; o alias recomenda a forma `EDEN_POLICY`.
- `pol-merge0` e `pol-aliasmerge0`: `held_write_merge=off`; "Invalidation batches" sem junção: 149,4 e 144,0 faixas por
  lote, contra 15,7 no `pol-default`.
- `pol-conflict`: `WARNING ... EDEN_POLICY overrides EDEN_DIRTY_GRAIN=64`; vale `grain-4`, origem `EDEN_POLICY`.
- `pol-bad`: `ERROR ... unknown mode 'grain-8' ... (accepted: grain-4, legacy-64); EDEN_POLICY NOT applied`; padrão mantido.
- `invalid8`: o texto antigo de erro, igual ao de antes, mais `[Policy] EDEN_DIRTY_GRAIN='8': invalid value ... NOT applied`;
  padrão mantido.

**A/B do custo, uma rodada por braço (triagem).** Cinco relatórios depois do primeiro acima de 40 mil draws/s:

| Braço | draws/s | busy | µs da trás por draw (faixa dos 5) | draw lock held | FPS em regime (FrameStats #5–#7) |
| --- | --- | --- | --- | --- | --- |
| `Pai` `e4b5fd4` | 75.820 | 82,6% | 10,907 (10,29–11,23) | 41,0% | 19,7 / 19,9 / 20,1 |
| `Main` `89e974c` | 75.199 | 82,8% | 11,018 (10,69–11,42) | 41,8% | 19,7 / 19,7 / 20,0 |

`Main` +1,0% no tempo por draw e −0,8% em draws/s; FPS, p99 e 1% low iguais em regime. A diferença está dentro da variação
entre relatórios da mesma rodada (~9% de faixa; erro da média de ~1,5%), mas acima do ruído de 0,3–0,5% entre médias que o
`AGENTS.md` 7 cita, e a L4 não toca nenhum caminho por draw. **Não foi demonstrada regressão; o resultado não basta para o
marco:** repetir um par alternado (`Main` primeiro). Se a diferença se repetir, investigar antes de liberar o `main`.

**Outros:** `memory_manager.cpp:296 assert false` no encerramento, em 4 das 10 rodadas (`Main`), é o caso preexistente de
`list-diag-design.md` 8.6; nesta janela o `Pai` não o teve, mas fechou pelo mesmo caminho. Não bloqueia.

**Pokopia, ordem invertida (`Main` primeiro, depois `Pai`; mesmos builds):** cinco relatórios depois do primeiro acima de
40 mil draws/s. `Pai` 2,889 µs por draw (2,82–2,96), `Main` 2,929 (2,85–3,01): `Main` **+1,4%**; os dois em 60 FPS
(limitado), p99 17–20 ms. Por posição na janela: +1,6, −1,4, +4,6, +0,5, +1,7%.

**Leitura do planejador:** dois jogos e duas ordens dão a mesma direção, +1,0% e +1,4%: há um custo pequeno e consistente,
dentro do orçamento de 5% por item (`architecture-plan.md` 12.1), que entra na soma de 10%. Nenhum caminho por draw ou por
escrita mudou: o grão é fixado na construção do gerenciador (`gpu_dirty_memory_manager.h:73`, `:82-83`, membro
`fine_grain`), e o wrapper de junção roda por lote de `InvalidateGPUCache` (~1,1 mil/s no FE). **Hipótese** para a causa:
layout do código no binário (1.374 linhas a mais, alinhamento de laços quentes); não verificada. Isso cumpre o critério de
"regressão pequena e medida" do `AGENTS.md` 1. O par alternado extra no FE fica opcional; refazer só se um item seguinte
somar custo na mesma região.

**MSVC, alvo `tests` (usuário, 2026-11-07, `vibeden.ps1 tests` em `812bbe5`):** o primeiro build parou em
`src/tests/common/policy.cpp:269` (C4388, `size()` contra `int`), corrigido em `dfa08ed` (mecânica). Depois,
`tests.exe "[policy-pure]"`: **38 casos, 304 asserções, todos passam**, igual à nuvem. Os cenários isolados não rodaram
no Windows.

**Falta para o marco:** a revisão da correção de R2 (`7fc2d7f`, 5.18), junto com `dfa08ed` e `812bbe5`. O par alternado
pedido acima e em 5.18 fica coberto pelo Pokopia em ordem invertida.

### 5.18 Revisão do delta R1/R2 (revisor, sobre `f997268`, 2026-11-07)

**Estado posterior:** o retorno `7fc2d7f` fecha R2 na revisão 5.19; o bloqueio desta seção fica
preservado como histórico. Windows/MSVC/A/B concluídos em 5.17.

**Parecer: R1 aceito; R2 permanece bloqueando a validação.** Delta de código revisado: `f52a8fa` e
`6a8d405`; relato em `5277de0`. Nenhuma mudança de produção. A revisão de produção da 5.16 continua válida;
o marco ainda depende também de `tests.exe "[policy-pure]"` no MSVC e do par alternado da 5.17.

**R1 confirmado:** o `REQUIRE` em `src/tests/common/policy.cpp:270` interrompe o caso antes do acesso
`problems[0]`. Reproduzidas em cópias as mutações `ignore-alias` e `permissive-merge`, selecionando só D1:
respectivamente duas e três expressões falhas, terminando em `REQUIRE`, nenhuma condição fatal/exceção.
Ambas saem normalmente com **42** no Catch2 3.8.1. Não foi removida cobertura.

**R2 — premissa incorreta sobre o status do Catch2, bloqueante:**
`tools/policy-harness/mutants.py:103,124-125` assume que o código de saída é a contagem de asserções
falhas, limitada a 255. No **Catch2 3.8.1 oficial**, `src/catch2/catch_session.cpp` define
`TestFailureExitCode = 42` e retorna esse valor quando há asserções falhas. Assim, o controle
`control false CHECK` tem XML completo com uma expressão falsa e um caso falho, mas sai com 42;
o classificador espera 1 e o recusa. `control false REQUIRE` falha da mesma forma.

Reprodução sem alterar o executor: GCC 14.2.0, Catch2 tag `v3.8.1` compilado da fonte oficial em pasta
local; executar `sh tools/policy-harness/mutants.sh --controls` com include/lib dessa instalação.
Resultado: controle de sucesso passa; o segundo controle dá `error`, executor sai **2**, sem conclusão
válida. A execução completa de `mutants.sh` para no mesmo ponto, **antes do baseline e das 35 mutações**.
O README exige Catch2 3 sem restringir versão; isso impede usar a ferramenta numa versão suportada,
embora a falha seja fechada e não aprove crashes indevidamente.

**Ajuste necessário, só no executor/controles:** reconhecer o protocolo real de saída das versões
suportadas (por versão identificada ou calibração explícita com controles normais), mantendo XML,
seleção de um caso, expressão falsa e rejeição de fatal/exceção/falha de ferramenta. Não aceitar
qualquer retorno não zero nem só testar sinal negativo: preservar a recusa de status fatais Windows.
Cobrir `CHECK` e `REQUIRE` normais com código 42, mais de uma asserção falha, e a variante de contagem
se ela continuar suportada; testar que status fatal com XML de asserção não vira derrubada.
Repetir controles e **35 mutações/40 alvos**, reconciliando listas/contagens de 5.15.3 e registrando a
versão efetiva do Catch2. O relato de 182 terminações normais é do codador; não foi confirmado nesta revisão.

**Verificação independente:** `run.sh` passou: seis execuções puras de **38 casos/304 asserções**
(`-O2`, ASan+UBSan, ordens declarada e sementes 11/12), **15** cenários reais de **15** asserções e
captura D2 de **16**. Sondados os nove controles: sucesso e as seis recusas esperadas se comportam
corretamente; os dois controles de asserção normal são recusados (7/9 corretos no total). As recusas
incluem SIGSEGV sem asserção e depois de CHECK (−11), exceção (42 mas XML `Exception`), seleção vazia,
sem asserções e binário ausente. Sem rodada completa de mutações aceita. As duas sondagens D1 acima
são independentes da classificação defeituosa e não substituem essa rodada.

Os primeiros comandos não compilaram por Catch2 ausente; não contaram como rodada. Dependências
preparadas em pasta local, sem mudança de produção. Sem MSVC, jogo ou A/B nesta revisão; não foi
necessário repetir list-diag porque o delta só altera teste/executor. `git diff --check` limpo.
**Implementação sugerida para o retorno delimitado:** Terra medium/Standard, pela compatibilidade
entre protocolos; escalar se a versão/status não puder ser distinguida com controles independentes.

### 5.19 Revisão do retorno R2, C4388 e ação Windows `tests` (revisor, 2026-11-07)

Árvore `108a060`; commits pedidos: `7fc2d7f`, `9eba57a`, `dfa08ed`, `812bbe5`.
**R2 e C4388 aceitos; `812bbe5` precisa do ajuste R3 abaixo.** A produção da L4 continua aceita
(5.16), e as validações Windows de 5.17 e informadas pelo usuário estão concluídas: oito perfis,
A/B FE/Pokopia dentro do orçamento, MSVC **38 casos/304 asserções**. Não pedir nova rodada de jogo
para corrigir um executor. O pacote atual ainda não fica aprovado para promover o `dev` ao `main`
porque contém o defeito de propagação de falha da ação nova; não é pendência do contrato de produção.

**R2:** o executor calibra uma e duas expressões falsas com a mesma biblioteca dos testes, registra
`--libidentify`, aceita `(42,42)` ou `(1,2)` e confere XML antes de usar o protocolo. As rejeições de
fatal, exceção e seleção inválida permanecem. Controles exercitam CHECK/REQUIRE, duas falhas, ambos
os protocolos e status Windows `0xC0000005` com XML de asserção. A premissa incorreta da 5.18 está
retirada no código. `9eba57a` só registra a entrega, sem outra alteração de execução.

**C4388:** `std::size_t{1}`/`{0}` mantém a cardinalidade e a interrupção por REQUIRE antes do índice
(`src/tests/common/policy.cpp:270`), alinhando o tipo ao de `size()`. Sem mudança do contrato D1
nem de produção; o usuário confirmou o alvo MSVC em 5.17.

**R3 — `vibeden.ps1 tests` devolve sucesso ao processo chamador quando os testes falham (bloqueante
para a ação nova).** Em `tools/windows/vibeden.ps1:241-245`, o ramo de falha só chama `Write-Host`.
A função retorna normalmente e o dispatch `tests` também, ao contrário dos erros de build/configure,
que lançam exceção. `pwsh -File vibeden.ps1 tests` termina com **0** mesmo com `tests.exe` em **42**
ou **2**; com o teste em 0 e `scenarios.py` em **3**, também termina em 0. O console e o arquivo
registram a falha, mas um script/CI que depende do status aceita a execução. Não é uma falha de
asserção da L4 nem invalida o sucesso Windows 38/304; é uma nova ferramenta que mascara a falha
para seu chamador.

Reprodução independente em PowerShell **7.5.4** no Linux: script original completo via `-File`,
config temporário em diretório próprio, `VCToolsInstallDir` de controle, `cmake` substituído por
comando que sai 0, `tests.exe` por executável de controle, e Python de controle para `-Scenarios`.
Sem alteração do script sob revisão, de instalação ou do build do jogo. Casos:

| Saída do teste | Saída do cenário | Status do wrapper | Console |
| --- | --- | --- | --- |
| 0 | não solicitado | 0 | Tests passed |
| 42 | não solicitado | **0** | Tests FAILED |
| 2 | não solicitado | **0** | Tests FAILED |
| 0 | 3 | **0** | Tests FAILED |

O log salvo contém os status reais. É uma sondagem do controle PowerShell, não execução MSVC nem
simulação da GPU. O fluxo foi lido para Windows PowerShell 5.1; a reprodução foi no PowerShell 7.

**Correção delimitada:** depois de salvar o log e restaurar o ambiente, lançar erro terminante no
ramo de falha (ou propagar status não zero na CLI com comportamento equivalente). O menu já captura
exceções e pode continuar utilizável. Verificar sucesso, teste falho/seleção vazia e cenário falho;
log e restauração devem sobreviver aos erros. Não trocar a lógica de teste, rebuildar o jogo ou
repetir A/B por esse ajuste. O desenho restante é fechado; sugestão: Terra low/Standard para esse
retorno mecânico, escalar se a semântica de erro 5.1/7 exigir investigação.

**Execução independente em GCC 14.2.0/Catch2 oficial 3.8.1:** protocolo `fixed42`, **10/10**
controles reais e sintéticos dos dois protocolos/status Windows passam; baseline **0/40**;
**35/35** mutações aplicadas/compiladas/derrubadas, **1400** execuções e **182** combinações,
as 35 listas ordenadas idênticas a `history/coder-l4-mutants.md`. `run.sh`: seis execuções
**38/304** (`-O2`, ASan+UBSan, declarada e sementes 11/12), 15 processos de 15 asserções e
D2 com 16, todos passam. Sem alterações de produção e sem novo MSVC/jogo/A/B nesta nuvem;
PowerShell 5.1 foi conferido por leitura, a sondagem de status usou 7.5.4. `git diff --check` limpo.

### 5.20 R3 corrigido — marco da L4 onda 1 vencido (revisor, 2026-11-07)

**Aprovado `2bd7419`**, revisado na árvore `dfbaec8`. Nenhum bloqueio restante da entrega da onda 1.
O `throw` de `Invoke-Tests` vem depois do `finally` que restaura o ambiente e de `Set-Content` que
salva o log. O dispatch CLI captura a exceção e faz `exit 1`; o menu usa sua captura existente e
retorna à próxima iteração. O README acompanha o comportamento. Produção e testes da L4 não mudam.

**Reprodução independente, PowerShell 7.5.4 Linux**, com o script completo via `-File` e comandos
externos controlados, como em 5.19:

| Status do teste | Status do cenário | Status CLI observado | Log salvo |
| --- | --- | --- | --- |
| 0 | não solicitado | 0 | sim |
| 42 (asserção falha) | não solicitado | 1 | sim, status 42 |
| 2 (seleção vazia) | não solicitado | 1 | sim, status 2 |
| 0 | 3 (cenário falho) | 1 | sim, ambos os status |

Também invocadas as funções originais extraídas pelo parser PowerShell num escopo vivo: em todos
os casos, a variável `EDEN_R3_CONTROL` é ausente no filho e restaurada ao valor original quando a
função retorna/lança; o log existe após a execução. Menu com respostas controladas `8`, Enter, `0`:
mostra o erro, chega à segunda iteração e encerra pela opção 0, com ambiente restaurado. A primeira
sondagem do menu rejeitou vários logs como se nenhum existisse; corrigido apenas esse critério da
sondagem e repetida a bateria. Nenhuma alteração no script sob revisão.

**Sensibilidade:** o mesmo caso de teste com status 42, usando a versão anterior do script em cópia,
termina em 0; portanto a exigência atual de status 1 falha sem a correção. Sem mutação de produção.
É verificação do controle do wrapper com executáveis de controle, não execução de Catch2/MSVC ou
jogo. Windows PowerShell 5.1 conferido por leitura; execução nesta revisão em 7.5.4. Sem repetir
harness/mutações da L4 ou A/B: não há mudança neles. `git diff --check` limpo.

**Marco vencido:** produção aprovada em 5.16, R1 em 5.18, R2/C4388 em 5.19 e R3 nesta seção;
Windows 5.10, A/B e MSVC 38/304 concluídos pelo usuário em 5.17. O custo medido pequeno permanece
registrado no orçamento; esse aceite não muda padrões nem declara coerência exata. Não há item
pela metade na entrega revista. O usuário informou que fará o avanço do `main` e a redução dos
perfis do exemplo; esta revisão só publica docs no `dev` e deixa essas ações para ele.
