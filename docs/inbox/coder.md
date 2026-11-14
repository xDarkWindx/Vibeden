# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-14).** O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: delta da etapa 1 do consumidor de command lists escritas pela GPU (FE a 7 FPS e pedras do Ocarina com `cut`; CL-B5 a B8).
Classe: contrato (o que entra nos bits e na proveniência; regra de sincronização do cache em todo jogo); desenho aprovado em 15.26.
Especificação: `docs/gpu-produced-data-plan.md` 15.27 diz o que ler e em que ordem (15.25 com 15.27; 15.13, 15.15 e 15.17 no que não mudam; sequências de teste em 15.21 e 15.24).
Não fazer: voltar o padrão da política a `cut` (fica `off`); o filtro do Fritchii (15.13 passo 9); a etapa 2; ampliar o alcance provado; nada além do que as seções pedem.
Ordem dos commits: (1) item 2 de 15.25, a sincronização cobre a marca, em `PlanNativeStorageUse` com teste no `storage-cache-harness` (inclusive a chave de marca em `0`), sozinho, porque age com qualquer política; (2) item 1, bits e proveniência pela marca, saindo o alcance inteiro, `past_window` e a aplicação nas páginas de lista; (3) item 3 com 15.27, o conjunto de alcance e o contador; (4) CL-B7; (5) CL-D5; (6) contadores de custo de 15.27 e do item 2. Cada commit compila e tem um efeito só; testes no commit do que testam.
Onde trabalhar: worktree próprio, branch criado do `dev`. O planejador lê e integra.
Pare: no fim da entrega; ou antes, pelos "Pare se" de 15.25 e de 15.23 (no registro), ou por lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2 de `docs/handoff-template.md`: relato 15.28 logo depois de 15.27, uma linha no `docs/history/validation-log.md`, `docs/code-index.md` e `docs/env-switches.md` atualizados, e `tools/msvc-check` sobre a entrega. Diga, por caso antigo do `gpu-written-lists-harness` que mudou de expectativa, qual e por quê.
```
