# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Despachados ao codador (aprovados em `10.188`):** 1. retirada `EDEN_UNIFORM_CENSUS`, 2. ordem Dekker `seq_cst` em `page_ledger.h` + `render_thread.h` (`10.187` §1.1), 3. `BW-F1` em `verify` (`10.187` §4 + regra de fronteira de `10.188`), 4. `HT3` (`staged`, por último).
- **Quatro deltas de fechamento enviados ao revisor (`critical-path-study.md` `10.189`):** (1) `DC3F2-B1`/U4 padrão (separa tradução de cobertura nos 3 memos via `LiveImagePages::All` + `confirmed_epoch`, sempre sobe `pending.Raise` se não confirmado; guarda clear vazio em `TryPostClear`); (2) `FN2F1-B1` (`WakeForSyncWork` via `SPSCQueue::WakeConsumer` em `consumer.cv_mutex` + `FrontWake::SessionEvent`, zero `state.write_lock`, `SyncRequests::TryPushFireAndForget` separado); (3) `GR1F1-B1` (`clean_for_disarm` exige `texture_area == nullopt` no `preemtive` e `!texture_cache.IsRegionGpuModified && !buffer_cache.IsRegionGpuModified` pós-flush); (4) `UB2-B2` (os 4 sítios de `SwizzleImage` + `kepler_compute:370` com fallback `epoch` se mapa instável; `concurrent_external_write` vs `missed_invalidation`).
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.189`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2` + `U4` padrão; FE na AMD (`QCW`); `F1`/`Q1`/`T2` padrões; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** rodada única dos 4 deltas de fechamento em `10.189`.
- **Codador (`inbox/coder.md`):** 1. retirada UB0, 2. ordem Dekker `page_ledger.h`, 3. `BW-F1` em `verify`, 4. `HT3` (por último; `10.189` passa na frente quando aprovado).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

