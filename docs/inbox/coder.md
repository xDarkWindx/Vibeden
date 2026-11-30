# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

1. **Fatia B2a** de `critical-path-study.md` 10.138: `DMACopy` e `DMAClear` divididos em traduzir e operar no endereço
   de dispositivo; o caminho postado e o `staged` passam os endereços que verificaram. Fecha o B2-B1 de 10.137.
   Se voltar com [B], o modo `on` do B2 fica em `off` e o item volta ao planejador para desenho novo; não sai da fila.

2. **U1** de `critical-path-study.md` 10.140 (o livro de páginas como dono único das estruturas de hoje; comportamento
   igual). **Não despachar U2 a U5:** esperam o parecer do rascunho 10.140.
3. De `critical-path-study.md` 10.141, nesta ordem: **FN1** (fence postada, **com os deltas FN1-B1 e FN1-B2 de 10.142**), **DC1** (dispatch em duas metades no
   lugar, com o censo) e **DC2** (as tabelas de compute viajam). **Não despachar IU1** (espera o B2a) **nem DC3 e DC4**
   (esperam o parecer).
4. De `critical-path-study.md` 10.145: **UB0** (censo dos uniformes, experimento de 4.1), **HD1** (a vista da render num
   header testado, mecânico) e **HD2** (`draw_state` sem o vetor). **Não despachar UB1 nem UB2.**

Já no `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3 e os deltas de 10.135.
F1, Q1 e T2 aprovados no diff (10.137).

**Não despachar:** os commits que viram padrão. O que falta para cada um está em 10.138 e em `windows-pending.md`.
O supervisor não desenha: a fila de 10.129 é do planejador.
