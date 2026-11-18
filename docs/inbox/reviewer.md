# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 1 (primeiro; o defeito está no `main`): delta de G1-B2 (`game-notes.md` G1.5), pelo fechamento de G1.6:
  `a173bb20`, `StepFor` em `common/sparse_large_vector.h` e o uso em `CommitVectorPage`.
Peça 2: PD-2, `draw-path-plan.md` 29.6, classe contrato, padrão `off`:
  delta de PD2-E3-B1 `85b865db`; PD2-E1-D1 `e461f071` (a deixa foi fechada);
  E4 `001ae46e`, `0a13a7c2`, `c921f0d8`, `9d903d0e`, `ff883936`, `eecaf223`: `render_thread=on`, modo relaxado
  declarado (29.4; regra de `AGENTS.md` 4). As deixas e seus contadores estão em 29.6: leitura adiantada,
  `PacketTicks` não ligado, `verify` sem comparar draw postado. Resíduo sem caso em jogo é [D] com contador.
  Olhe primeiro os três riscos de 29.6 (ordem de travas, visão lida durante atualização, pipeline em dobro).
Já rodou, não repetir: as linhas de `a173bb20` e de `001ae46e`..`eecaf223` em `history/validation-log.md`.
Não rodou: build MSVC e jogo; a partida com `render_thread=on` está pedida ao usuário (`performance-roadmap.md` 6).
Resposta: modelo 4.4 de `docs/handoff-template.md`; a resposta é o commit do parecer.
```
