# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-15).** O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: ajuste do consumidor de command lists: a escrita da CPU apaga a palavra da GPU na página de lista (Ocarina com `cut` mostra pedras brilhantes).
Classe: contrato (proveniência); desenho aprovado em 15.37.
Especificação: `docs/gpu-produced-data-plan.md` 15.38 diz o que ler e em que ordem (15.36 com 15.38; rodada e testes de base em 15.34, no registro).
Não fazer: retirar em `WriteMemory` nem no aviso segurado de `OnCPUWrite` que devolve `true`; mudar marca, corte, composição ou limites; voltar o padrão a `cut`; o filtro do Fritchii.
Ordem dos commits: (1) a retirada no registro (`gpu_written_registry.h`: palavras inteiras, só páginas de lista, memo esvaziado só com remoção) com os testes puros e mutações; (2) os dois pontos de origem no cache (`OnCPUWrite` não segurado, faixa exata; `CachedWriteMemory`, faixa aplicada) com o caso de preservação sem escrita e o caso através de `Collect`/`Gather` real nos grãos 4 e 64; (3) contador e tempo das retiradas na linha completa do registro.
Onde trabalhar: worktree próprio, branch criado do `dev`. O planejador lê e integra.
Pare: no fim; ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`, relato 15.39 logo depois de 15.38, uma linha no `docs/history/validation-log.md`, e `tools/msvc-check` sobre a entrega, também com `-Dslots= -Dsignals=public -Demit=` nos cabeçalhos mudados.
```
