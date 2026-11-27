# Pedido em aberto ao revisor

**Lote recusado inteiro na janela (E1-A-B2, 10.33), revisão do diff** (contrato; `f87b1bfa..af6a0b81`, relato em
10.35). `Remap` e `NativeRemap` validam o pedido todo antes de mudar qualquer coisa (faixa retida ou liberada por
entrada anterior do mesmo lote → `Busy`, nada aplicado). Pré-revisão do planejador: o subagente consertou de passagem
um erro de contagem real (`MapNative4K` e `MapNativeImage` soltavam um pin não tomado ao receber `Busy`). **A julgar:**
a corrida declarada (pedido que viu a janela fechada e a vê abrir no meio pode sair com entradas aplicadas; fechar pede
contar o pedido inteiro como corpo em andamento); o ponto de parada no laço de remoção do `PinHandle`
(`nvmap.cpp:211–222`), onde o `Free` adiado impede o reuso, mas há um defeito anterior: `front()` em lista vazia e o
teste do `d_address` no handle errado, que existem também fora do fechamento.

Sem diff pronto para revisão nesta caixa.

- **E1 Parte A:** falta impedir que um pedido em lote confirme um remapeamento que foi recusado durante o fechamento (`critical-path-study.md` 10.33). A perda de notificações já foi corrigida.
- **E2:** desenho ajustado em 10.31. E2-1 foi despachado como experimento.
- **`diag_ceiling` e E1 Parte B:** diffs aprovados sobre `86a844fb` (`critical-path-study.md` 10.10 e 10.11).
- **DS-1:** revisado em `f88febe` (`debug-server.md` §5).
