# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Aprovados no diff (`10.196`/`10.197`):** `7a64354e` (`UB0`) e `1d0715d3` (ordem Dekker `seq_cst`). Build MSVC fica ao fim da fila.
- **Deltas `10.199` no revisor (rodada única):** (1) `DC3F2-D3` (`10.197`): RAII `noexcept` em `Retire` (+ `~LedgerWriter() noexcept` idempotente via `epoch_open`) fecha `retire_epoch` para par sob `texture_cache.mutex` também em exceção; (2) `FN2-F1` (`10.198`): `CompositeSwapSlot { remaining, registering, ready_inline }` sob `request_swap_mutex` roda `RunCompositeOnOwner` no próprio lambda de registro (fora de `guard`, antes de liberar `WaitForComposite`) quando todas as fences já fecharam durante o registro.
- **Codador não para:** segue na fila já aprovada (`0 [B]`): `GR1-F1` (`verify`) → `BW-F1` (`verify`) → `UB2-A` → `UB2-B` → `HT3`; `DC3-F2` e `FN2-F1` entram na frente assim que `10.199` aprovar.
- **Portões pós-Windows:** `U4` padrão espera diff de `DC3-F2` + re-par de cauda no Ocarina; `GR2` espera `GR1-F1` `verify=0` + teste integrado de texturas; `BW3` espera `BW-F1` `verify=0` + fronteira de dreno.
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.199`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: build MSVC de `UB0` + Dekker e próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2-A/B` + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2`; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** parecer em rodada única de `10.199` (`DC3F2-D3` + `FN2-F1` `WaitForComposite`).
- **Codador (`inbox/coder.md`):** `GR1-F1` → `BW-F1` → `UB2-A/B` → `HT3` (`DC3-F2` e `FN2-F1` esperam só `10.199`).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

