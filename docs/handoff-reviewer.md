# Handoff: revisor

Atualizado em 2026-12-01. Parecer `10.177` (desenhos `10.168`/`10.172`/`10.176` e diffs `920f3f3..7bb688a`).

## 1. Agora

- Diffs `920f3f3..7bb688a` (`10.177`): U4 completo (`U4-B3` fechado), DC3+DC3-F1, SB2+SB2-B2 (`SB2-B1`/`B2` fechados), SB3, N2-F1 + `msvc-check` RTTI, IU1 e LR1 `batch` padrão (apto ao `main`) `aprovados`.
- Desenhos (`10.177`): delta DC3, DC3-F2, DC4 split e BW1/BW2 `aprovados`; delta `10.164` (`GR-B6`), `FN2` (`FN2-B1`) e `HT3` (`HT3-B1`, `HT3-B2`) `bloqueados`.
- Aguardando deltas: `GR-B6`, `FN2-B1`, `HT3-B1`, `HT3-B2` (`10.177`) e `TEST-B1` (`render_pages.h`).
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
