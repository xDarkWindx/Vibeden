# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Codador concluiu toda a entrega (`1a4ca12..a9bcbbd`, relato em `draw-path-plan.md` `32.46`):
  1. `d46b9d7` (`LW3-D4`): `cache_hooks.cpp` consertado (`gpu-written-lists`: 70 puros + 16 `[gpu-written-hooks]` passando em `-O2` e ASan+UBSan).
  2. `790574d` (`LW3-D1`/`D2`): contadores separados de storage em `BC-S1` + doc de `geometry_bind_memo` em `policy_registry.h` e `env-switches.md`.
  3. `c14562a`: conserto do `back-stats-harness` (37 casos; linha `Uniform stream reuse` fora do relatório padrão desde `BC-U1-R` `8bc18b28`).
  4. `a9bcbbd` (`LW-2` passo a, integração completa): `NoteListPageBufferMutation`, `RecordListedPageCopies` + `Flush` fora do lock, `WaitSubmittedListCopyTick`, `Clear`/destrutor liberando stagings (`LW3-D3`), contadores `LW2-D1`/`D4`/`D5`; `msvc-check` 5/5 com 0 findings.
- Limpa `docs/inbox/coder.md` e despachada a revisão de `1a4ca12..a9bcbbd` em `docs/inbox/reviewer.md`.
- Próximo passo: revisor aprova `1a4ca12..a9bcbbd`; em seguida **1 único rebuild no Windows** valida Lote 3 + `LW-2` passo (a) juntos (`windows-pending.md`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.45–32.46: parecer do Lote 3 e relato da entrega de `LW-2`.
- `inbox/reviewer.md` e `windows-pending.md`: revisão aberta e critérios do rebuild Windows.

## 3. Aguardando validação
`windows-pending.md`: **Lote 3 + `LW-2` passo (a) (`a9bcbbd`, após revisão)** (Base+`pin` ≤ 32,2 ms, combo `memory invalidate` < 500/s, `gpu_list_reads=verify` 0 mismatches, `copy_wait_ms` vs `Finish`); spans `112520` vs `112720`; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para revisor: **Diff `1a4ca12..a9bcbbd` (`LW-2` passo (a) integrado + `LW3-D1`–`D4` + `back-stats-harness`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
