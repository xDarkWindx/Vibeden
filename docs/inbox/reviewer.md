# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`). Os pedidos 1 a 37 e o 39 foram atendidos. O 38 (`tools/docs-check`, texto em
`c2e5728`) fica para depois deste: o item 1 de `plan.md` passa à frente de estrutura.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 40: desenho do delta da etapa 1 das command lists escritas pela GPU. Classe: contrato (muda o que entra nos bits e na proveniência).
Ler: `gpu-produced-data-plan.md` 15.23 (o rascunho), contra 15.21 (seu parecer) e 15.22 (rodada e decisões); 15.13 e 15.15 são o que ele muda.
Evidência: `logs/2026-11-14-gpu-lists-cut-614ff48/` (FE `194539`, Ocarina `194357`); referência em `docs/reference/fritchii-v5.8.4-4f5c531` (extrair fora da árvore).
Olhar: se marcar só o que o cache registra fecha CL-B6 inteiro (inclusive dentro da janela, com escrita segurada da CPU); o `Subtract` da proveniência pela escrita da CPU contra o CL-B2; a troca do "quarto limite" pela janela de 7.9.22; o aceite.
Resposta: modelo 4.4 de `docs/handoff-template.md`, como 15.24 do mesmo doc; a resposta é o commit do parecer.
```

A seguir, nesta ordem: o 38 (`tools/docs-check`, como escrito em `c2e5728`); a revisão dos diffs da rodada de velocidade
(`plan.md` 1, item 2).
