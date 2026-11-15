# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`). Este (o delta do 44) passa à frente do 38 (`tools/docs-check`, texto em `c2e5728`) e do 43
(diff de V10.7): é o item 1 de `plan.md`, com imagem errada medida.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 45: delta do fechamento 15.36 (só CL-B9 e CL-B10, AGENTS.md 2). Classe: contrato.
Ler: `gpu-produced-data-plan.md` 15.36 contra o seu 15.35.
Só isto: se a origem pelos dois pontos (OnCPUWrite não segurado; OnCachedWrites → CachedWriteMemory) fecha CL-B9; se a garantia pela faixa aplicada fecha CL-B10.
Resposta: modelo 4.4 de `docs/handoff-template.md`, como 15.37; a resposta é o commit do parecer.
```

A seguir, nesta ordem: o 38 (`tools/docs-check`, como escrito em `c2e5728`); o 43, diff de V10.7 (`600b798..be7643c`;
relato `speed-round.md` V10.8, leitura V10.9; classe localizada, uma revisão; resposta como V10.10); a revisão dos
diffs da rodada de velocidade (`plan.md` 1, item 2).
