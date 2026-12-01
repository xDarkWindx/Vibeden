# Pedido em aberto ao codador

Para o supervisor, pelo roteiro de `critical-path-study.md` 10.125 ("Roteiro do supervisor").
Usuário, 2026-11-30: desserializar independente do ganho. Todo pacote entra com o padrão no caminho de hoje.

0. O conserto do HT1 (10.156, itens 1 a 4) entrou em `fb401795` e `6d02143f`: o FE chega à praça no padrão. Falta a
   revisão do diff, e o caso novo mais os mutantes `twice`/`noreset` em `mutants.py` (rodaram só avulsos no `cl`).

0b. **Próximo, antes da fila:** o diagnóstico `EDEN_LOCK_HOLD_CENSUS=2` de `critical-path-study.md` 10.158 item 1
   (experimento de 4.1: para cada tomada acima de 1 ms, ciclos da thread durante a tomada e a repartição pousar / área /
   resto; uma linha por janela; só Windows, `msvc-check` com 0 achados). A promoção de `speculate` (10.158 item 2)
   espera o par alternado do testador.

1. Fatia B2a entrou em `ece8a799`.

2. De `critical-path-study.md` 10.140, com 10.142 e 10.147: U1 (no `dev`, `e2f83788`), U2 (no `dev`, `54b93bbc`), U3 (só a peça pura; o resto parado em lacuna, 10.150) (U5 parado em lacuna, 10.149) (as marcas de hoje seguem decidindo).
   **Não despachar U4** (espera o delta U4-B2 em texto de pacote).
3. De `critical-path-study.md` 10.141, nesta ordem: FN1 encolhido (no `dev`, `92954afb`; lacuna do F1 em `none` em 10.148), DC1 (no `dev`, `515babf2`) e DC2 (no `dev`, `f2a6b2d7`). **Não despachar IU1, DC3 nem DC4** (deltas de 10.147 e o contrato SB).
4. De `critical-path-study.md` 10.145: UB0 (no `dev`, `81892ca6`), HD1 (no `dev`, be8847eb) e HD2 (no `dev`, `8fc9eb9f`) e UB1 (no `dev`, `6ce19817`). **Não despachar UB2.**
5. De 10.144, com 10.147: HT1 (no `dev`, `05ab8555`) e HT2 (no `dev`, `65695253`) (mantêm o empréstimo; contam produtor sem cópia e faixa coberta em parte).
   **Não despachar HT3 nem nada de 10.143** (BW espera o delta BW-B1 e o UB1).

Já no `dev`, padrão no caminho de hoje: leva 1, T1, T2, N1, N2, B1, B2, F1, Q1, W1, E1 a E3 e os deltas de 10.135.
F1, Q1 e T2 aprovados no diff (10.137).

**Não despachar:** os commits que viram padrão. O que falta para cada um está em 10.138 e em `windows-pending.md`.
O supervisor não desenha: a fila de 10.129 é do planejador.

**Liberado de novo (planejador, 2026-12-01), nesta ordem:**
- a correção do F1 em `none` (10.151: o `Deferred` sempre alcança);
- o resto do U3, commits 2 e 3 (10.151 responde as duas perguntas de 10.150);
- **SB1**, o censo dos lotes (10.152, experimento de 4.1);
- **U4** depois do U3 inteiro, **DC3** e **IU1** depois do U4, pelo texto de 10.153. Quando o parecer de 10.152 sair,
  **SB2, SB3 e HT3 passam à frente destes três** (10.154), o SB2 sem fusão na render e o HT3 com a cópia feita pelo
  leitor (10.156). Todo pacote leva as três linhas da terceira regra (10.156): travas, esperas, trabalho na trás.

**Saiu da caixa:** U5 (retirado em 10.151). **Esperam:** SB2 e SB3 (parecer de 10.152); HT3, a fence postada e o DC4
(depois do SB); UB2 (rodada do UB0).
