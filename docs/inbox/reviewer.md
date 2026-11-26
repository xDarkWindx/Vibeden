# Pedido em aberto ao revisor

**E1-A-B1 de 10.18, IDs estáveis nas ações de syncpoint, revisão do diff** (contrato; `c5ae5924`, relato em 10.20).
Pré-revisão do planejador: a desregistração busca o ID sob a trava e não compara nó velho; a trava continua sendo
tomada mesmo para ID 0, a barreira de que o `nvhost_ctrl` depende (10.13); os chamadores não mudam. O teste (cancelar
A depois de rodar, com B pendente no mesmo syncpoint) falha no código antigo em `-O2` e aborta com `_GLIBCXX_DEBUG`.

**E1-A-B2 por 10.19, adiamento dos desmapeamentos, revisão do diff** (contrato; `6cb6be07..38120c33`, relato em 10.21).
Pré-revisão do planejador: os caminhos citados em 10.18 (IPC, `~IGpuWorker`, timer, vi, `nvhost_as_gpu`,
`heap_mapper`) chegam aos dois pontos adiados, conferido por leitura no relato; o dreno roda depois do `DrainWorker`,
antes do `CloseServices`; `Defer` só toma a própria trava. Desvio aceito: o dreno percorre a lista de donos vivos em vez
dos canais (um espaço de endereço sem canal ficaria de fora). **Lacunas declaradas pelo codador, a julgar:** (1) liberar
mapeamento esparso usa `MapSparse`, fora do adiamento (`nvhost_as_gpu.cpp:396–397,739–740`; página reservada lê zero,
hipótese de imagem errada no fechamento, não queda); (2) `UnregisterProcess` adiado mantém o ponteiro do processo, que
pode ficar solto se o mesmo desmonte soltar a última referência ao processo nas fases 1 a 4 (o processo do jogo vive
até `kernel.Shutdown()`, depois do dreno). `storage-cache-harness` já não compilava na base.

- **E1 Parte A:** pendem a perda de uma notificação ao cancelar outra e a liberação de memória ainda usada pela GPU durante o fechamento (`critical-path-study.md` 10.18).
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
