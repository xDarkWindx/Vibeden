# L4 mínima: registro de políticas (pedido de desenho)

**Resumo normativo (2026-11-07; corrigido em 2026-11-09).** **Marco da onda 1 vencido (5.20).** Desenho aprovado em 5.14;
onda 1 implementada (5.15: `held_write_grain` e `held_write_merge`); diff revisado em 5.16, com os deltas R1/R2/R3 fechados
em 5.18 a 5.20; MSVC e A/B em 5.17. O `logic_error` de metadados é aceito, sem exigir checagem em compilação nesta onda.
Uso e regras das variáveis: `env-switches.md`. O rumo está em `architecture-plan.md` 3.5 e 5.1 (passo 2). A onda 2 (migrar
as chaves de 5.9 que ainda são `getenv` direto) não tem pedido. **No registro `history/l4-policy-design-record.md` desde
2026-11-23:** o pedido (2 a 4), 5.1, os planos e as perguntas da onda 1 (5.10 a 5.13) e o relato, os pareceres e a
validação dela (5.15 a 5.20). Também a revisão do desenho (5.14). Ficam o aceite (1) e o desenho e o inventário (5.0, 5.2 a 5.9).

**Classe: contrato.** A L4 não muda nenhum padrão, mas passa a ser a fonte de configuração dos caminhos reais, e um erro de
resolução troca o comportamento em silêncio. Pelo `AGENTS.md` 2 (na dúvida, a classe de cima), o fluxo é: desenho revisado,
revisão do diff e validação medida.

## 1. O aceite do passo (`architecture-plan.md` 5.1)

1. **Reproduz o preset atual:** sem nenhuma variável, todo caminho migrado se comporta exatamente como hoje.
2. **Mostra os valores efetivos:** uma linha no log (ou um bloco curto) diz, para cada política, o modo, a origem (padrão,
   preset, `EDEN_POLICY`, apelido) e a classificação. É emitida depois de o log existir: a linha de início `held_write_grain`
   já se perdeu uma vez por isso (`history/planner-2026-11.md` 4.1).
3. **Permite mudar uma escolha suportada sem editar código:** `EDEN_POLICY=nome=modo,...`.
4. **É consumida pelos caminhos reais:** uma tabela que só documenta os `getenv` não entrega a bissecção.

## 5. Desenho (codador, sobre `a032fba`; classe contrato; sem código, nada compilado nem executado)

Graus como em `AGENTS.md` 5: **verificado** = lido no código de `ce2bac0` (`arquivo:linha`, caminhos relativos a `src/`); **hipótese** = não demonstrado. Esta seção só desenha; nenhum
padrão muda, o `EDEN_GPU_HIGH_PARTS` e o preset `accurate` não são tocados, a L5 não entra.

### 5.0 Resumo das decisões

| # | Decisão | O que a derrubaria |
| --- | --- | --- |
| 1 | **Recorte da onda 1: `held_write_grain` e `held_write_merge`.** Ambos são fixos por processo, já têm **uma** função de resolução e **um** consumidor de produção cada, e o diagnóstico já os registra. | Se o revisor quiser o `split` ou o `mme_jit` na onda 1 (5.3 explica por que não) |
| 2 | O registro é **puro e injetável** (`common/policy.h`): resolve sobre um `span` de entradas e um leitor de ambiente, sem log e sem globais. Um instantâneo por processo, resolvido no primeiro uso (como hoje), **anunciado** no `GPU::Start`, onde o log já existe. | Se `common/` não for aceitável para um header que o `core/` e o `video_core/` consomem (a alternativa é `video_core/policy.h`, que obriga o `core/gpu_dirty_memory_manager.h` a incluir `video_core`) |
| 3 | **Precedência:** padrão do registro < apelido < `EDEN_POLICY`. Cada **entrada** (`EDEN_POLICY` ou um apelido) é válida e aplicada inteira, ou inválida e **não aplicada**; um erro numa entrada não toca as outras. | Se o revisor preferir "qualquer erro volta tudo ao padrão" (muda o caso `EDEN_DIRTY_GRAIN` inválido com `EDEN_HELD_WRITE_MERGE=0` válido; ver 5.5) |
| 4 | O apelido `EDEN_HELD_WRITE_MERGE` passa a ser **estrito** (`0` ou `1`). É o único desvio de comportamento da onda 1 (D1, 5.5). | Se o usuário usa um valor como `00` ou `0abc` num perfil (nenhum perfil do exemplo usa) |
| 5 | A linha antiga `held_write_grain = ...` e a linha do relatório de estatísticas **continuam** com o texto de hoje (os scripts do planejador as leem); o bloco `[Policy]` é **acréscimo**. | Se as linhas antigas puderem sair já |
| 6 | `EDEN_CPU_WRITE_PAGES` (rejeitado) **sai do código**, em item mecânico à parte; até lá aparece como `rejected` no resumo. | Uma reavaliação medida do experimento |

### 5.2 O inventário (item 1)

`Fronteira`: **processo** = lido uma vez por processo e fixo; **partida** = lido em cada partida; **uso** = lido a cada uso. `Padrão` e `modos` são os que o código implementa **hoje**. Linhas de código de `ce2bac0`.

**Políticas e escolhas de ambiente**

| Chave | Natureza | Modos reais (padrão em negrito) | Leitura | Consumidor | Fronteira | Destino (5.9) |
| --- | --- | --- | --- | --- | --- | --- |
| `EDEN_DIRTY_GRAIN` | política `held_write_grain` | `4`→`grain-4` (**padrão**, mitigação), `64`→`legacy-64`; outro valor: erro, padrão mantido | `gpu_dirty_memory_manager.h:114-116`, primeiro uso | construtor do gerenciador (`:168`), `back_thread_stats.cpp:382-391`, `core.cpp:308`, `gpu.cpp:266` | processo | **onda 1**; apelido |
| `EDEN_HELD_WRITE_MERGE` | política `held_write_merge` | **ligada**; `0` (e qualquer texto que comece por `0`) desliga | `held_write_merge.h:21-22`, primeiro uso | `gpu.cpp:172`, `core.cpp:308` | processo | **onda 1**; apelido |
| `EDEN_GPU_SPLIT` | política `split` | `0`, `1`, **`2`**; outro caractere = desligado em silêncio; o estado **efetivo** ainda depende de `gpu_accuracy`, `dma_accuracy` e do renderer (`gpu_split.cpp:78-92`) | `gpu_split.cpp:40-46`, `static` | `MaybeStart`, que **para e reinicia** o split quando as configurações mudam (`:84-90`) | processo (pedido) / **a cada `MaybeStart`** (efetivo) | fora: fronteira (5.3) |
| `EDEN_MME_JIT` | política (JIT ou interpretador) | **ligado**; `0` desliga | `gpu_split.cpp:100` (a cada início) e `macro_turing_jit.h:23-27` (`static`) | `front_macros` (`gpu_split.cpp:103-105`), macros nativas | processo | onda 2 |
| `EDEN_NATIVE_FRONTEND` | política (frontend de shaders) | **`lower`**, `ampere`, `auto`, `compare`; outro valor = `lower` em silêncio | `ampere/translate.cpp:24-34`, `static` | `shader_environment.cpp:558` (por programa) | processo | onda 2 |
| `EDEN_FLUSH_DRAWS` | política numérica | **padrão por classe**: `DRAWS_TO_DISPATCH` (~4128) ou 128 nos canais Switch 2 (`native_turing`, `vk_rasterizer.cpp:1347-1352`); `N` de 32 a 1048576, alinhado para cima ao múltiplo de `CHECK_MASK + 1`; ilegível = padrão | `vk_rasterizer.cpp:1334-1344`, `static` | `vk_rasterizer.cpp:1345-1352` (por draw: um campo, não uma busca) | processo | onda 2 |
| `EDEN_NX2_MACRO_REFRESH` | política opt-in `macro_params` | **desligada**; `1` liga (só o primeiro caractere) | `accuracy_parts.h:40-47`, `static` | `gpu_split.cpp:103` e `maxwell_3d.cpp:268` (`NativeMacroRefresh()`) | processo | onda 2 |
| `EDEN_NX2_RESETFIX` | a confirmar: correção por identidade de shader (L5) | **ligada**; exatamente `0` desliga | `vk_rasterizer.cpp:261-264`, `static` | `TryNx2IndirectReset` (por draw) | processo | **L5** (reset indireto do Bananza, 5.1 passo 4): sai da L4 |
| `EDEN_INLINE_DEFER` | experimento | **`0`**, `1`, `2`; outro = 0 | `vk_rasterizer.cpp:1240-1243`, `static` | upload inline | processo | onda 2, com destino (5.9) |
| `EDEN_NX2_VDEC_EOS_RELEASE_NOW` | a confirmar: comportamento de HLE de vídeo | **desligado**; primeiro caractere ≠ `0` liga (inclui texto qualquer) | `native_video_decoder.cpp:702-705`, `static` | o decodificador | processo | onda 2, com destino |
| `EDEN_GPU_HIGH_PARTS` | partes do nível High | máscara decimal ou `0x`; **0**; ilegível = 0 | `accuracy_parts.h:23-27`, `static` | `IsHighAccuracyPart` (a cada uso), `HighAccuracyPartsMask` | processo, mas combinada com um nível lido **a cada uso** | fora: 3.5 (5.3) |
| `EDEN_NO_HEAP_REUSE` | ferramenta de investigação | **ausente**: reaproveita; **presente com qualquer valor** desliga | `compact_texture_table.h:26`, `static` | tabela de texturas | processo | fica como está; aparece em `observed` |
| `EDEN_CPU_WRITE_PAGES` | experimento **rejeitado** (`env-switches.md`) | `1` a 64, **1** | `memory.cpp:823-837`, `static` | `memory.cpp` (escritas seguradas) | processo | **removido** em `eb1ebc0` (5.9) |

**Diagnóstico e interno (não são políticas)**

| Chave | Leitura | Observação |
| --- | --- | --- |
| `EDEN_BACK_THREAD_STATS` (`0`/`1`/`2`) | `back_thread_stats.cpp:20-25`; `gpu_dirty_memory_manager.h:135` | predicado único `StatsEnvEnabled`; fora da L4 |
| `EDEN_TEXTURE_TABLE_STATS` | `compact_texture_table.h:381` (presente = liga) | fora |
| `EDEN_LIST_DIAG`, `EDEN_LIST_DIAG_*` | `video_core/list_diag/config.h`, resolvedor próprio, `BeginSession` | **fora**; a L4 só lhe entrega `held_write_merge` e `held_write_grain` já resolvidos (`core.cpp:308-309`), como hoje |
| `EDEN_WINDOW_TITLE` | `yuzu_cmd/yuzu.cpp:233`, `emu_window_sdl3.cpp:38` | interno do frontend |

**Escolhas que vêm de `Settings` (não do ambiente)**

| Setting | Lido | Efeito | Fronteira |
| --- | --- | --- | --- |
| `gpu_accuracy` (`settings.h:503`) | `Settings::UpdateGPUAccuracy()` no `GPU::Start` (`gpu.cpp:261`, e de novo a cada fim de command list, `:206`) e `IsGPULevelHigh()` a cada uso | nível High: split desligado, partes de `accuracy_parts.h`, queries precisas, renderização condicional, fences, DMA Safe (`architecture-plan.md` 3.5) | **uso** (dinâmico) |
| `dma_accuracy` (`settings.h:517`) | `IsDMALevelDefault/Safe` em `MaybeStart` | decide se o split pode rodar | partida/uso |
| `disable_buffer_reorder` (`settings.h:721`) | `vk_buffer_cache.cpp` (`CanReorderUpload`), a cada cópia | desliga a reordenação de uploads | **uso** |
| `renderer_backend` | `gpu_split.cpp:79-80` | o split só roda em Vulkan | partida |

### 5.3 O recorte mínimo e as exclusões (item 2)

**Onda 1 (este item): `held_write_grain` e `held_write_merge`.** Critério: fixo por processo; **uma** função de resolução; consumo trocável sem tocar fronteira de execução; o diagnóstico (`BeginSessionFromEnvironment`)
já recebe os dois valores resolvidos e **registra** sem reler (`list-diag-design.md` 12.1). `held_write_grain` é exigido por 5.1; `held_write_merge` entra porque já tem uma função única (`held_write_merge.h`) criada exatamente para
não haver duas leituras, e porque exercita no registro uma política **booleana** com apelido estrito, ao lado de uma de **três estados** com apelido numérico.

**Fica para depois, com o motivo:**

| Fora da onda 1 | Motivo |
| --- | --- |
| `split` | O modo pedido é fixo por processo, mas o **estado efetivo** muda a cada `MaybeStart` conforme `gpu_accuracy`, `dma_accuracy` e renderer (`gpu_split.cpp:78-92`, A7). Registrar só o pedido faria o resumo dizer `split=2` com o split parado. Precisa de "pedido" contra "efetivo" no registro. Aparece no resumo como `observed` |
| `gpu_accuracy`, `dma_accuracy`, `EDEN_GPU_HIGH_PARTS` | O nível é dinâmico (`IsGPULevelHigh()` a cada uso) e `accuracy_parts.h` combina máscara estática com nível dinâmico; o preset `accurate` exige o mapa completo dos efeitos do High (3.5). **Proibido neste item** |
| `disable_buffer_reorder` | `Setting` lida a cada cópia; migrar é mexer em caminho quente de upload recém-medido (T4.3) |
| `mme_jit` | Duas leituras com cachês diferentes (5.1): é bom candidato a onda 2, mas tocar `gpu_split.cpp` (fronteira) e `macro_turing_jit.h` junto com a criação do registro mistura dois riscos |
| `nx2_macro_refresh`, `inline_defer`, `flush_draws`, `native_frontend`, `vdec_eos_release_now` | Mecânicas e fixas por processo: **onda 2**, uma por commit, cada uma com a sua decisão de rigor (os seis silêncios de 5.1 viram erro; isso muda o comportamento só para entrada inválida, e cada um precisa declarar o seu desvio, como o D1) |
| `flush_draws` em particular | É numérica: precisa de `ParseNumber` fora de `list_diag/config.h` (mover para `common/`) e de um "padrão por classe de título", que o registro precisa expressar (`default_resolver`) |
| `nx2_resetfix` | É correção por identidade de shader: pertence à L5 |
| `EDEN_NO_HEAP_REUSE` | Semântica de **presença** (qualquer valor liga a investigação); migrar mudaria a regra. Fica e é só observada |
| diagnóstico, `EDEN_LIST_DIAG*`, `EDEN_BACK_THREAD_STATS`, `EDEN_WINDOW_TITLE` | Não são políticas |

### 5.4 O registro (item 3)

Em `src/common/policy.h` (header, sem `.cpp`; sem log, sem globais exceto o acessor de sessão de 5.5). A forma, não o código final:

| Campo de uma entrada | Conteúdo |
| --- | --- |
| `name` | nome estável, minúsculas, dígitos, `_` (`held_write_grain`) |
| `modes[]` | **só os implementados**: `name`, `classification` (`compat`, `experimental`, `validated`), `note` (a ressalva, ex.: `mitigation: G below 4 B or misaligned remains`) |
| `default_mode` | índice do padrão; **um** valor por política. Políticas com padrão por classe de título (`flush_draws`) entram na onda 2 com um `default_resolver` |
| `boundary` | `process`, `game`, `quiescent`, `use`; a onda 1 só tem `process`; o resolvedor **recusa** registrar uma entrada com fronteira que o consumo não respeita (a coluna é verificada pelo teste da fronteira, 5.7) |
| `alias` | `{variável, função pura valor → modo | erro}`; para o grão é o `ResolveHeldWriteGrain` de hoje (mesmo código, sem segundo parser) |
| `requires[]` | restrições entre modos: "o modo M desta política exige que a política P esteja em um destes modos". **Vazio em produção na onda 1**; o mecanismo é testado com um registro sintético (5.7) |

**Entradas da onda 1:**

| Política | Modos (classificação) | Padrão | Apelido | Fronteira | Nota |
| --- | --- | --- | --- | --- | --- |
| `held_write_grain` | `grain-4` (`experimental`: mitigação, `G` abaixo de 4 B ou desalinhado continua), `legacy-64` (`compat`: mantém o defeito conhecido, os `[!shouldfail]` do harness do diagnóstico) | `grain-4` | `EDEN_DIRTY_GRAIN`: `4` → `grain-4`, `64` → `legacy-64`, outro = erro | processo | o nome `experimental-4` **não** é aceito em lugar nenhum (decisão de 2026-11-07, `gpu_dirty_memory_manager.h:29-33`) |
| `held_write_merge` | `on` (`compat`), `off` (`compat`) | `on` | `EDEN_HELD_WRITE_MERGE`: `1` → `on`, `0` → `off`, outro = erro | processo | a junção é exata (mesmos bytes, mesma página de 4 KiB, `gpu.cpp:164-170`) |

Não existe preset selecionável na onda 1: há **um** preset implícito, `default` (os padrões do registro), e a origem `preset` do aceite de 5.1 (item 2) aparece como `default`. Não se cria `EDEN_POLICY_PRESET`
enquanto não houver um segundo preset (o `accurate` está proibido aqui); anunciar um modo que não existe seria o erro que 5.1 de `architecture-plan.md` proíbe.

### 5.5 A resolução (item 4)

**Entradas** (do mais fraco ao mais forte): o **padrão** do registro; cada **apelido** (`EDEN_DIRTY_GRAIN`, `EDEN_HELD_WRITE_MERGE`); **`EDEN_POLICY`**. As `Settings` **não** entram na resolução da onda 1 (nenhuma política migrada depende delas); aparecem no resumo como leitura.

**Gramática de `EDEN_POLICY`:** `nome=modo` separados por vírgula, nomes e modos **exatos** (sem espaço, sem maiúsculas). **Erros**, todos com o valor recebido e o que é aceito: variável vazia (no POSIX; no Windows `set X=` apaga a variável); item vazio
(`a=b,,c`, vírgula no fim); item sem `=`; nome desconhecido (lista os conhecidos); modo inexistente (lista os implementados); nome repetido (`a=x,a=y`, mesmo com o mesmo modo); modo que viola um `requires`.

**Três estados**, o mesmo padrão de `ResolveHeldWriteGrain` e de `list-diag-design.md` 12.2: **ausente** (padrão, sem linha de erro), **válido** (modo e origem) ou **inválido** (motivo). Cada entrada é um **todo**: `EDEN_POLICY` com **qualquer** erro não aplica **nenhum** dos seus itens (uma linha
de erro lista **todos** os problemas e termina com `EDEN_POLICY NOT applied`); um apelido inválido não aplica o seu valor. Um erro numa entrada **não** altera as outras (preserva o que o `EDEN_DIRTY_GRAIN` inválido faz hoje: padrão mantido, o resto intacto).

**Precedência e conflito:** `EDEN_POLICY` > apelido > padrão. Um apelido **válido** que o `EDEN_POLICY` sobrepõe, com outro modo, **não é erro**: vale o `EDEN_POLICY`, e o resumo diz `overrides EDEN_DIRTY_GRAIN=64` num `LOG_WARNING`. Se concordam, a origem é `EDEN_POLICY` e o apelido é dito redundante (`INFO`).

**Origem:** `default`, `EDEN_DIRTY_GRAIN` / `EDEN_HELD_WRITE_MERGE` (apelido), `EDEN_POLICY`. O `HeldWriteGrainOrigin` ganha o valor `Policy`; os textos de hoje (`default`, `EDEN_DIRTY_GRAIN`, `invalid EDEN_DIRTY_GRAIN, default kept`) **não mudam**.

**Quando e onde:** o instantâneo é uma função com `static` local (como `SessionHeldWriteGrain`), resolvido no **primeiro uso** (o `System` já o usa antes de o log existir, `core.cpp:308`), **sem log dentro**; os problemas ficam **no instantâneo** e o `GPU::Start` os emite (5.6). Fronteira = **processo**: mudar uma escolha exige reiniciar o processo, e o resumo diz isso. Uma segunda partida no mesmo processo
reanuncia o **mesmo** instantâneo.

**D1 (o único desvio, declarado):** a regra de hoje de `EDEN_HELD_WRITE_MERGE` é "ausente, ou primeiro caractere ≠ `0`, liga" (`held_write_merge.h:16-18`). O apelido estrito aceita `0` e `1`. Diferem só os valores **que começam por `0` e não são exatamente `0`** (`00`, `0abc`): antes desligavam a junção, agora são erro e a junção fica **ligada** (o padrão), com `LOG_ERROR`. Qualquer outro texto (`off`, `no`, `2`) já ligava e continua ligando, agora com erro visível. O teste enumera esse conjunto como **a** diferença (5.7).
Se o revisor não aceitar o desvio, a alternativa é manter a regra antiga para o apelido, o que mantém o silêncio de 5.1; eu não a escolho.

### 5.6 O consumo (item 5)

- **Tipos:** o instantâneo tem campos tipados por política: `enum class HeldWriteGrain { Grain4, Legacy64 }` e `bool held_write_merge`, mais um vetor de índices para o resumo. Nada de busca por nome ou mapa fora da resolução. O acessor de produção é `Policy::Session()` (uma referência a um `static`).
- **`core/gpu_dirty_memory_manager.h`:** `SessionHeldWriteGrain()` e `SessionDirtyGrain()` **mantêm a assinatura** e passam a ler o instantâneo; `ResolveHeldWriteGrain` continua, como o analisador do apelido da entrada. O construtor do gerenciador (`:168`) e `back_thread_stats.cpp` **não mudam**.
- **`video_core/held_write_merge.h`:** `SessionHeldWriteMerge()` mantém a assinatura e lê o instantâneo; `ResolveHeldWriteMerge` vira o analisador estrito do apelido. `gpu.cpp:172` e `core.cpp:308-309` **não mudam**.
- **O que muda de fato:** as duas funções `Session*` deixam de ter cada uma o seu `static` com `getenv`; um só `static` resolve as duas. **Prova de que o valor é o mesmo:** o teste de equivalência (5.7) cruza cada entrada possível dos dois apelidos contra uma **cópia congelada** dos resolvedores de hoje (padrão do `list_diag_legacy_manager.h`), e o único conjunto que difere é o de D1.
- **Custo (`AGENTS.md` 5.10):** o grão é lido na construção de cada gerenciador e nas linhas de log; a junção, uma vez por lote de invalidação (`gpu.cpp:172`), não por draw. O que roda no caminho comum passa a ser: a guarda do `static` do instantâneo em vez de duas (uma por política) e um `getenv` de `EDEN_POLICY` por processo. **Nada por draw.** Hipótese: custo não mensurável; o A/B de 5.8 confere.

### 5.7 A observação (item 6)

**Onde e quando:** uma função `Policy::Announce(snapshot, settings)` chamada no `GPU::Start`, **logo depois** da linha `held_write_grain` existente (`gpu.cpp:262-271`) e antes de `ListDiag::LogStartup()`, porque ali o log existe (o motivo de hoje). Ela emite, **uma vez por partida**, as linhas abaixo; a função que gera o texto é **pura** (instantâneo → texto), testada por igualdade.

```
[Policy] effective: held_write_grain=grain-4 (origin: default; experimental: mitigation: G below 4 B or misaligned remains; boundary: process), held_write_merge=on (origin: default; compat; boundary: process)
[Policy] observed (set in the environment, not owned by the registry): EDEN_GPU_SPLIT=1, EDEN_FLUSH_DRAWS=256, EDEN_CPU_WRITE_PAGES=8 (rejected experiment)
[Policy] settings at start: gpu_accuracy=High, dma_accuracy=Default, disable_buffer_reorder=false, renderer_backend=Vulkan; the split and the accuracy level can change while the game runs
[Policy] changing a policy needs a restart of the process (boundary: process)
```

- **Nível:** `INFO` quando não há problema; `WARNING` para apelido sobreposto; **`ERROR`** para qualquer entrada inválida (uma linha com todos os problemas, valor recebido, motivo, o aceito e `... NOT applied`). A linha `observed` só existe se houver variável conhecida definida; lista **nome e valor bruto**, sem afirmar efeito (o registro não as possui).
- **As linhas antigas ficam:** `held_write_grain = ...` (`gpu.cpp:262-271`) e a do relatório (`back_thread_stats.cpp:386-391`), gerada agora a partir do instantâneo **com o mesmo texto** (teste por igualdade contra `DescribeHeldWriteGrain` de hoje). Destino: saem quando os scripts do planejador passarem a ler `[Policy]`.
- **Limite declarado:** a lista `observed` só conhece os nomes do inventário; uma variável digitada errada (`EDEN_GPU_SPLITT`) **não aparece** (varrer o ambiente inteiro é fora, como em `list-diag-design.md` 12.2). O resumo de `Settings` é o valor **no início**; `gpu_accuracy` pode mudar depois.
- **`vibeden.ps1` e o `.info`:** o `.info` hoje traz commit, árvore e as variáveis do perfil (`vibeden.ps1:272-293`). O desenho acrescenta ao cabeçalho as linhas `[Policy]` do log (um `Select-String` no log copiado, mudança **mecânica** no script, com um aviso `# WARNING: no [Policy] line in this log` quando faltar, como já existe para o CSV de quadros). Um `vibeden.ps1` novo só chega ao `vibeden-tools` quando o usuário o copia (`AGENTS.md` 7).
- Contador no `EDEN_BACK_THREAD_STATS`: **não** (saber o modo ativo não exige contador por uso; o item 3.5 do plano pede contador por política, mas as duas da onda 1 já têm: o do guarda do grão e os lotes de invalidação).

### 5.8 Testes e mutações (item 7)

**Local:** `src/tests/common/policy.cpp` (novo, entra no `tests/CMakeLists.txt` como os demais) e `tools/policy-harness/run.sh` e `mutants.sh`, no formato do `upload-reorder-harness`: o mesmo arquivo Catch2 compilado em `-O2` e ASan+UBSan, ordem declarada e aleatória (11 e 12). O `list-diag-harness` (135/132/3) **continua a rodar**: ele inclui `gpu_dirty_memory_manager.h`.

**Casos (cada um deve falhar sem o código correspondente):**

1. **Resolução, pura, com leitor injetado:** padrão sem variável; cada apelido válido; `EDEN_POLICY` válido; precedência (`EDEN_POLICY` sobre apelido, discordando e concordando; apelido sobre padrão); cada erro da gramática de 5.5 (um caso por erro); erro numa entrada não altera as outras; `EDEN_POLICY` com um item bom e um ruim aplica **nenhum**; um apelido inválido mantém o padrão **e** não toca a outra política.
2. **Restrição entre modos:** com um registro **sintético** de duas políticas e um `requires`, o modo proibido é erro e o permitido passa; o registro de produção não tem `requires` (o teste afirma isso, para não deixar o mecanismo sem uso passar despercebido).
3. **Equivalência com hoje, por política:** a tabela de entradas `{ausente, "4", "64", "8", "", " 4", "04", "0x4", "64 "}` para o grão e `{ausente, "0", "1", "00", "0abc", "off", "no", "2", ""}` para a junção, contra a **cópia congelada** dos resolvedores de hoje (`policy_legacy_l4.h`). O efeito (modo) é igual em tudo, **exceto** o conjunto D1 (`"00"`, `"0abc"`), enumerado no teste como a única diferença. Para o grão, o **texto** de `DescribeHeldWriteGrain` é igual byte a byte.
4. **Instantâneo por processo:** `Session()` devolve a mesma referência e **não** relê o ambiente (o teste altera a variável entre duas chamadas); duas partidas no mesmo processo produzem o **mesmo texto** de resumo.
5. **Fronteira:** o registro de produção só contém `boundary = process`, e o resolvedor recusa uma entrada com fronteira que o teste declara não suportada (registro sintético).
6. **Anúncio:** igualdade de texto de cada linha de 5.7 (padrão, apelido, `EDEN_POLICY`, sobreposição, erro, `observed` com e sem `EDEN_CPU_WRITE_PAGES`, `settings`); o nível de cada caso (função pura que devolve o nível).
7. **Caminho real do ambiente:** o `run.sh` roda o binário `-O2` **quatro vezes** com o ambiente real: sem variável, `EDEN_DIRTY_GRAIN=64`, `EDEN_POLICY=held_write_grain=legacy-64`, e um valor inválido; o teste de ponta a ponta lê `Session()` e compara com `POLICY_EXPECT_*` (um `getenv` de verdade, que os casos puros não exercem).

**Mutações** (sobre cópias do header, como o `upload-reorder-harness`; um `sed` que não muda nada para o script; cada caso alvo rodado sozinho; falha de compilação não conta):

| Mutação | Casos que devem cair |
| --- | --- |
| precedência trocada (apelido sobre `EDEN_POLICY`; padrão sobre apelido) | 1 |
| `EDEN_POLICY` ignorado / apelido ignorado | 1, 7 |
| nome desconhecido aceito; modo inexistente aceito; nome repetido (o último vence em silêncio); item vazio ou vírgula final aceitos | 1 (um caso por erro) |
| aplicação pela metade (`EDEN_POLICY` com erro aplica os itens bons) | 1 |
| um apelido inválido derruba a outra política | 1 |
| `requires` não aplicado; fronteira não verificada | 2, 5 |
| padrão do grão ou da junção trocado | 3, 4, 7 |
| mapeamento modo → tipo trocado (`grain-4` ↔ `legacy-64`) | 3, 7 |
| regra estrita da junção revertida para a antiga | 3 (o conjunto D1 passa a ser vazio) |
| `Session()` relê o ambiente a cada chamada | 4 |
| origem, classificação ou nota erradas no texto; nível `INFO` num erro; `observed` sem uma variável definida; texto da linha antiga diferente de `DescribeHeldWriteGrain` | 6, 3 |
| `Announce` imprime o apelido como origem `EDEN_POLICY` | 6 |

**Contagem esperada:** da ordem de 30 casos, 20 a 25 mutações. **A recontar na entrega**, como no T4.3.

### 5.9 Destino de cada chave (item 9)

| Chave | Destino | Condição de saída ou o que o derrubaria |
| --- | --- | --- |
| `EDEN_DIRTY_GRAIN` | **apelido** de `held_write_grain` | Sai no marco em que todo perfil do `vibeden.local.psd1` usar `EDEN_POLICY` e o planejador não ler mais a linha antiga; até lá, o uso do apelido imprime `prefer EDEN_POLICY=held_write_grain=...` no resumo. Sem data: **condição** |
| `EDEN_HELD_WRITE_MERGE` | apelido de `held_write_merge`, mesma condição | idem |
| `EDEN_POLICY` | **permanente** (a interface da L4) | — |
| `EDEN_CPU_WRITE_PAGES` | **remover do código** (experimento rejeitado em `env-switches.md`: deixa o jogo "parecendo 10 FPS") em item **mecânico** próprio; até lá, `rejected` no resumo | uma medição nova que a reabilite |
| `EDEN_INLINE_DEFER`, `EDEN_NX2_VDEC_EOS_RELEASE_NOW` (experimentos / a confirmar) | onda 2: migram **com** destino (política documentada, ou remoção) decidido pelo planejador no item deles | — |
| `EDEN_NX2_RESETFIX` | **L5** | — |
| `EDEN_GPU_SPLIT`, `EDEN_GPU_HIGH_PARTS`, `gpu_accuracy` | seguem como estão; migram só com o desenho de fronteira e o mapa do High (3.5) | — |
| `EDEN_NO_HEAP_REUSE`, diagnóstico, `EDEN_WINDOW_TITLE` | **permanentes**, fora da L4 | — |
| `EDEN_NATIVE_AMPERE_KEYS`, `EDEN_CORE_SPREAD` (só comentário) | **apagar o comentário** em item mecânico (o código que as lia já saiu) | — |

