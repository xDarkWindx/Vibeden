# L4 mínima: registro de políticas (pedido de desenho)

**Resumo normativo (2026-11-07; corrigido em 2026-11-09).** **Marco da onda 1 vencido (5.20).** Desenho aprovado em 5.14;
onda 1 implementada (5.15: `held_write_grain` e `held_write_merge`); diff revisado em 5.16, com os deltas R1/R2/R3 fechados
em 5.18 a 5.20; MSVC e A/B em 5.17. O `logic_error` de metadados é aceito, sem exigir checagem em compilação nesta onda.
Uso e regras das variáveis: `env-switches.md`. O rumo está em `architecture-plan.md` 3.5 e 5.1 (passo 2). A onda 2 (migrar
as chaves de 5.9 que ainda são `getenv` direto) não tem pedido.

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

### 5.14 Revisão do desenho (revisor, sobre `3431e35`, 2026-11-07)

**Veredito: aprovado com os ajustes obrigatórios abaixo. Pode seguir para implementação em prompt próprio;
não precisa de outra rodada de desenho para esses ajustes delimitados.** Revisados `82ef726`, 5.13 e os
consumidores atuais. Esta seção prevalece sobre as alternativas e promessas amplas de 5.0–5.12. Nenhum
código foi implementado; não foram executados harness da L4, build do emulador ou A/B nesta revisão.
Só documentação foi alterada.
Evidência e limites em `history/reviewer-2026-11.md` **9**; revisão independente do CI em **10**.

#### 5.14.1 Decisões dos quatro pontos de 5.13

1. **Camadas: aceitar a separação proposta, completando a quebra do ciclo.** `common/policy.h` contém só
   a máquina genérica pura: entradas, estados de resolução, gramática, precedência, validação de candidatos,
   problemas e metadados. **Não inclui `core`, `video_core`, `Settings` nem logging.** As duas entradas de
   produção, a projeção tipada e o único `Session()` ficam em **`core/policy_registry.h`**, ainda leve e
   testável sem o emulador. Esse header não pode incluir o gerenciador nem o wrapper de junção que o consomem.

   Extrair para uma folha **`core/held_write_policy.h`** os tipos e helpers puros do grão que hoje estão em
   `gpu_dirty_memory_manager.h:29-110`: manter **`Core::DirtyGrain`** como o único enum semântico do grão e
   **`Core::HeldWriteGrain`** como o resultado estruturado existente. Não criar o segundo
   `enum class HeldWriteGrain` proposto em 5.6. A folha também abriga o analisador puro estrito da junção;
   o registro não depende de `video_core/held_write_merge.h` para obtê-lo. Preservar os nomes públicos do
   grão e as assinaturas dos acessores `Session*`; adaptadores de análise não duplicam a regra lexical.

   Dependências escolhidas: `common/policy.h` e a folha → apenas common/stdlib; `core/policy_registry.h` →
   máquina genérica + folha; `core/gpu_dirty_memory_manager.h` e `video_core/held_write_merge.h` → registro.
   O wrapper de junção encaminha a resolução/seleção, sem um segundo `static` ou `getenv`. Todos chegam
   ao mesmo snapshot `const` por processo. O log continua num adaptador de `gpu.cpp`, fora da máquina pura.
2. **`observed`: aceitar o rótulo explícito.** A própria linha deve dizer **`raw values, effect not
   interpreted; not owned by registry`**. Não anunciar `EDEN_GPU_SPLIT=x` como modo efetivo nem apresentar
   ambiente atual como prova do valor já cacheado por outro subsistema. `EDEN_CPU_WRITE_PAGES`, se presente,
   aparece como experimento rejeitado **ainda implementado fora do registro**; `rejected` não significa que
   a L4 o desligou. Sem migração, validação nova ou mudança de efeito dessas variáveis neste item.
3. **A/B proporcional: aceitar um par FE para triagem e para um aceite limitado à janela**, se valores
   efetivos e workload forem equivalentes, não houver surpresa e a resolução permitir decidir o orçamento.
   Não exigir automaticamente a repetição de quatro rodadas do T4.3: aqui não muda sincronização, grão ou
   algoritmo para entradas válidas existentes. Repetir alternando se houver regressão inesperada, ambiguidade,
   ruído que não resolva 5% ou necessidade de sustentar conclusão mais forte (`AGENTS.md` 7). Registrar
   "não foi demonstrada regressão na janela", nunca "sem custo". O pai é o anterior ao primeiro código da
   L4. Bananza e A/B de todas as opções não são requisitos novos desta migração.
4. **`.info`: aceitar como auxílio, sem dependência circular de aceite.** Extrair do **log já copiado**
   (`vibeden.ps1:269`), com busca literal por `[Policy]` ou expressão escapada; `[Policy]` sozinho como regex
   é uma classe de caracteres. Guardar todas as linhas/blocos na ordem, com seus timestamps, inclusive
   problemas e mais de uma partida; não conservar só o primeiro resumo. Ausência gera o aviso proposto,
   sem inventar valores efetivos a partir do perfil. A entrega informa que o usuário precisa copiar o script
   para `vibeden-tools`. O log do emulador é a referência e permite validar 5.10 mesmo com o script antigo.

#### 5.14.2 Respostas às seis perguntas de 5.12

1. **Todo-ou-nada por entrada: aceito.** `EDEN_POLICY` inteiro é uma transação; cada apelido é uma entrada
   independente. Padrão < apelidos válidos < `EDEN_POLICY` válido. Erro em `EDEN_POLICY` descarta todos os
   seus itens e preserva a base de padrões/apelidos; não volta tudo ao padrão. Apelido inválido não desfaz
   outro válido. Continuar com a base válida é a semântica declarada, acompanhada de erro visível.
2. **D1 aceito**, com erro para todo valor presente diferente de `0`/`1`, inclusive vazio. A diferença de
   **efeito** com o código antigo é a classe inteira **"começa com `0`, mas não é exatamente `0`"**:
   `00`, `0abc`, `0 `, `0x0`, etc. São exemplos, não uma lista fechada de duas strings. Nessa classe passa
   de off para on por fallback; outros textos já davam on, agora com erro. Sem alterar o padrão on ou os
   valores válidos. Nenhum outro endurecimento lexical de chaves externas entra nesta onda.
3. **Máquina em common; políticas/snapshot em core; tipos na folha**, conforme 5.14.1. Não escolher um
   header único que importe o gerenciador para common nem deslocar as políticas do core para video_core.
4. **`grain-4` como `experimental`: aceito mesmo sendo padrão**, com nota de mitigação e seu limite. Isso
   não retira as verificações existentes de escritas alinhadas; não é garantia geral contra G/A/M.
   `legacy-64` fica `compat`, explicitando o defeito conhecido. `experimental-4` continua nome rejeitado,
   não modo/alias novo. Classificação e ser padrão são fatos distintos.
5. **Split fora: aceito.** Seu pedido estático não é o estado efetivo condicionado por renderer/High/DMA
   (`gpu_split.cpp:70-105`). Nem `Settings`, High, MME JIT ou as demais chaves são migrados nesta onda.
   O resumo de Settings é uma seleção identificada **no início**, não o estado efetivo permanente da GPU.
6. **Manter as linhas antigas: aceito**, sem removê-las junto do registro. Compatibilidade byte a byte
   aplica-se às entradas antigas sem novo override efetivo, inclusive erro de grão que realmente mantém
   o padrão. Um valor selecionado por `EDEN_POLICY` precisa de origem/texto novos corretos, conforme abaixo;
   não forçar um texto antigo falso. A condição de retirada de 5.9 continua válida.

#### 5.14.3 Resolução, origem e lifetime: fechar estes casos antes de codar

**Erro de entrada e origem efetiva são fatos separados.** O snapshot guarda os problemas das entradas
rejeitadas mesmo se outra entrada válida define o mesmo campo. Os valores brutos/erros persistentes são
possuídos pelo snapshot (`string`, não ponteiros emprestados de `getenv`/leitor temporário). Um alias
inválido não vira origem `EDEN_POLICY`, nem impede esse override válido. `HeldWriteGrainOrigin::Policy`
deve ser tratado também por `DescribeHeldWriteGrain`, `HeldWriteGrainOriginName` e quem decide o nível
do anúncio, preservando o comportamento antigo quando não há override novo.

| Entradas | Resultado exigido |
| --- | --- |
| Sem variáveis | grain-4/on, ambas default; nenhum erro |
| `EDEN_DIRTY_GRAIN=8`, `EDEN_HELD_WRITE_MERGE=0` | grain-4/default com erro do grão; merge off/alias intacta |
| Alias grão 64; `EDEN_POLICY=held_write_grain=grain-8,held_write_merge=off` | descartar **toda** `EDEN_POLICY`; legacy-64/alias e merge on/default, erro explícito |
| Alias grão 64; `EDEN_POLICY=held_write_grain=grain-4` | grain-4/Policy, warning de override do alias válido |
| Alias grão 4; mesmo override grain-4 | grain-4/Policy, alias redundante em INFO |
| Alias grão 8; `EDEN_POLICY=held_write_grain=legacy-64` | legacy-64/Policy **e** erro do alias; nunca dizer "default kept: grain-4" como configuração final |
| Alias merge `00`; `EDEN_POLICY=held_write_merge=off` | off/Policy **e** erro do alias; não dizer que o modo final é on/default |

O erro de alias sem override pode continuar usando a linha antiga, que é verdadeira nesse caso. Havendo
override válido, emitir sua origem efetiva e o erro da entrada descartada separadamente; não usar o
`InvalidAlias` antigo como único estado da configuração inteira. A linha periódica do grão
(`back_thread_stats.cpp:382-391`) e o diagnóstico (`core.cpp:308-309`) devem concordar com o consumidor,
inclusive quando a interface nova seleciona 64 B.

**D2, captura comum: aceitar e declarar o instante de congelamento.** Hoje o grão é capturado durante a
construção dos gerenciadores de `System::Impl` (`core.cpp:114-123`, `:537`, `:575`), enquanto a junção tem
seu próprio primeiro uso. Com o snapshot único, **o primeiro acesso a qualquer política congela ambas**,
inclusive a junção antes do seu primeiro consumidor. Isso preserva os valores com ambiente definido antes
de iniciar o processo e estável até a captura; não preserva uma alteração programática do ambiente entre
os dois primeiros usos antigos. Essa alteração não será interface de reconfiguração da L4. D1 é o único
desvio de valores **sob essa premissa**, não o único efeito observável possível da reorganização. Registrar
D2 na entrega e testar a captura comum, sem setter/reset de produção. `vibeden.ps1:222-236` já define o
perfil antes de criar o processo, portanto não depende da janela antiga.

Correção de referência temporal de 5.1/5.13: `core.cpp:308-309` é o setup da aplicação, **não** o construtor
nem prova de que o log ainda inexiste ali. A captura antecipada do grão decorre dos gerenciadores; o SDL
constrói `SdlState`/`System` antes de `Log::Initialize` (`yuzu_cmd/yuzu.cpp:178-208`). Manter a resolução
sem log e o anúncio no `GPU::Start` continua sendo a escolha correta.

**`requires`: aceitar o campo/mecanismo previsto, vazio em produção nesta onda.** Validar o candidato
**completo** de `EDEN_POLICY` contra a base válida, depois de analisar todos os itens, independentemente
da ordem textual. Não rejeitar `a=x,b=y` por verificar `a` antes de aplicar `b`; não ajustar outro modo
automaticamente para satisfazer uma restrição. Uma violação descarta a transação inteira e devolve a base.
Os testes sintéticos usam padrões/base válidos e incluem as duas ordens, rejeição e rollback. Interações
de restrições entre vários aliases/presets devem ter desenho próprio **antes** de pôr tais restrições nas
entradas de produção; o teste sintético não demonstra suporte geral a elas. Erro de metadados do registro
não é entrada do usuário: validar defaults, índices e referências; não produzir snapshot que pareça válido
com índice inválido ou modo ausente. Fronteira declarada `process` é verificação de metadados, não prova
automática da fronteira respeitada pelo consumidor.

**Observação tem entradas próprias.** A geração de mensagens/níveis é pura sobre snapshot + valores raw
observados + Settings no início. O adaptador coleta esses últimos fora do resolvedor; não há `getenv`,
Settings ou log escondidos no formatador puro. Na segunda partida, **os campos L4 permanecem congelados**;
os raw/Settings podem diferir legitimamente. Corrigir o teste de "mesmo texto" de 5.8: exigir o mesmo
bloco efetivo L4, não identidade do resumo inteiro em duas partidas com Settings diferentes. Nada da
partida reabre o snapshot por processo. Não adicionar consulta por string/mapa no caminho comum.

#### 5.14.4 Provas necessárias na implementação

As famílias de 5.8 ficam, com os ajustes abaixo; números de casos/mutações continuam estimativas a recontar.

- **Consumidores reais:** um teste só de `Policy::Session()` não prova a migração. Incluir os headers reais
  e conferir `Core::SessionHeldWriteGrain()`, `SessionDirtyGrain()`, um gerenciador construído **sem grão
  explícito** (`Grain()`), e `VideoCommon::SessionHeldWriteMerge()` contra esperados externos literais.
  Usar o stub já delimitado de device memory/log do harness do diagnóstico onde necessário; não criar
  cópias do registro, dos wrappers ou do gerenciador. O vínculo de `GPU::InvalidateGPUCache`/anúncio,
  que só compila no Windows, continua revisão de adaptador + integração real, sem fingir execução na nuvem.
- **Mutações de migração:** voltar **separadamente** cada wrapper de produção ao `getenv` antigo deve
  derrubar o teste com apenas `EDEN_POLICY` definido. Remover a leitura do registro do construtor default
  deve derrubar o teste de grão. Trocar o anúncio pela fonte antiga não pode passar só porque o formatador
  puro continua correto: o encaminhamento real é conferido no diff/log Windows. Não contar mutação de
  índice ou parser como prova da ligação de um wrapper que não foi alterado.
- **Ambiente controlado:** os quatro processos de 5.8 são o mínimo, não cobertura suficiente da junção.
  Acrescentar alias merge 0, Policy merge off, conflitos/concordância e a matriz de erros/overrides acima.
  Limpar explicitamente `EDEN_POLICY`, os dois aliases e os `POLICY_EXPECT_*` herdados antes de definir cada
  cenário. No list-diag, limpar `EDEN_POLICY`/alias de merge para as rodadas históricas dos dois grãos.
  Não declarar rodada default se ela herdou um override da máquina.
- **Snapshot por processo:** testar em processo dedicado, com ambiente inicial controlado, **duas unidades
  de tradução** chegando ao mesmo `Session()` (mesma referência e mesmos valores), mesmo após alterar o
  ambiente entre as chamadas. Incluir D2: primeiro acesso via grão, mudança do alias de merge, primeiro
  acesso via merge; continua o valor capturado junto com o grão. O consumidor criado depois também usa o
  valor original. Mutação que cria
  um snapshot privado por TU, além da releitura, precisa falhar. As alterações de ambiente ficam isoladas
  desse modo; não poluir a bateria inteira ou depender da ordem em que outro teste inicializou o `static`.
  Scripts devem conferir seleção/contagem, não aceitar processo que não executou caso algum.
- **Ferramentas:** apagar binários antes de compilar e propagar falha de build/listagem/execução. No
  mutador novo, exigir alteração aplicada, compilação e pelo menos um caso selecionado que falhe por
  mutação; sobrevivência e falha de compilação não são aceite. Registrar nomes/contagens, não só exit code.
- **Legado e D1:** congelar os resolvedores antigos **só no oráculo**; preservar as provas do grão e das
  três falhas residuais. Atualizar explicitamente o teste de junção do list-diag (`list_diag.cpp:4993-5000`),
  que hoje exige `00 → off`: passa a on + erro de alias conforme D1, mantendo a prova de fonte única.
  Não remover essa asserção sem substituí-la, nem conservar o parser permissivo como segunda fonte de produção.
  Uma tabela finita de strings é amostragem, não "cada entrada possível"; testar representantes da classe D1.
- **Mensagens:** conferir origem selecionada, erros de entradas descartadas, classificação, ressalva e
  nível; erro continua ERROR mesmo com override válido. `observed` identifica raw, e Settings diferentes
  em duas partidas não mudam o bloco efetivo da L4. Manter a prova byte a byte do texto antigo nos cenários
  compatíveis; novos cenários Policy têm esperados próprios. Não retirar a seleção `[!shouldfail]` residual
  do list-diag nem transportar essas tags para erros esperados do parser.

O acessor único é uma **instância** a menos, não prova de uma guarda a menos por chamada: cada acesso ao
snapshot ainda pode conferir o `static`. Declarar esses acessos no custo e não vender redução de custo
antes do A/B. Os arquivos de teste/headers novos precisam entrar nas listas CMake aplicáveis; o alvo
integrado MSVC é `tests`, com `YUZU_TESTS=ON` e filtro de políticas documentado na entrega.

#### 5.14.5 Escopo e recomendação de codador

**Onda 1 continua somente grain/merge.** Não criar presets selecionáveis, migração de Settings, remoção do
experimento de páginas, L5 ou onda 2 de passagem. `EDEN_POLICY` não aceita nomes/modos ainda não migrados
só porque aparecem em `observed` ou no plano de arquitetura. Um único preset implícito default é suficiente.
5.2 inventaria as chaves de ambiente, mas sua tabela de quatro Settings é **recorte**, não inventário
completo das escolhas GPU/memória: há, por exemplo, `use_asynchronous_gpu_emulation` (`settings.h:480`),
`gpu_fence_behavior` (`:525`) e `use_reactive_flushing` (`:596`). Permanecem fora; não anunciar inventário ou
resumo efetivo completo de Settings. A migração dessas fronteiras requer conferir seus consumidores no
item próprio, antes de tratá-las como políticas ou implementar um preset accurate.

**Implementação sugerida: GPT-6.1 Terra, esforço medium, velocidade Standard quando disponível.**
O contrato fica fechado nesta revisão, são dois campos fixos por processo, sem novo algoritmo de coerência,
worker ou fronteira dinâmica; resolução, projeção e formatação podem ser verificadas fora do emulador com
testes sensíveis e processos controlados. Isso permite tentar um codador menor sem usar a classe contrato
como justificativa automática para high. **Alternativa de fluxo/cota:** Sonnet 5.5 medium. Não escolher
Haiku/low para a entrega inteira: transações, origem independente dos erros, integração entre headers e
isolamento dos testes exigem mais do que edição mecânica. Haiku cabe nos ajustes isolados já prescritos de
texto/perfis; não criar novas passagens entre agentes só para separá-los.

**Escalar para Sol high/Standard ou Sonnet high** se houver falha sem causa após isolamento, problema
persistente de instanciação/lifetime ou divergência entre registro e consumidor. Uma contradição que exija
mudar mecanismo/escopo volta ao planejador/revisor, não se resolve só elevando esforço. É recomendação
operacional, não garantia de capacidade ou economia de franquia; pesquisa já guardada em `history/model-selection.md`,
sem novo benchmark nesta revisão. Nenhuma configuração/modelo foi trocado automaticamente.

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
