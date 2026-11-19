# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: rodada `71204fc` analisada e arquivada (`draw-path-plan.md` 30.7); fila de 6 partes fechada em `inbox/coder.md` para o usuário disparar uma a uma no codador.
- Próximo passo: codador executa `inbox/coder.md` (Partes 1 a 6, começando por `POL-FLIP` e `CLH-FIX`, depois `PD2-E4e`/`PD2-E5`); revisor publica parecer de `PD2-E4-B8` (`draw-path-plan.md` 29.21) · pronto quando: entregas conferidas e nova rodada Windows medida.
- Bloqueio: nenhum no código; caixa do revisor segue com `PD2-E4-B8` (depois entra revisão de `acquire_answer` 30.6).

## 2. Leia antes de agir
- `draw-path-plan.md` 29.20, 30.7 e 31–34: análise de `71204fc` e desenhos fechados das 6 partes.
- `inbox/coder.md`: prompts prontos das Partes 1 a 6.

## 3. Aguardando validação
`windows-pending.md`. As 5 partidas do Zelda em `71204fc` já foram feitas e lidas (`logs/2026-11-19-politicas-71204fc/`). Pendentes: FE `acquire_answer=verify`, PGO MSVC (`vibeden.ps1 -Pgo`) e, após Partes 1+3+4, Zelda com `render_thread=verify` e `render_thread=on`.

## 4. Passagens em aberto
- Para revisor: 7º delta de E4 (`PD2-E4-B8`) · `inbox/reviewer.md`, `draw-path-plan.md` 29.20.
- Para codador: Partes 1–6 (`POL-FLIP`, `CLH-FIX`, `PD2-E4e`, `PD2-E5`, `GPU-AFFINITY`, `JIT-CLOCK`) · `inbox/coder.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `tools/qt-library-harness/`).
- `command-list-harness` compila `dma_pusher.cpp` + `gpu_split.cpp` + `puller.cpp` extraído; está quebrado desde `84c9e69c` e é a Parte 2 (`CLH-FIX`).
- Reservar `draw-path-plan.md` 29.21 para o parecer do revisor sobre `PD2-E4-B8`.
