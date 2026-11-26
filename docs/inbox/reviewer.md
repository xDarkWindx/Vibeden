# Pedido em aberto ao revisor

**`diag_skip` pula o draw na entrada, revisão do diff** (diagnóstico localizado; `1fe42bf5`, relato em 10.27). Com
`render_thread=on`, o draw pulado era recusado pelo `TryPostDraw` e emprestado à render só para pular lá; agora
`SkipsDrawAtEntry` decide no topo de `Draw` e `DrawIndirect`. Pré-revisão do planejador: com `diag_skip=off` é um ramo a
mais sobre membro lido no construtor; o draw pulado não toma as palavras carregadas, o mesmo que antes no slot.

Sem diff pronto para revisão nesta caixa (2026-11-26).

- **E1 Parte A:** falta impedir o reaproveitamento de endereços que a GPU ainda pode usar ao fechar (`critical-path-study.md` 10.26). A correção de notificações já foi aprovada.
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
