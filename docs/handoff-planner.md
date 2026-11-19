# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: lote de 5 pareceres do revisor (`ce576695`) lido e conferido no código. Aprovados: `PD2-E4-B8`, `front_publish`, `native_acquire_fences=quiet`, `MacroEnd`, `CLH-FIX`, `GPU-AFFINITY` e `JIT-CLOCK`. Os 4 bloqueantes (`C3-B3`, `PD2-E4e-B1`, `PD2-E5-B1`, `PD2-E5-B2`) foram confirmados no código e fechados como 3 deltas independentes em `docs/inbox/coder.md`.
- Próximo passo: codador executa as 3 partes de `docs/inbox/coder.md` (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2`), depois voltam só os deltas ao revisor; usuário roda a bateria Windows (com os bloqueios do lote anotados).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 29.21, 30.8–30.9, 31.2–31.3, 32.2–32.3, 34.5–34.6: pareceres do revisor e fechamento dos 3 deltas `[B]`.
- `inbox/coder.md`: os 3 pedidos de delta em aberto para o codador.

## 3. Aguardando validação
`windows-pending.md`. Próxima rodada: Zelda com `render_thread=verify/on` (após deltas E4e/E5), `gpu_thread_placement=pin`, `guest_counter_read=inline`; FE `acquire_answer=verify` (após `C3-B3`); Bananza nos padrões novos; PGO MSVC.

## 4. Passagens em aberto
- Para codador: 3 deltas `[B]` (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2`) · `inbox/coder.md`.
- Para revisor: nada em aberto (`inbox/reviewer.md` limpo; aguardando os 3 deltas).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- `acquire_answer=noted` segue bloqueado para promoção ao `main` até fechar `C3-B3` (`drain` é o exato).
