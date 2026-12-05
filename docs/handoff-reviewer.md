# Handoff: revisor

Atualizado em 2026-12-05. Re-revisão de P2-B em 10.250.

## 1. Agora

- Diffs `0e22be8..c47fcdb` (`10.183`): GR1 (`GR-B1..B6` fechados), BW1+BW2 (`BW-B1`), TEST-B1, FN2 + `4f073e5` (`FN2-B1`/`D1`), retirada HT1/HT2 (`6e3efda`), correções AMD/QCW (`09210ad`, `7b3e333`, `c097ae7`) e stats/harnesses `aprovados`.
- BW3-B1 aprovado para implementação. P0 aprovado no diff para medição. P2-A aprovado para implementação. P2-B aguarda delta sobre a confirmação da escrita no alvo (10.250). GR2 segue liberado para A/B opt-in no Windows (10.242).
- HT3 aguarda build e A/B no FE. Conferir tempo de captura, submissão e cauda (10.220).
- Deixas abertas de `10.183`: `GR1-D1` (ligar `ClearReadTrapPages`/`DisarmReadTrapArea` em `owner` no GR2), `BW-D1` (checar custo `BufferCacheMutex` no padrão `locked`), `FN2-D3` (somar `signal fence + memory invalidate`), `QCW-D1` (`MESA_RADV`).
- GR1-F1, DC3-F2, FN2-F1 e BW-F1 aprovados no diff. U4 padrão aguarda par de cauda.
- UB0 (`7a64354e`) e Dekker (`1d0715d3`) aprovados no diff em 10.196/10.197.
- `perf_report` segue com os dois bloqueios registrados em 10.105.
- EXP35. A peça 2 foi revertida em 10.87.
- Base nova: revisão concluída. D9 registra a reserva de núcleo sem thread de render no OpenGL/Windows.
- D1-B1 aprovado no diff (10.225). Windows confere bytes e custo no FE e no Ocarina. DMA e aviso QMD aprovados em 10.224.
- Inline esparso, queries e scratch de serviço aprovados no diff (10.227–10.229).
- DS-1 segue com o planejador, com DS-1-B1 a B3 registrados em debug-server.md §5.

- VM-0-D4 bloqueado pelo valor de crescimento explicado quando o censo cai (VM-0-B1, 7.10.44).
  VM-0-B2 fechado. A rodada aponta crescimento de `BadOverlap`.
- VM-1 bloqueado pela atribuição de corte e pela falta de medida da passada real (7.10.45).
- NAF-M bloqueado por junção da amostra, parcelas de tempo e origem da espera (32.135).
- 1A/1B parados por 32.117/32.119. Camada 2 aprovada como direção, com desenho próprio.
- Blocos Críticos 1 a 4 aprovados no diff. Evidência da rodada Windows em 32.115.

- Temas Qt (`ui/temas-v1` → `dev`): entregas até `4.1a` aprovadas na nuvem (`desenho-tecnico-ui-temas.md` 8) e integradas ao `dev` (com polimento visual subsequente); falta validação no Windows.

## 2. Aguardando validação

- E1 Parte A aprovada (10.43). Conferência de fechamento só nos logs das partidas normais.
- Rodada `181128` já lida (32.131 e 7.10.43). O A/B do VM-1 e a medida NAF-M aguardam os deltas.
- A correção de listas de 32.115 segue na frente aplicável enquanto o desenho SP fecha.

## 3. Passagens em aberto

- Próximos deltas de revisão: VM-1-B1/B2 e NAF-M-B1 a B3. VM-0-D5 e retirada da SP-T-M com o codador (32.134).
