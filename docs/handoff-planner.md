# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Todos os desenhos fechados (`0 [B]`, `10.188`/`10.190`/`10.192`) e despachados ao codador (`inbox/coder.md`):** 1. retirada `EDEN_UNIFORM_CENSUS`, 2. ordem Dekker `seq_cst` (`page_ledger.h` + `render_thread.h`, `alignas(64)`), 3. `DC3-F2` + unificação dos 3 memos, 4. `FN2-F1`, 5. `GR1-F1` (`verify`, proteção de imagem fechada), 6. `BW-F1` (`verify`), 7. `UB2-A` → `UB2-B` (*wait-free*), 8. `HT3` (`staged`, por último).
- **Portões abertos após Windows:** `U4` padrão espera revisão do diff de `DC3-F2` e re-par de cauda no Ocarina; `GR2` espera `GR1-F1` `verify=0` + teste integrado de rearmação de texturas (página inteira + leitura curta); `BW3` espera `BW-F1` `verify=0` + fronteira de dreno (`10.188`).
- **Diretrizes vigentes (`plan.md` §4):** não descartar boa arquitetura/desbloqueio irmão sem ganho; auditar sempre regressão no caminho quente antes de codar e desenhar alternativa criativa (*wait-free*, pré-filtro, alinhamento) quando a forma direta custar desempenho.
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.192`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2-A/B` + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2` padrões; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Codador (`inbox/coder.md`):** fila completa de 8 itens aprovados (`0 [B]`).
- **Revisor (`inbox/reviewer.md`):** nenhum desenho pendente; aguarda diffs da fila despachada.
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

