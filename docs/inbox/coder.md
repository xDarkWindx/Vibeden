# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

1. Fatia B2a entrou em `ece8a799`.

2. De `critical-path-study.md` 10.140, com 10.142 e 10.147: **U1, U2, U3 e U5** (as marcas de hoje seguem decidindo).
   **Não despachar U4** (espera o delta U4-B2 em texto de pacote).
3. De `critical-path-study.md` 10.141, nesta ordem: **FN1 só na forma encolhida de 10.147** (pular o release sem nada pendente e a delimitação de dono; **nenhuma fence é postada**), **DC1** (dispatch em duas metades no
   lugar, com o censo) e **DC2** (as tabelas de compute viajam). **Não despachar IU1, DC3 nem DC4** (deltas de 10.147 e o contrato SB).
4. De `critical-path-study.md` 10.145: **UB0** (censo dos uniformes, experimento de 4.1), HD1 (no `dev`, be8847eb) e **HD2** (`draw_state` sem o vetor) e **UB1** (depois do U1). **Não despachar UB2.**
5. De 10.144, com 10.147: **HT1 e HT2** (mantêm o empréstimo; contam produtor sem cópia e faixa coberta em parte).
   **Não despachar HT3 nem nada de 10.143** (BW espera o delta BW-B1 e o UB1).

Já no `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3 e os deltas de 10.135.
F1, Q1 e T2 aprovados no diff (10.137).

**Não despachar:** os commits que viram padrão. O que falta para cada um está em 10.138 e em `windows-pending.md`.
O supervisor não desenha: a fila de 10.129 é do planejador.
