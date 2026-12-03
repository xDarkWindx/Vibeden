# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Análise concluída (`critical-path-study.md` `10.185`):** lidas as 41 partidas `Release` em `3a62dda` de `fa8f6f1` (`2026-12-02`) e `10.184` (`77734cf`) na janela estacionária (`perf_report.py`). Diretriz vigente: não descartar boa arquitetura nem o que libera gargalo irmão; corrigir bugs de contrato/implementação.
- **Validados e fechados:** `SB2` (`download_lots=positional`) e `SB3` (`submit_in_packet=on`) limpos e neutros no Windows; `QCW` (`query_copy_wait=last`) 0/37.601 mismatches e −0,3 ms na RTX 5060 Ti (falta só FE na AMD); `U4` (`render_marks=ledger`) 3/4 pares estáveis empatados ou melhores → liberado para padrão; `DC3+DC3-F1` zerou `BaseLayer` e baixou `compute` 22,7→7,0%, disparando o gatilho de `DC3-F2` (`marking=8,35 ms/s`); `HT3` (`10.183` §2) aceito e fechado; `E1` (30/30 limpos) e `BW-D1` (padrão neutro) conferidos.
- **Quatro contratos/deltas enviados ao revisor (`10.185` §3):** (1) `FN2-F1` (deadlock de `posted_fence=post`: `IncrementGuest` disparava `Composite` sob `syncpoint_manager.guard`); (2) `GR1-F1` (`verify disagree` em `memory.cpp:1123`: desarme antes de `OnCPURead`, destrava `GR2`, teto provado ~1 ms e −285 ms/s de `Cache locks: other` no Ocarina); (3) `BW-F1` (`word_manager.h:325` revogava 1,08 bi de páginas `Clean`, destrava `BW3`: 65,8% das escritas do FE sem trava e `disagree=0` em 1M escritas); (4) `UB2` (censo `UB0`: uniformes custam 90 ms/s Ocarina e 87 ms/s FE, 98%/88% mortos por `epoch`+`new_binding`).
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`), `findings.md` perto do teto de 128 KiB (perguntar ao usuário se arquiva linhas só-registro em `history/findings-record.md`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`, `10.183` e `10.176`–`10.178`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2` + `U4` padrão; FE na AMD (`QCW`); `F1`/`Q1`/`T2` padrões; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Codador (`inbox/coder.md`):** 1. `DC3-F2`, 2. `U4` padrão `ledger`, 3. retirada `EDEN_UNIFORM_CENSUS`, 4. `HT3` `staged` (`10.183` §2, por último).
- **Revisor (`inbox/reviewer.md`):** rodada única dos desenhos `10.185` §3 (`FN2-F1`, `GR1-F1`, `BW-F1`, `UB2`).
- **Testador:** `handoff-tester.md` (lembrar janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- `findings.md` no teto de 128 KiB / 480 linhas: reescrever/compactar no lugar e conferir `docs_check.py --check`.
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

