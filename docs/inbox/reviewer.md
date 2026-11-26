# Pedido em aberto ao revisor

**E1-A-B2 por 10.23, resíduos de 10.22, revisão do diff** (contrato; `33044f12..b2300d2c`, relato em 10.25).
`MapSparse` na mesma fila; devoluções dos alocadores de VA, do pin do host1x e do `HeapMapper` retidas até o dreno;
barreira que faz a Fase 1 esperar os desmapeamentos em andamento; leitura e escrita de ponteiro nulo absorvidas e
contadas só com a janela aberta. Pré-revisão do planejador: as quatro conferências voltaram positivas com arquivo e
linha (nenhum corpo de desmapeamento espera algo que a Fase 1 solta depois; cada pedido roda uma vez; todos os sítios
passam pelo portão; fora da janela o caminho é o de antes). **Pontos a julgar:** o teste de nulo em
`ReadBlockImpl`/`WriteBlockImpl` não existia e foi criado (uma comparação por pedaço de página, não medida); corrida
estreita do `HeapMapper` que cai no caso "Map sobre Unmap adiado" de 10.21; o `msvc-check` tem uma falha da ferramenta
em `nvhost_as_gpu.cpp` (o clang 18 cai também na base; `g++ -fsyntax-only` limpo).

- **E1 Parte A:** a correção de notificações foi aprovada. Falta proteger a memória gráfica em todos os caminhos de liberação durante o fechamento (`critical-path-study.md` 10.22).
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
