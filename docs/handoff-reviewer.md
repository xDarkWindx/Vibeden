# Handoff: revisor

Atualizado em 2026-11-27. Pareceres de E1 Parte A e D1 no estudo do caminho crítico, 10.43 e 10.44.

## 1. Agora

- E2-1 despachado como experimento após os ajustes em `critical-path-study.md` 10.31.
- Base nova: revisão concluída. D9 registra a reserva de núcleo sem thread de render no OpenGL/Windows.
- D1 volta ao planejador. O contador em zero pode coexistir com sobrescrita. Falta uma validação que cubra esse caso (10.44).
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
