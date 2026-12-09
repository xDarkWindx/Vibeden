# Status vivo do Vibeden

Painel único de estado. **Sobrescreva no lugar**; concluiu → tira. O histórico fica no `git`.
Tarefas abertas entre sessões que precisem de desenho/parecer ficam em `docs/tasks/<item>.md` (apagar com `git rm` ao
fechar).

Atualizado: 2026-12-09 · `main` em `f29acd0c` (promovido a pedido, por fast-forward)

---

## 1. Foco e fila agora

**Marco principal:** Ocarina a **~60 FPS (16,7 ms)** embaixo da sacada (hoje ~31–32 ms), sem `if` por jogo e sem
piorar FE, Bananza ou Pokopia. A `GPUBack` do Ocarina não tem um único gargalo gigante — o ganho vem de entregas
médias somadas e desserialização.

**Diretrizes ativas:**
- **Desserialização na frente:** boas mudanças estruturais que simplificam ou destravam gargalos futuros ficam dentro
  do orçamento mesmo sem ganho imediato no quadro; defeitos de contrato/implementação se corrigem.
- **Auditoria de caminho quente antes de codar:** toda correção de contrato/concorrência confere frequência de travas,
  atômicos e *false sharing* (preferindo *wait-free*, pré-filtro ou 1×/draw antes de aceitar regressão).

| Prioridade | Item | Estado / próximo passo | Com quem |
| --- | --- | --- | --- |
| **1** | **Pós-desserialização (`GR-D1`, `BW3`, `T2` e caminho rápido de escrita)** | Promovidos a padrão no `dev` (`guest_read_protection=owner`, `cpu_write_buffer_notice=self`, `cpu_write_texture_notice=map`) com `GR-D1` corrigido, aviso de `UniformPool` na fase 2B do `BW3` e `HeldWriteMirror` inlined sem `LOCK OR`; validado no Ocarina (`28,1 ms`, `>40 ms 0/min`, `1% low 27,0 FPS`) e FE (`30,6 ms`, `>50 ms 0/min`) | Concluído no `dev` |
| **1b** | **`feedback_barrier=written` (novo padrão no `dev`)** | Draw que amostra o depth ligado não encerra mais o render pass se o passo não gravou depth/stencil (~36k fins/s no Ocarina). A/B `medio` mesmo build: Ocarina `always` 40,4 → `written` 48,3–49,3 FPS (`>40 ms` 142 → 3–17/min, `1% low` 20,9 → 24–31); FE 44,7 (neutro). Agora `GPUBack` e thread do jogo ~19 ms/quadro cada: próximo alvo | Planejador / Windows |
| **2** | **Ocarina: recuperar ~5 ms do `macro_query_reads=exact`** | P1 já padrão; falta otimizar além de P1 (em investigação) | Planejador |
| **3** | **Temas Qt (`ui/temas-v1` integrado ao `dev`)** | Validar visual/A-B no Windows; próximo item `4.1b` (tela do buscador) após `--scrape-metadata` | Windows / Planejador |
| **4** | **Ocarina em `gpu_accuracy=High` sem grama/galhos** | Defeito visual relatado sem triagem (precisa build, log e comparação contra `Low`/Fritchii) | Windows |
| **5** | **Pendências da revisão AMD/JIT** | Codadas no `dev`, fora do `main`: `3cf42171` (reserva recusada, `SetHeapSize` e `MapPhysicalMemory` que falham vão ao log com o `memory_layout_mode`) e `c1374ad4` (saíram os 4 casos de dynarmic que não discriminavam). Falta no Windows: `tests -Filter '[dynarmic]'` (4 casos) e 1 partida do Bananza em `Memory_8Gb` (hipótese: o jogo pode se dimensionar por `svcGetInfo` e morrer sem pedido recusado; aí a linha não sai) | Windows |
| **6** | **Verificação quebrada no `dev` (achada em 2026-12-09, igual com e sem o diff do dia)** | `gpu-written-lists-harness`: 1 de 119 casos falha (`src/tests/video_core/guest_write_notice.cpp:1578`, despejo por colisão do `UniformPool`: falha também no `tests` do Windows?); `storage-cache-harness` não extrai (`extract.py:65`); `stats_sites.py --check` 8 problemas (tabela velha). Relato do codador, não conferido: `command-list-harness` não compila (fmt do sistema) e `fingerprint.sh check` acusa `translation_revision 9 -> 10`, 3 mudanças. `msvc-check` não dá veredito para `vk_graphics_pipeline.cpp`, `vk_pipeline_cache.cpp`, `vk_texture_cache.cpp` nem para o dynarmic (cabeçalhos ausentes): só o build do Windows | Codador |

---

## 2. Próxima rodada no Windows (pronto no `dev`)

- **Rodada Windows FE + Ocarina (padrões `medio`, imagem conferida, `0` mismatches em `pool-verify` e `exact_query_flush=verify`):**
  - `held_write_answer=mirror` restaurado como padrão (`registered` regrediu FE de `34,1` para `42,8 ms`); `GR-D1` corrigido em `texture_cache.h` (`pages protected by images 0/s`).
  - `guest_read_protection=owner`, `cpu_write_buffer_notice=self` (com aviso de `UniformPool` na fase 2B e isolamento `alignas(64)`) e `cpu_write_texture_notice=map` promovidos a padrão.
  - Otimizações de caminho quente (`WrittenWords` + `ViewFeed::FillStages`, `UniformPool` 32 B + drenagem 1×/draw + preservação em `SyncOperation`/WFI/compute, `CaptureHandles` rápido + `ExactFlushComparedBytes=256`, `GetGuestCounterTicks` sem divisão 64-bit, `HeldWriteMirror` inlined sem `LOCK OR` + `GPUDirtyMemoryManager` `alignas(64)`).
  - Resultados limpos no `medio`: **Ocarina** `28,1 ms` mediana / `28,4 ms` média (`35,2 FPS`, `>40 ms 0/min`, `1% low 27,0 FPS`, `9,9 us/draw`); **FE** `30,6 ms` mediana / `31,0 ms` média (`32,2 FPS`, `>50 ms 0/min`, `1% low 23,3 FPS`, `6,5 us/draw`).
- **PC da sala deve sem-regressão (RTX 5060 Ti, 5700X):** `render_thread=on` no AMD (`b8cd8bf5`, `6e07e0be`), luz do FE (`45e54ea2`) e o build com LTCG no `video_core` sem padding JCC (`71414012`; PC AMD: FE 47,3 → 49,7 FPS, back 4,61 → 4,39 µs/draw). PC AMD (2026-12-08, HEAD `1af6c4fc`): Ocarina com mod de resolução 59,0–59,5 FPS em 7 de 8 rodadas seguidas (teto do jogo 60, mediana 16,6 ms); rodadas de 54–57 apareceram antes com builds experimentais: julgar por ≥ 2 rodadas. FE ~50 FPS preso na thread principal do jogo (81% código JIT; espera os workers 4,4 ms/quadro, ~1,2 ms disso latência de wake ~11 µs). `EDEN_OCCL_FLAG` desligado por padrão só no driver AMD proprietário: as variantes de pipeline do flag não vão ao arquivo e recompilam a cada partida (200–580, ~28 ms cada no AMD); Ocarina 59,3 → 59,9 FPS com a entrada da cena sem cair a 9 FPS, FE igual (49,6) com `1% low` 11 → 22–23. **Sala deve:** A/B `EDEN_OCCL_FLAG=0` contra `1` na RTX (lá segue ligado). **Bananza (2026-12-09, sala):** a quebra na carga (`Unmapped Read32 @ 0xc8`, salto para `0x0`) aparecia com `Core.memory_layout_mode=Memory_8Gb`, única configuração diferente do log bom de `ca64ea3`; com `Memory_12Gb` chega à caverna em `a047b0b1` com JIT novo e políticas padrão. Essa partida boa foi com `-DVIBEDEN_LTO_TARGETS=` (sem LTCG): falta 1 partida da sala com LTCG religado (MSVC 19.51; o PC AMD compila com 14.52).
- **Logs (regra do usuário, 2026-12-09):** `logs -Push`/`-Pack` podam com `tools/logs-prune` (nada das últimas 24 h antes da partida mais nova sai do branch, nem dos últimos 3 dias de `logs\archived` (`LogsKeepDays`); depois, por jogo, 8 de trabalho sem repetição de build e braço, histórico de desempenho fora da conta; `logs\` não enviado nunca é tocado); o 1º uso apaga centenas de arquivos de `logs\archived`. A cola PowerShell não rodou na nuvem: conferir a saída `logs-prune:` no 1º push. Log padrão sem linha periódica (`85c24ae6`, `8396997d`, `73ef3290`, `0846df91`; num `play` de 22,5 min eram 2.191 de 3.251 linhas): contador periódico só com estatísticas, evento repetido sob `Common::LogBudget`. Sem build MSVC ainda (linha 6); conferir 1 partida `play`: o resumo do `run` tem `log volume` e não deve ter `WARNING`.
- **A/B devidos (o `main` em `f29acd0c` foi promovido a pedido sem eles):** Bananza e Pokopia na nova base; P1 (`exact_query_flush` / `payload_query_on_engine`), P2 (`e2_samples_budget=e2-2`), W1 (`wfi_guest_sync=carry`), B1 (`posted_blit=on`), `inline_upload_defer=caches`, `feedback_barrier=written`, `color_feedback=written` (PC AMD já feito: caverna, Ocarina e FE dentro do ruído; falta RTX e Pokopia).
- **Temas Qt (`932cc2f`):** conferência visual/funcional (Estúdio, Sala, Vitrine, Launcher, EmuAmp, overlay, temas externos, `--scrape-metadata`) + A/B de suspensão e overlay contra build anterior (orçamento ≤ 3%).

---

## 3. Âncoras de desempenho (orçamento: ≤ 3%/item, ≤ 10% saldo)

| Jogo | Cena / perfil | Âncora / referência atual | Meta |
| --- | --- | --- | --- |
| **Ocarina** (`0400486024DEC000`) | Embaixo da sacada, 60 s parado (`medio`, `end-36..end-2`) | Base nova (`76f1eb3b`, ~31–32 ms) | ~16,7 ms (60 FPS), `>40 ms/min` ~0 |
| **FE** (`04007EF01F8AE000`) | Praça, 35–60 s parado (`base`/`medio`, com/sem mod 60 FPS) | `c95aa82` (antiga 47,9 ms) / base nova `76f1eb3b` (~35 ms, teto 30 FPS sem mod) | `1% low` ≥ 25 FPS, sem regressão > 10% |
| **Bananza** (`040074A01BF12000`) | Caverna, 40 s parado | A fixar na base nova (`76f1eb3b`) | `1% low` ≥ 25 FPS, imagem certa |
| **Pokopia** (`0400A3A01EE4C000`) | Cena leve | A fixar na base nova (`76f1eb3b`) | 60 FPS estáveis |

---

## 4. Becos sem saída (máx. 20 linhas — podar ao atingir o teto, apagar se obsoleto)

| Ideia tentada | Por que não serviu |
| --- | --- |
| Compilar com **Clang** (`clang-cl`) ou **PGO** (`SL-0`) | Clang medido sem ganho; PGO fora da régua de comparação (medimos código limpo contra código limpo) |
| Subir `RingCapacity > 64` no split | Piorou o FE em rodada medida |
| `macro_on_back=off` (rodar macros 3D na frente) | Piorou Ocarina de 37,6 para 47,6–55,5 ms (o custo está em aplicar escritas, não executar a macro) |
| `macro_query_reads=stale` como padrão | Faz a cena do Ocarina piscar ao girar a câmera (`exact` voltou a padrão) |
| Consolidar `buffer_cache.mutex` em 1 trava em `TryPostDraw` (`E2-1`) / `E2-3` | Subiu espera de `OnCPUWrite` nos dois jogos (Ocarina 110→148, FE 800→934 ms/s); removidos |
| `EDEN_UNIFORM_POOL_HASH=1` | Ganho < 1 ms no FE e Ocarina (`9f3f80ea`); removido |
| LTCG no tree inteiro ou no `core`; `/Ob3` (tree ou `video_core`) | MSVC 14.52 quebra no link (`C1001`): LTCG só no `video_core` (`71414012`); `/Ob3` sem ganho no FE e o Ocarina não decide (PC AMD, 2026-12-08) |
| Core 0 do guest num núcleo físico só dele; escrita da CPU manter a proteção (como `WrittenTracked`); `EDEN_MID_FLUSH_DRAWS` 64/128; `EDEN_JIT_INDIRECT_CACHE=3`; tirar a referência do alpha test da chave do pipeline (o FE a anima: ~30 pipelines novos/partida) | PC AMD 2026-12-08: FE 49,4 (SMT não limita); sem estado *quiet* cada escrita seguinte pega a trava (FE 6 FPS); OoT igual à base (59,2–59,5); `=3` +0,6 FPS em 4×2 rodadas (< 1 ms); teto do alpha sem mudar a cauda do FE (a cauda é a chegada na praça) |
| `EDEN_GPU_PIN_CORES=2`; `ReleaseNotes` com 65536 slots | PC AMD 2026-12-07: pin 2 piorou (OoT 53,3, FE 46,4 FPS); notas maiores cortam drains por colisão 92→9/s sem mudar o FPS (sobem esperas de fence) |
| `EDEN_SPECULATIVE_HANDLES=1` no FE | Reduziu `Finish` mas manteve o quadro igual e dobrou a cauda; removido |
| `list_draw_on_back` / `deliver` / `deliver-queries` no acquire | `list_draw_on_back` piorou 10 ms; `deliver*` sem ganho (38,5–40 ms); removidos |
| `ring_shortcuts` (encurtar caminho por escrita de registrador) | 45,9 ms com e sem no Ocarina; o custo não está no caminho por entrada |
| Juntar escritas de macro quietas no anel / drenar só E em draw levado | Sem ganho medido (42,2→43,9 ms e 37,6→37,7 ms); removidos |
| Reaproveitar draw inteiro do quadro anterior / cache de command lists | Tetos medidos: 0,0% dos draws e só 33,7% das palavras se repetem |
| Tratar cópias adiantadas como desperdício geral | No FE sobram (1.601/s para 25 leituras), mas no Ocarina ganham −2,9 ms (`trap-early`) |
| Medir `render_thread=on` com `EDEN_TEXTURE_TABLE_STATS=1` | Ativa `LendReason::Diagnostic` e força draws síncronos, invalidando a medida |
| `EDEN_EXACT_FLUSH_256=1` | 0 mismatches, mas ganho `< 1 ms` no FE e Ocarina (`0,0` e `<= 0,23 ms`); removido |
| `compute_sides=split` + `posted_dispatch=on` (dispatch na thread de render) | Ocarina para de apresentar quadros após ~1:26 (`27d55981`, 2026-12-07); não medido |
| Cortar barreiras de GPU no FE (WFI preguiçoso; teto sem barreira antes de dispatch) | WFI só 14% evitável; teto `EDEN_DISPATCH_BARRIER=off` 42,2/41,7 contra 42,0 FPS na mesma sessão: GPU (70% ocupada) não limita o FE |
| `posted_blit=proven` como padrão | `proven_disagree=0` e reduz espera de blit, mas manter `ConfirmedGpuImages` custou `+1,6 ms/quadro` líquido; opt-in |
