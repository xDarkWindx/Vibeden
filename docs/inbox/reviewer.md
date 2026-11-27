# Pedido em aberto ao revisor

**Último resíduo de E1-A-B2 (10.26), revisão do diff** (contrato; `645570a1..2ba21fb5`, relato em 10.32). Na janela
de adiamento, mapa ou reserva sobre faixa com liberação retida é recusado (`Tegra::MemoryManager::Map`,
`DeviceMemoryManager::Map`, as ioctls fixas e de remapeamento do `nvhost_as_gpu`, que devolvem `Busy`), contado
(`refused_remaps=`) e avisado. Pré-revisão do planejador: fora da janela é uma leitura atômica a mais por mapa (não é
caminho de draw); ponto de parada no `HeapMapper::Map` (o retorno não tem valor de falha): o caso é coberto pela recusa
no `DeviceMemoryManager::Map` por baixo, e por leitura nenhuma memória muda por trás do endereço; um mutante instável
apareceu num caso TSan de 10.7 que não foi tocado (3 de 3 sozinho). Com isso o código de E1 está completo.

- **E2:** desenho revisto a pedido do usuário. A direção foi confirmada e E2-1 precisa de ajustes antes do experimento. A sonda de draws foi aprovada para diagnóstico (`critical-path-study.md` 10.30).
- **E1 Parte A:** falta impedir o reaproveitamento de endereços que a GPU ainda pode usar ao fechar (`critical-path-study.md` 10.26). A correção de notificações já foi aprovada.
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
