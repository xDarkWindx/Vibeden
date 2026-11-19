# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: todas as 6 partes do lote do codador (`POL-FLIP`, `CLH-FIX`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY`, `JIT-CLOCK`) entregues até `6b96340`; fila de 5 partes publicada em `inbox/reviewer.md`.
- Próximo passo: revisor atende `inbox/reviewer.md` (Partes 1–5 em ordem: `PD2-E4-B8`, `acquire_answer` 30.6 + `front_publish` + `POL-FLIP`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY` + `JIT-CLOCK`); usuário roda a bateria Windows sobre `6b96340`+.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 29.20, 30.6–34.4: estado completo de PD-2, políticas viradas e relatos das 6 entregas.
- `inbox/reviewer.md`: os 5 pedidos em aberto para o revisor (seções reservadas `29.21`, `30.8`, `31.2`, `32.2`, `34.5`).

## 3. Aguardando validação
`windows-pending.md`. Próxima rodada (`6b96340`+): Zelda com `render_thread=verify/on` (E4e+E5), `gpu_thread_placement=pin`, `guest_counter_read=inline`; FE `acquire_answer=verify`; Bananza nos padrões novos; PGO MSVC.

## 4. Passagens em aberto
- Para revisor: Partes 1–5 (`PD2-E4-B8`, `acquire_answer` 30.6/`front_publish`/`POL-FLIP`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY`/`JIT-CLOCK`) · `inbox/reviewer.md`.
- Para codador: nada em aberto (`inbox/coder.md` vazio).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Reservar `draw-path-plan.md` `29.21`, `30.8`, `31.2`, `32.2`, `34.5` para os 5 pareceres do revisor.
