# Status vivo do Vibeden

Painel único de estado. **Sobrescreva no lugar**; concluiu → tira. O histórico fica no `git`.
Tarefas abertas entre sessões que precisem de desenho/parecer ficam em `docs/tasks/<item>.md` (apagar com `git rm` ao
fechar).

Atualizado: 2026-12-05 · `main` em `3bc71689`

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
| **1** | **Pós-desserialização (`GR-D1` e `BW3`)** | Padrões `3g` promovidos e validados (`db8a9291`); falta dedup de `GR-D1` no FE e A/B ativo de `BW3` | Planejador / Coder |
| **2** | **Ocarina: recuperar ~5 ms do `macro_query_reads=exact`** | P1 já padrão; falta otimizar além de P1 (em investigação) | Planejador |
| **3** | **Temas Qt (`ui/temas-v1` integrado ao `dev`)** | Validar visual/A-B no Windows; próximo item `4.1b` (tela do buscador) após `--scrape-metadata` | Windows / Planejador |
| **4** | **Ocarina em `gpu_accuracy=High` sem grama/galhos** | Defeito visual relatado sem triagem (precisa build, log e comparação contra `Low`/Fritchii) | Windows |

---

## 2. Próxima rodada no Windows (pronto no `dev`)

- **Padrões combinados validados (`db8a9291`, `medio`):** `uniform_keep_reuse=pool`, `handle_table_read=staged`,
  `coalesced_signal_wait=none`, `payload_query_on_engine=fence` e `e2_samples_budget=e2-2` (com uniform-align)
  entregaram `0` alarmes/mismatches no Ocarina (`96..130 s`: média `33,3 ms`, mediana `32,8 ms`) e no FE (`38..72 s`:
  média `34,7 ms`, mediana `34,3 ms`, `Back 77,5%`).
- **GR2 (`guest_read_protection=owner`, `eb13ab2`, `c418544`):** validado sem alarmes; no Ocarina caiu para
  `31,63 ms` (`>40 ms` `7,1/min`), mas regrediu FE por `GR-D1` (re-armamento repetido em `texture_cache.h`).
  Mantido opt-in até dedup de `GR-D1`.
- **BW3 (`cpu_write_buffer_notice=self`, `db8a9291`):** corrigido bloqueio por `WritePageCensusProbes()` em `medio`
  (`vk_rasterizer.cpp`). Pronto para A/B opt-in `self,uniform_keep_index=page` (+ T2 `map`) vs `locked` no FE e Ocarina.
- **A/B devidos antes do `main`:** P1 (`exact_query_flush` / `payload_query_on_engine`), P2 (`e2_samples_budget=e2-2`),
  W1 (`wfi_guest_sync=carry`), B1 (`posted_blit=on`).
- **Temas Qt (`932cc2f`):** conferência visual/funcional (Estúdio, Sala, Vitrine, Launcher, EmuAmp, overlay, temas
  externos, `--scrape-metadata`) + A/B de suspensão e overlay contra build anterior (orçamento ≤ 3%).
- **Porte de otimizações do FEFW (`588bab99`..`dc3135f3`):** `small_vector` + guarda ordenada em lotes de páginas,
  `FindPageMemoEntry` inline + divisão `cpu_read_mutex`, `MayHaveGpuWrites` + `FeedbackBank` + `FramebufferViewIndex`,
  comparação zero-cópia de descritores + `SharedCbufTextureArrays` + fila dedicada de `Present`, loteamento
  `Kind::Regs`/`Kind::Run` em `gpu_split`, `held_write_answer=registered` com flush pós-acquire e
  `inline_upload_defer=caches` (`EDEN_INLINE_DEFER`). Falta build MSVC no Windows e A/B medido
  (`held_write_answer=registered` vs `mirror`, `inline_upload_defer=caches` vs `immediate`, e conferência de quadro/imagem
  em FE, Ocarina, Bananza e Pokopia) antes do `main`.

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
| Portar `EXP9` / `BANK_FLAGGED` | Otimiza laço de `native_bank` que não temos; nosso custo é `ReadBlockUnsafe` + `StagingBufferPool` |
| `EDEN_SPECULATIVE_HANDLES=1` no FE | Reduziu `Finish` mas manteve o quadro igual e dobrou a cauda; removido |
| `list_draw_on_back` / `deliver` / `deliver-queries` no acquire | `list_draw_on_back` piorou 10 ms; `deliver*` sem ganho (38,5–40 ms); removidos |
| `ring_shortcuts` (encurtar caminho por escrita de registrador) | 45,9 ms com e sem no Ocarina; o custo não está no caminho por entrada |
| Juntar escritas de macro quietas no anel / drenar só E em draw levado | Sem ganho medido (42,2→43,9 ms e 37,6→37,7 ms); removidos |
| Reaproveitar draw inteiro do quadro anterior / cache de command lists | Tetos medidos: 0,0% dos draws e só 33,7% das palavras se repetem |
| Tratar cópias adiantadas como desperdício geral | No FE sobram (1.601/s para 25 leituras), mas no Ocarina ganham −2,9 ms (`trap-early`) |
| Medir `render_thread=on` com `EDEN_TEXTURE_TABLE_STATS=1` | Ativa `LendReason::Diagnostic` e força draws síncronos, invalidando a medida |
| Usar `slots`/`signals`/`emit` como identificadores em headers alcançáveis do Qt | Quebra build Windows em `src/yuzu` (macros do Qt) |
| `EDEN_EXACT_FLUSH_256=1` | 0 mismatches, mas ganho `< 1 ms` no FE e Ocarina (`0,0` e `<= 0,23 ms`); removido |
| `posted_blit=proven` como padrão | `proven_disagree=0` e reduz espera de blit, mas manter `ConfirmedGpuImages` custou `+1,6 ms/quadro` líquido; opt-in |
