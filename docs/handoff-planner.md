# Handoff: planejador

Atualizado: 2026-12-03 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Despachados ao codador (aprovados em `10.188` e `10.190`):** 1. retirada `EDEN_UNIFORM_CENSUS`, 2. ordem Dekker `seq_cst` em `page_ledger.h` + `render_thread.h` (`alignas(64)`), 3. **`DC3-F2`** + unificação dos 3 memos (`LiveImagePages::All` + `confirmed_epoch` + clear vazio), 4. `BW-F1` em `verify`, 5. `HT3` (`staged`, por último). `U4` padrão espera diff de `DC3-F2` e re-par de cauda no Ocarina.
- **Três deltas finais enviados ao revisor (`critical-path-study.md` `10.191`):** (1) `FN2F1-B1` (`TryPushFireAndForget` usa o mesmo `++last_fence` sob `mutex`, `Woken` despacha `TickWork` direto, `HasAuxWake()` após `FrontWake::Arm()`); (2) `GR1F1-B1` (remove bypass `forced_flushed` em `ArmImageReadTraps`, mantém desarme de imagens fechado em `GR1`, teste integrado `owner` antes de `GR2`, ordem `DownloadMemory` corrigida); (3) `UB2-B2` (`NoteMappedGuestWriteChecked` + `GuardStable` envolvendo `SwizzleImage` E enumeração; 0 escritas compartilhadas no descarte pelo filtro no modo normal).
- **Diretriz nova registrada (`plan.md` §4):** sempre auditar regressão no caminho quente antes de codar e desenhar alternativa criativa (*wait-free*, pré-filtro, alinhamento) quando a forma direta custar desempenho.
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` `10.185`–`10.191`, `10.183`; `plan.md`; `inbox/coder.md`; `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: próxima rodada pós `DC3-F2` + `FN2-F1` + `GR1-F1` + `BW-F1` + `UB2` + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2` padrões; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor (`inbox/reviewer.md`):** rodada final dos 3 deltas em `10.191`.
- **Codador (`inbox/coder.md`):** 1. UB0, 2. ordem Dekker `page_ledger.h`, 3. `DC3-F2`, 4. `BW-F1` em `verify`, 5. `HT3` (por último; `10.191` passa na frente quando aprovado).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

