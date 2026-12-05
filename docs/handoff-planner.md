# Handoff: planejador

Atualizado: 2026-12-05 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **`9f3f80ea` (`10.230`):** D1-B1 zerou corridas de `Gather` em pouso (`0/0` FE e Ocarina); `8917577` (hash removido) e `493421c` (diag HT3) aprovados no diff (`10.233`); `c1e75af` (`EDEN_EXACT_FLUSH_256=1`) liberado para medição.
- **`10.242`:** GR2 aprovado no diff para A/B opt-in. BW3 precisa restringir a consulta do upload inline à GPUBack. O reset de terreno roda no render e já passa pelo corte antes da entrega.

## 2. Leia antes de agir
- `critical-path-study.md` 10.237 a 10.242, `plan.md`, `windows-pending.md`.

## 3. Passagens em aberto
- Planejador: fechar o delta de BW3-B1 com a guarda no upload inline e o caso de reset de terreno de 10.242.
- Windows (já liberado em `02438a4`): HT3 diag no FE (`[HandleTableStaged]`), `EDEN_EXACT_FLUSH_256=1`, A/B alternado/empilhado de `SAMPLES_UNIFORM_ALIGN + F1 + Q1` no Ocarina e conferência visual de `a9fad6b` e A/B opt-in do GR2 no Ocarina e no FE.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Regra do usuário (2026-12-04): rodar testes, harnesses e mutantes **apenas** no código tocado; pré-revisão inclui `stats_sites.py --check`.
