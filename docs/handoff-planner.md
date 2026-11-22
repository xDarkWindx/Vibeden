# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Rodada Windows `99a68c0626` arquivada e analisada (`draw-path-plan.md` `32.115`, `docs/logs/2026-11-22-blocos1-4-99a68c0/`):**
  - **Base+`pin`+`keep`:** **`28 FPS` (`35,71 ms`, `1% low 24,2`, `>40 ms 14,8/min`)**; Combo: **`26 FPS` (`38,46 ms`)**; `TC-M1` no FE: **`99,7%` cbuf reuse** (0% inflação); `keep-verify`: `0` mismatches em 35/35 janelas.
  - **Bloqueio de correção (Etapa 1):** `094916` (`gpu_list_reads=verify`) teve **`>= 1.024` divergências** em `86,448–97,900 s`, todas `"snapshot of an earlier entry of this cut"` com `drained 0x00` → aciona "Pare se".
  - **Gargalo #1 capturado no `CvTrace` (`anexo-cv-18112-wait-list-copy-9ms.png`):** preempção `0,00%`; `GPU Front` (`18112`) trava **`9,2612 ms`** por quadro em `MasterSemaphore::Wait` ← `WaitSubmittedListCopyTick` ← `ServeListPagesFromCopies`, congelando `F`, `E`, `R` e `VulkanWorker` ao mesmo tempo.
- **Plano fechado em 4 etapas (`32.115`):** (1) isolar/corrigir `094916`; (2) A/B limpo Base vs Combo vs `keep`; (3) eliminar os `9,26 ms/f` de `WaitSubmittedListCopyTick` + reduzir espera `F ↔ E` (sem `AcquireEqual` bloqueante em `E`); (4) cortar `ConfigureSplitImpl`/`KeplerCompute` na Base.
- Bloqueio: nenhum (aguardando decisão de começar Etapa 1 / diagnóstico ou rodada `824fb44e` vs `99a68c06`).

## 2. Leia antes de agir
- `draw-path-plan.md` `32.115`, `docs/logs/2026-11-22-blocos1-4-99a68c0/` e `windows-pending.md`.

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 (`824fb44e` vs `99a68c06` em `gpu_list_reads=verify`), Etapa 2 (A/B limpo Base vs Combo vs `keep`), FE `acquire_answer=verify`, Bananza, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: nenhum (`inbox/coder.md` limpa).
- Para revisor: nenhum (`inbox/reviewer.md` limpa).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
