# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Aprovados no diff (`10.196`/`10.197`):** `7a64354e` (`UB0`) e `1d0715d3` (ordem Dekker `seq_cst`).
- **Entregues com diff pendente (`10.201`–`10.204`, `0` achados `msvc-check`):** `cef42c45` (`GR1-F1` `verify`), `1c76d897` (`DC3-F2`), `f43c9dce` (`FN2-F1`), `67b93a5f` (`BW-F1` `verify`). Build MSVC ao fim da fila.
- **Delta `10.205` no revisor (rodada única):** fecha parada de `UB2-A` (`10.204`) mantendo `DrainQuietUniformWrites()` *wait-free* na entrada de `BindHostGraphicsUniformBuffers(stage)` (`buffer_cache.h:2461`), fixando Dekker `seq_cst` na varredura lenta dos 64 slots e a classificação exata de `verify` via `verify_pub_seq`/`verify_bucket_seq[64]`/`verify_global_epoch_seq`.
- **Codador não para:** `HT3` (`staged`) liberado já; `UB2-A` → `UB2-B` entram assim que `10.205` aprovar.
- **Portões pós-Windows:** `U4` padrão espera diff de `DC3-F2` + re-par de cauda no Ocarina; `GR2` espera `GR1-F1` `verify=0` + teste integrado de texturas; `BW3` espera `BW-F1` `verify=0` + fronteira de dreno.
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.205`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: build MSVC da leva (`UB0`, Dekker, `GR1-F1`, `DC3-F2`, `FN2-F1`, `BW-F1` + `UB2`/`HT3`) e rodada pós-leva + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2`; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** parecer em rodada única de `10.205` (`UB2-A`) + revisão dos 4 diffs entregues (`cef42c45`, `1c76d897`, `f43c9dce`, `67b93a5f`).
- **Codador (`inbox/coder.md`):** `HT3` liberado agora; `UB2-A` → `UB2-B` esperam só `10.205`.
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

