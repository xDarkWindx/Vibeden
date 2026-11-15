# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-15).** O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Item: as sondas da medida do caminho do draw (V10.3) e do DP0 rodam no nível 1 das estatísticas e custam ~4 FPS no FE (era ~1).
Classe: localizada (só quando sondas de estatística rodam; nenhum comportamento do emulador muda).
Especificação: `docs/speed-round.md` V10.7 (causa, correção, teste e medida).
Não fazer: mudar o que as linhas imprimem ou o texto delas; tirar sonda; mexer nas 6 linhas de desempenho do nível 1.
Ordem dos commits: (1) a consulta por grupo e nível em `BackStats`, com o teste; (2) as sondas, uma família por commit (draw e DP0 em `vk_graphics_pipeline.cpp`; uniformes em `buffer_cache.h`; anel e escritas do 3D; `FlushCaching`).
Onde trabalhar: worktree próprio, branch criado do `dev`. O planejador lê e integra.
Pare: no fim; ou se alguma sonda alimentar uma das 6 linhas do nível 1 (ela fica como está, e o relato diz qual).
Resposta: modelo 4.2 de `docs/handoff-template.md`, como V10.8 de `docs/speed-round.md`, uma linha no `docs/history/validation-log.md`, e `tools/msvc-check` sobre a entrega (inclusive com as macros do Qt: `-Dslots= -Dsignals=public -Demit=` nos cabeçalhos mudados).
```
