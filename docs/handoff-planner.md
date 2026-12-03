# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Deltas fechados e enviados ao revisor (`critical-path-study.md` `10.187`):** (1) `DC3-F2` + `page_ledger.h:1200` (lacuna achada pelo codador em sonda C++: `RetirePosition()` era lido antes de `retire_epoch->fetch_add(1)`, deixando o 2º despacho sem cobertura — também atingia `NoteRenderTargets`; fechado com Dekker `seq_cst` + `armed_packet`); (2) `FN2-F1` (`FN2F1-B1` + `[D]`: `executer` só enfileira `RunCompositeOnOwner` em `sync_ops` + `WakeForSyncWork()` não-bloqueante, preservando guest-antes-de-host sem trava em `SignalSyncPoint`); (3) `GR1-F1` (`GR1F1-B1` + `[D]`: `clean_for_disarm` confirmado pós-`FinishRead`, desarme condicional à geração sob `read_trap_mutex` em núcleos e serviços); (4) `BW-F1` (`BWF1-B1` + `[D]`: `claimed_epoch` + `FoldPendingClaims()` em `OnOutermostTake`/`SynchronizeMemoized`/`ForEachModifiedRange`, revogação só em `changed` incluindo `Untracked`/`CachedCPU`); (5) `UB2` (`UB2-B2` + `[D]`: Fatia A com `NoteGuestWrite`→`NoteUniformWrite`, `NoteExternalUniformWrite` em `FinishCounterReport`/`CounterReportAt`/`kepler_compute` e auditoria dos 13 sítios; Fatia B com pool + `pool-verify`).
- **Manutenção feita (`909e178`):** varredura item a item de `docs/findings.md` (157 entradas arquivadas em `history/findings-record.md`, 27 marcadas `[DÚVIDA]`, 127,7 → 80,4 KiB).
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.187`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2` + `U4` padrão; FE na AMD (`QCW`); `F1`/`Q1`/`T2` padrões; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** rodada única dos 5 deltas de contrato em `10.187`.
- **Codador (`inbox/coder.md`):** agora 1. retirada `EDEN_UNIFORM_CENSUS`, 2. `HT3` (`staged`, `10.183` §2); `DC3-F2` e `U4` padrão `ledger` pausados até parecer de `10.187` §1 (após aprovação, `10.187` passa na frente do `HT3`).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

