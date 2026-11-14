# Pedido em aberto ao revisor

Um pedido por vez (`inbox/README.md`). Os pedidos 1 a 37 foram atendidos e saíram em 2026-11-14
(`history/inbox-reviewer-record.md`). O 38 (`tools/docs-check`, texto em `c2e5728`) foi adiado pelo planejador em
2026-11-14 para este passar à frente: é o item 1 de `plan.md` contra um item de estrutura.

```text
Papel: revisor. Traga a ponta do `dev` (este arquivo está nela).
Peça 39: etapa 1 do consumidor de command lists escritas pela GPU (chão do Bananza em Fast), diff. Classe: contrato.
Faixa: `73a8ed9..1ca0dfb` (8 commits de código e harness) e `daa2fdd` (relato).
Fidelidade a: `gpu-produced-data-plan.md` 15.12, 15.13 com 15.15, 15.17 (o fechamento); 15.9 nos números.
Relato: 15.18. Leitura e decisões do planejador sobre os desvios (inscrição pela frente; corte na própria entrada `sync`): 15.19.
Já rodou, não repetir: as contagens de 15.18 e a linha de 2026-11-14 em `history/validation-log.md`.
Olhar: o que 15.19 deixou ao revisor (`nullopt` sem log fora do Vulkan; espera do corte antes de toda entrada contra
dependência da trás na frente); thread e trava de cada acesso ao registro novo (`gpu_written_registry.h`) e às páginas
(`gpu_written_pages.h`); a regra `cut` do `gpu-contract-harness` (os 11 casos que passam a informativos).
Resposta: modelo 4.4 de `docs/handoff-template.md`, como 15.20 do mesmo doc; a resposta é o commit do parecer.
```

A seguir, nesta ordem: o 38 (`tools/docs-check`, como escrito em `c2e5728`); a revisão dos diffs da rodada de velocidade
(`plan.md` 1, item 2).
