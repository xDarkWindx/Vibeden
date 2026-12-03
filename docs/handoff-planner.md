# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Entregues no `dev` (`a27965d`):** `7a64354e` (`UB0` retirado) e `1d0715d3` (ordem Dekker `seq_cst` em `page_ledger.h` + `render_thread.h`, 222 `-O2`, 8/8 mutantes, 0 `msvc-check`).
- **Delta `10.195` no revisor (rodada única):** fecha a lacuna `10.194` de `DC3-F2` com época par/ímpar em `retire_epoch` (`LedgerWriter::Finish()` fecha para par após `pending.Raise` + `live.ClearPages`; nenhuma confirmação/`rt_marked` arma com época ímpar).
- **Codador não para:** segue na fila já aprovada (`0 [B]`): `FN2-F1` → `GR1-F1` (`verify`) → `BW-F1` (`verify`) → `UB2-A` → `UB2-B` → `HT3`; `DC3-F2` entra na frente assim que `10.195` aprovar.
- **Portões pós-Windows:** `U4` padrão espera diff de `DC3-F2` e re-par de cauda no Ocarina; `GR2` espera `GR1-F1` `verify=0` + teste integrado de texturas; `BW3` espera `BW-F1` `verify=0` + fronteira de dreno. Build MSVC de UB0 e Dekker fica para o fim da fila (usuário, 2026-12-03).
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.195`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: build MSVC de `UB0` + Dekker e próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2-A/B` + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2`; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** parecer em rodada única do delta `10.195` + diffs `7a64354e` e `1d0715d3`.
- **Codador (`inbox/coder.md`):** `FN2-F1` → `GR1-F1` → `BW-F1` → `UB2-A/B` → `HT3` (`DC3-F2` espera só `10.195`).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

