# Pedido em aberto ao codador

**DS-2 de `debug-server.md` seção 3** (planejador, 2026-11-25): ferramentas para a rodada dirigida pelo agente sair sem
remendo. Começa **depois** de a entrega das baixas adiantadas (`native_read_back`) estar no `dev`. Ordem: (2) `quit`, que
fecha pelo caminho do menu sem o diálogo e deixa o `run` salvar log e relatório; (3) espera por FPS estável numa faixa
durante N s (a carga do Ocarina roda a 60 FPS); (5) `vibeden.ps1 run -DebugServer`, com o nome do log pelo perfil; (6) o
roteiro do Ocarina (embaixo da sacada) como dado em `tools/debug-server`. (1) `overlay` e (4) print da janela só se não
tocarem `src/yuzu/`. Testes de `src/tests/core/nx2_debug_server.cpp` e `tools/debug-server/test_debug_mcp.py`;
`AGENTS.md` 6. Antes de numerar um relato, traga o topo do `dev`.
Harnesses em paralelo: cada codador usa a sua pasta de saída (`FRAME_STATS_OUT`, `POLICY_OUT`, ...).
