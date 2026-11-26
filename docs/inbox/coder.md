# Pedido em aberto ao codador

**Sonda de teto do programa estrutural (`diag_ceiling`)** (2026-11-26; `critical-path-study.md` 10.3,
"Proteção contra obra sem resultado"). Classe: diagnóstico localizado, uma revisão do diff. Modelo Sonnet basta.

**Por quê.** Antes de construir E4 (fundação, `AGENTS.md` 4.2) mede-se o teto limpo de tirar o `Flush()` imediato por
dispatch nas cópias adiantadas. A sonda `cpu-write-unmarked` (E5) saiu do pedido: desligar `OnCPUWrite` cancela uploads
e infla o teto; o teto limpo de E5 vem do ETL (`CSwitch`/`ReadyThread`) de E0.

**O que entra.** Uma política `diag_ceiling=off|early-no-flush`, no molde de `diag_skip`
(`video_core/diag_skip.h`, `core/policy_registry.h` `kDiagSkipModes`, linha 677; casos puros no `policy-harness`):
- `early-no-flush`: nos dois sítios em que as cópias adiantadas forçam envio (`vk_rasterizer.cpp` ~3284, depois do
  dispatch, e ~4579, no `TickFrame`), `RecordEarlyDownloads` continua gravando, mas o `scheduler.Flush()` imediato que
  ele pede não é feito; as cópias seguem no próximo envio natural. Contador: envios pulados/s, no fim da linha
  `Read back early`. A correção não muda (as armadilhas seguem); o que pode subir é a espera de leitura.
- Linha `[DiagCeiling]` uma vez na criação do rasterizador, dizendo o modo; linha em
  `env-switches.md` com o destino (remover depois da leitura dos tetos). Só Vulkan.

**Verificação (`AGENTS.md` 6):** `policy-harness` com a contagem de casos; mutantes só dos casos novos; `back-stats-harness`
se a linha `Read back early` mudar; `msvc-check` com 0 achados. Relato em `critical-path-study.md` 10.4 (seção nova),
linha no `validation-log.md`. Não toque em `src/yuzu/` (frente de UI de outra sessão).

---

## 2. E1 — Ciclo de vida em 4 fases + poda de políticas (desenho fechado em `critical-path-study.md` 10.7)

Classe: **contrato** (`AGENTS.md` 2 e 4.2; revisão do desenho em `10.6`, fechamento em `10.7`). Fazer logo após
`diag_ceiling` (ou Parte A em paralelo, pois Parte B toca `policy_registry.h`). Dividir em commits pequenos,
independentes e compiláveis:

- **Parte A (`10.7.2`):** `src/video_core/session_lifecycle.h` (`SessionLifecycle` + `SessionHooks`), as 4 fases em
  `System::Impl::ShutdownMainProcess` (`CpuManager::Shutdown()` na Fase 1, `SyncpointManager::CancelWaits()` na Fase 1
  e `ClearPendingActions()` na Fase 2, `is_powered_on=false` só no fim da Fase 1, `split.Stop(/*session_end=*/true)`,
  `Hooks().ClearFrontBack()` na Fase 2 vs `ClearRender()` na Fase 3, `fence_manager.Stop()`, `frame_stats.End` no fim
  da Fase 3, `WaitWorker` → `WaitPresent` → `present_manager.Stop()` → `Finish` → `WaitIdle` na Fase 4, sem o hack
  `get_deleter()`/`release()` em `gpu.cpp:124–127`, log resumo `[SessionLifecycle]`).
- **Parte B (`10.7.3`):** poda 45 → 24 políticas em `src/core/policy_registry.h` (mantendo `held_write_answer` até E5 e
  `diag_ceiling` se já estiver no `dev`), remoção de `DrawSideWorker` / `DRAW_SIDE_BACK_ONLY`, atualização de
  `tools/windows/vibeden.profiles.psd1` (aposentando `antigo` e perfis mortos), `docs/env-switches.md` e
  `docs/code-index.md`.
- **Verificação (`10.7.4`):** `src/tests/video_core/session_lifecycle.cpp` (`frame-stats-harness`, `-O2`, TSan,
  ASan+UBSan + `session-lifecycle-mutants.py`), `policy-harness`, `back-stats-harness`, `command-list-harness`,
  `gpu-written-lists-harness`, `sh tools/msvc-check/run.sh <base>` com 0 achados. Relato em `critical-path-study.md`
  `10.8` (ou próximo rótulo livre) e linha em `validation-log.md`. Não toque em `src/yuzu/`.

Antes de numerar um relato, traga o topo do `dev`. Harnesses em paralelo: cada codador usa a sua pasta de saída
(`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
