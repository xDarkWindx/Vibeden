# Handoff: planejador

Atualizado: 2026-12-04 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`9f3f80ea` (`a9fad6b`, 21 partidas, `10.230`):** D1-B1 zerou corridas de `Gather` em pouso (`0/0` FE e Ocarina); portões GR2 (`#09`/`#10`), BW3 (`#11`, 75,3%) e UB2 slot (`#12`/`#13`, 11,9M) passaram com `0` `disagree`; `EDEN_UNIFORM_POOL_HASH` descartado (`< 1 ms`); HT3 `staged` recusou 100% no FE (`27/s`); Ocarina teve dois ganhos ortogonais em queries (`#18` `SAMPLES_UNIFORM_ALIGN` `−1,0 ms`, `#20` `fence+none` `−1,2 ms`).
- **Desenhos abertos para revisão (`inbox/reviewer.md`):** `GR2` (`guest_read_protection=owner`, `10.231`) e `BW3` (`cpu_write_buffer_notice=self`, `10.232`).

## 2. Leia antes de agir
- `critical-path-study.md` 10.230 a 10.232, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Revisor: parecer dos desenhos `10.231` (GR2) e `10.232` (BW3) + diffs curtos pós-`a9fad6b` (remoção do hash, diag HT3, `EXACT_FLUSH_256`).
- Windows: HT3 diag no FE, `EDEN_EXACT_FLUSH_256=1`, A/B alternado/empilhado de `SAMPLES_UNIFORM_ALIGN + F1 + Q1` no Ocarina e conferência visual de `a9fad6b`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
