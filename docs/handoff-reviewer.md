# Handoff: revisor

Atualizado em 2026-11-30. Parecer do lote em 10.105 do estudo do caminho crítico.

## 1. Agora

- `perf_report` volta ao planejador. Média e cauda usam quadros diferentes e o resumo pode engolir erro de relógio (10.105).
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

- Temas Qt (`ui/temas-v1`): `4b` aprovada (`4b.9`); `5b` aprovada e `5a`/`6` bloqueadas por `5a-B1` e `6-B1` (`desenho-tecnico-ui-temas.md` 6.2). O planejador fecha os [B] sem nova rodada. Falta o Windows.

## 2. Aguardando validação

- E1 Parte A aprovada (10.43). Conferência de fechamento só nos logs das partidas normais.
- Rodada `181128` já lida (32.131 e 7.10.43). O A/B do VM-1 e a medida NAF-M aguardam os deltas.
- A correção de listas de 32.115 segue na frente aplicável enquanto o desenho SP fecha.

## 3. Passagens em aberto

- Próximos deltas de revisão: VM-1-B1/B2 e NAF-M-B1 a B3. VM-0-D5 e retirada da SP-T-M com o codador (32.134).
