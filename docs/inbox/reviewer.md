# Pedido em aberto ao revisor

**E1-A-B1 de 10.18, IDs estáveis nas ações de syncpoint, revisão do diff** (contrato; `c5ae5924`, relato em 10.20).
Pré-revisão do planejador: a desregistração busca o ID sob a trava e não compara nó velho; a trava continua sendo
tomada mesmo para ID 0, a barreira de que o `nvhost_ctrl` depende (10.13); os chamadores não mudam. O teste (cancelar
A depois de rodar, com B pendente no mesmo syncpoint) falha no código antigo em `-O2` e aborta com `_GLIBCXX_DEBUG`.
E1-A-B2: desenho fechado em 10.19 (Neon), em implementação.

- **E1 Parte A:** pendem a perda de uma notificação ao cancelar outra e a liberação de memória ainda usada pela GPU durante o fechamento (`critical-path-study.md` 10.18).
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
