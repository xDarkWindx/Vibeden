# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · sessão B (fora dos arquivos da E4)

A ordem, o que se espera de cada papel, as decisões vigentes e o que foi retirado estão em `plan.md`. Aqui fica só o
que a sessão seguinte do planejador precisa para continuar. **Parado por cota semanal do usuário (volta no domingo).**

## Divisão vigente (usuário, 2026-11-18)

- **Sessão A:** E4/E5 da thread de render (`render_thread.h`, `render_view.h`, `render_pages.h`, `vk_rasterizer.*`,
  `vk_graphics_pipeline.*`, `vk_scheduler.*`, `buffer_commands.h`): B6 a B8, tabelas de handle postadas, `PacketTicks`,
  E5. A caixa do revisor é dela agora.
- **Sessão B (esta):** o resto do ranking de custo-benefício; não tocar nos arquivos acima.

## Entregue e esperando partida (tudo desligado por padrão, salvo o primeiro)

| Peça | Estado | Onde |
| --- | --- | --- |
| `Kind::MacroEnd` (fim de macro sem callable) | no padrão; teto medido 2,6% da trás | `validation-log.md`, 2026-11-19 |
| `acquire_answer=noted/verify` com a tabela publicada pela trás | padrão `drain`; **revisão devida** (caixa ocupada) | `draw-path-plan.md` 30.6 |
| `front_publish=back-idle` | padrão `batch`; virada em `front-publish-flip` (local, pode ter sumido) | `env-switches.md` |
| PGO pelo MSVC (`vibeden.ps1 -Pgo`) | nunca executado; o `.ps1` nunca foi interpretado | `tools/windows/README.md` |
| `render_thread=on` | 65,0 ms contra 49 a 52 sem: pior; por quê em 29.18 | `draw-path-plan.md` 29.18 |

## Partidas pedidas ao usuário (`performance-roadmap.md` 6)

Zelda na sacada, `EDEN_BACK_THREAD_STATS=1`, sem `render_thread`: (1) sem política (base do build); (2)
`native_acquire_fences=quiet`; (3) `acquire_answer=verify` (`wrong`, `unlanded`, `decreased` em 0); (4)
`acquire_answer=noted`; (5) `front_publish=back-idle`. Depois, os três passos do PGO.

## Fila da sessão B, em ordem

1. Ler as partidas acima; virar padrão só o que ganhar (A/B no mesmo build).
2. Afinidade de núcleos (`gpu_thread_placement`): desenho no pedido ao subagente, parado pelo usuário no meio; nada no
   `dev` (o worktree `Vibeden-aff` era local).
3. Relógio do jogo lido sem sair do JIT (8 milhões de leituras/s no núcleo 0, log `205341`).
4. Se "no queued release while compute was queued" ficar alto em (3) e (4): previsão de QMD na frente.

## Cuidados

- Usuário: só testes dirigidos nesta fase (sem baterias inteiras); padrão não vira sem medida.
- `command-list-harness` não compila no `dev`: `puller.cpp` e `gpu_split.cpp` só passam pelo msvc-check.
- Rótulo 29.18 de `draw-path-plan.md` já está em uso (a outra sessão pediu parecer nesse número).
