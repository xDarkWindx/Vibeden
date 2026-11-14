# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-14).** Os anteriores foram entregues; o histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: etapa 1 do consumidor de command lists escritas pela GPU (o chão do Bananza em Fast).
Classe: contrato, porque a frente passa a esperar a trás num ponto novo (corte), lê um conjunto que a trás escreve, e a trás ganha um registro novo; desenho aprovado em 15.16.
Especificação: `docs/gpu-produced-data-plan.md` 15.17 diz o que ler e em que ordem (15.12, 15.13 com 15.15, 15.17, 15.9).
Não fazer: a etapa 2 (cópia, canal pendente, staging); o filtro do Fritchii (15.13 passo 9); mudar a releitura de macro; produtores fora do cache de buffers; nada além do que as seções pedem.
Ordem dos commits: (1) `gpu_written_pages.h` puro com teste; (2) cabeçalho puro da composição com teste e mutações; (3) política L4 `gpu_written_lists`; (4) registro na trás (bits, proveniência, páginas de lista, efeitos de download); (5) espera do corte no `GpuSplit` e no `DmaPusher`; (6) entrada positiva no `DmaPusher`; (7) contadores e linhas do relatório; (8) regra `cut` no `gpu-contract-harness`. Cada commit compila e tem um efeito só.
Onde trabalhar: worktree próprio, branch criado do `dev`. O planejador lê e integra.
Pare: no fim da entrega; ou antes, pelos "Pare se" de 15.13 e 15.8, ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`: relato 15.18 logo depois de 15.17, uma linha no `docs/history/validation-log.md`, `docs/code-index.md` e `docs/env-switches.md` atualizados, e `tools/msvc-check` sobre a entrega.
```
