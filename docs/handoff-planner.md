# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- Parecer `32.68` (`3d20619`) **fechou `BC1-B3` e liberou o Bloco Crítico 1 inteiro (commits 0–3, 0 `[B]`)** ao codador, com 2 `[D]` de 1 linha (`BC1-D9` e `BC1-D10`) incorporados diretamente no pedido.
- Caixa do revisor (`inbox/reviewer.md`) esvaziada e pedido curto dos 4 commits (`BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`) enviado em **`docs/inbox/coder.md`** apontando para `6bfa777` (`32.65`), `ea37607` (`32.67`) e `3d20619` (`32.68`).
- Próximo passo: receber a entrega do codador (`32.69`), conferir o relato/diff, encaminhar os diffs ao revisor e montar a rodada Windows do Bloco Crítico 1 (Ocarina na sacada: `Park` de `138 ms/s` → `< 25 ms/s`, `rt_mark_calls` → `~0/s`, `sync_view_skipped > 0`, `samples seals` só `cross`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.65–32.68 e `inbox/coder.md`.
- `critical-path-study.md` 4, 6 e 7 (árvore de Gargalos 1 → 4, Protocolo Anti-Ciclo e `BC1-TRAP-1..5`).

## 3. Aguardando validação
`windows-pending.md`: nada novo no Ocarina até o Bloco Crítico 1 entrar; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 1 (4 commits: `BC1-0`, `PD2-SYNC-DIRTY`, `PD2-RT-MEMO`, `PD2-CARRY`)** · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico (`CPUCore_0`, `VulkanWorker`, sites de `CatchUpRender` já zerados).
