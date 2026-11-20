# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Lido o parecer `32.37` (`276947d2`) sobre `32.36` e `DesenhoArgon.md`: aceitas as 4 correções de leitura de código (`ARGON-B1..B5`, `32.36-B1`, `ARGON-D1..D4`).
- Fechado **desenho `32.38` — Lote 3 para o codador** com os 5 itens aprovados em `32.37` (por ordem de teto): `BC-U1-R` (revert padrão de `uniform_stream_reuse` para `off` + bypass antes do read + `verify` em RAM, `-1,90 ms/f`), `LW-2` (cópia na hora do produtor para páginas `listed` sem `runtime.Finish()`, `~2,8 ms/f`), `PD2-E5-G1` (`GuardStreamWrite` 1-página + `AllQuiet` para `381k/s`), `PD2-E5-I2` (`InvalidateGPUCache` sem `CatchUpRender` quando `cached_writes.empty()`, condição de `32.37` incorporada), e `BC-S1` (`SyncMemo<96>` em `SynchronizeAndMarkStorageBinding`, `~0,6 ms/f`).
- Respondidos em `32.38` parte 3 os deltas de `TC-M1` exato (`ARGON-B2`, reaproveitando `bank_generation` e regras de `texture_bank_reuse.h`) e `RING-P1` (`ARGON-D2`, `known_plain` derivado de `execution_mask` + nativo), prontos para a fila logo após o Lote 3.
- Próximo passo: codador implementa o Lote 3 (`inbox/coder.md`) → revisor revisa o diff → 1 rebuild Windows.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.36–32.38: parecer do revisor e fechamento do Lote 3.
- `inbox/coder.md`: pedido aberto do Lote 3 para o codador.

## 3. Aguardando validação
`windows-pending.md`: spans do `E` lado a lado nos logs `112520` vs `112720` (sem build); 1 rebuild após o Lote 3 (`32.38`); FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Lote 3 (`32.38`: `BC-U1-R`, `LW-2`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`)** · `inbox/coder.md`.
- Para revisor: caixa vazia (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
