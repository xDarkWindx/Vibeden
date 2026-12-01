# Pedido em aberto ao revisor

Parecer anterior: `critical-path-study.md` 10.159. As decisões sobre ele estão em 10.163.

**A ler:**
- 10.163: a especulação retirada; o LR1 (pouso em lote: as três janelas de hoje viram por lote, mais conservador); o
  SB2-B1 na forma que você sugeriu; o SB2-B2 vale hoje também (defeito deduzido); U4-B3 por contagem; o tipo grudento
  por página para os três consumidores do U4; as linhas da terceira regra do DC3.
- O desvio do codador em 10.161: a direção invertida do `shadow_read_ahead` (o planejador concorda).
- 10.164, desenho novo (contrato): a leitura do jogo só para em página com dono de GPU; a política
  `guest_read_protection`, os três sítios que armam, o `verify` em sombra e as lacunas declaradas.
- Os diffs: o `Deferred` do F1 (`e573af1e`, `0a97097e`), U3 commits 2 e 3, U4 em parte, SB1, `LOCK_HOLD_CENSUS=2`; FN1-B4 (`595b7b19`); a remoção de
  `EDEN_SPECULATIVE_HANDLES` (`98b75eb2`); LR1 (`0e2b0e2e`..`644df004`; ponto do codador: no lote, escrita que chega
  entre duas entradas só é contada como `raced`, não pulada pela seguinte).

HT2 `verify` segue fora da rodada do FE. Páginas voláteis (10.112) aguardam F3 com os três bloqueios de 10.113.
