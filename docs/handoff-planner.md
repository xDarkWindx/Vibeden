# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: Partes 1–5 (`POL-FLIP`, `CLH-FIX`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY`) entregues pelo codador até `fbd6f1e`; limpeza e reorganização de docs concluídas (folga aberta em `env-switches`, `windows-pending`, `draw-path-plan`, `perf-ledger`, `code-index`, `findings` e 6 docs de área).
- Próximo passo: usuário dispara Parte 6 (`JIT-CLOCK`) em `inbox/coder.md`; revisor publica parecer de `PD2-E4-B8` (`draw-path-plan.md` 29.21); depois rodada Windows (`render_thread=verify/on`, `gpu_thread_placement=pin`, `guest_counter_read=inline`, FE `acquire_answer=verify`, PGO).
- Bloqueio: nenhum; caixa do revisor segue com `PD2-E4-B8` (depois entram `acquire_answer` 30.6 e diffs de E4e/E5/GPU-AFFINITY/JIT-CLOCK).

## 2. Leia antes de agir
- `draw-path-plan.md` 29.20, 30.7 e 31–34: estado atual do PD-2, políticas viradas e relatos E4e/E5/GPU-AFFINITY.
- `inbox/coder.md`: prompt restante da Parte 6 (`JIT-CLOCK`).

## 3. Aguardando validação
`windows-pending.md` (limpo em 2026-11-19). Próxima rodada: Zelda com `render_thread=verify/on` (E4e+E5), `gpu_thread_placement=pin`, `guest_counter_read=inline`; FE `acquire_answer=verify`; Bananza nos padrões novos; PGO MSVC.

## 4. Passagens em aberto
- Para revisor: 7º delta de E4 (`PD2-E4-B8`) · `inbox/reviewer.md`, `draw-path-plan.md` 29.20.
- Para codador: Parte 6 (`JIT-CLOCK`) · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Reservar `draw-path-plan.md` 29.21 para o parecer do revisor sobre `PD2-E4-B8`.
