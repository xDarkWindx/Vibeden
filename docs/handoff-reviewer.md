# Handoff: revisor

Atualizado em 2026-12-01. Parecer de `10.164` (`10.165`) e dos diffs `ab2eee48..8957c24` (`10.166`).

## 1. Agora

- Diffs `ab2eee48..8957c24` (`10.166`): F1 `Deferred`, FN1-B4, remoção especulação, `page_ledger.h` (TEST-B1 parcial), SB1, guarda U4 + desvio `10.161`, LR1 e padrões W1/B1 no `dev` `aprovados`.
- Desenho `10.164` (`guest_read_protection`): `bloqueado` em `10.165` (`GR-B1` a `GR-B5`).
- Aguardando deltas: `SB2-B1/B2`, `U4-B3` (+ 3 consumidores), `TEST-B1` (`render_pages.h`) e `GR-B1..B5` (`10.165`).
- `perf_report` segue com os dois bloqueios registrados em 10.105.
- EXP35. A peça 2 foi revertida em 10.87.
- Base nova: revisão concluída. D9 registra a reserva de núcleo sem thread de render no OpenGL/Windows.
- D1-B1 segue com o planejador (10.67). Ocarina registrou sobreposições. A comparação exclui a cópia sinalizada.
- DS-1 segue com o planejador, com DS-1-B1 a B3 registrados em debug-server.md §5.

- VM-0-D4 bloqueado pelo valor de crescimento explicado quando o censo cai (VM-0-B1, 7.10.44).
  VM-0-B2 fechado. A rodada aponta crescimento de `BadOverlap`.
- VM-1 bloqueado pela atribuição de corte e pela falta de medida da passada real (7.10.45).
- NAF-M bloqueado por junção da amostra, parcelas de tempo e origem da espera (32.135).
- 1A/1B parados por 32.117/32.119. Camada 2 aprovada como direção, com desenho próprio.
- Blocos Críticos 1 a 4 aprovados no diff. Evidência da rodada Windows em 32.115.

## 2. Aguardando validação

- E1 Parte A aprovada (10.43). Conferência de fechamento só nos logs das partidas normais.
- Rodada `181128` já lida (32.131 e 7.10.43). O A/B do VM-1 e a medida NAF-M aguardam os deltas.
- A correção de listas de 32.115 segue na frente aplicável enquanto o desenho SP fecha.

## 3. Passagens em aberto

- Próximos deltas de revisão: VM-1-B1/B2 e NAF-M-B1 a B3. VM-0-D5 e retirada da SP-T-M com o codador (32.134).
