# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`).

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça: sexto delta de E4, B6 a B8, sobre o seu parecer de `1c5bc80` (`draw-path-plan.md` 29.17): E é um token por canal
  (marcar uma thread desmarca a anterior) e o split chama `RenderThread::TakeDrawThread` no início da `GPUBack` e na
  frente depois do `join`, com o canal igual ou não.
Já rodou: frame-stats 375 casos em O2, TSan e ASan; bateria inteira de mutantes do `render_thread.h`; back-stats;
  msvc-check 0 achados (linha em `history/validation-log.md`). A chamada no `gpu_split.cpp` e a instalação no
  rasterizador não têm harness: confira por leitura ou pelas suas verificações dirigidas.
Resposta: modelo 4.4 de `docs/handoff-template.md` (29.18); a resposta é o commit do parecer.
```
