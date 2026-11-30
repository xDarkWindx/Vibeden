# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor"), um pacote por codador.
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

Deltas de `critical-path-study.md` 10.135, que aceita os seis [B] do parecer 10.134. Em ordem, um por vez:

1. **Delta do F1** (F1-B1 e F1-B2): `coalesced_pending` e `coalesced_count` atômicos, a regra de quem anexa escrita no
   header, a guarda antes da leitura na release que soma; o teste dos dois sinais em paralelo sob ThreadSanitizer.
2. **Delta do Q1** (Q1-B1): a escolha entre publicar e adiar vira parâmetro de `CounterReportAt`; o report postado
   leva a decisão no pacote. Depois do delta do F1.
3. **Delta do B2** (B2-B1 e B2-B2): só posta com faixas contíguas e mapa da mesma geração; o teste de página de lista
   na mesma tomada da trava; a decisão "sem espera de GPU" válida durante a operação.
4. **Delta do T2** (T2-B1): o fluxo vira componente em header, testado com um dono que arma no meio da escrita; o
   `verify` roda a rechecagem em sombra.

É o delta único de cada pacote. Um [B] novo no mesmo pacote volta ao planejador; não se abre terceiro giro.

Já no `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3, delta de P1-B1.

**Não despachar:** os commits que viram padrão. Esperam os deltas acima, o parecer deles e uma partida `verify` de
cada jogo com `disagree` em zero. O supervisor não desenha: a fila de 10.129 é do planejador.
