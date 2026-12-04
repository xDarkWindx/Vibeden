# Handoff: planejador

Atualizado: 2026-12-04 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Seis diffs aprovados no `dev` (`10.196`/`10.197`/`10.206`):** `7a64354e` (`UB0`), `1d0715d3` (Dekker), `cef42c45` (`GR1-F1` `verify`), `1c76d897` (`DC3-F2`), `f43c9dce` (`FN2-F1`), `67b93a5f` (`BW-F1` `verify`). Build MSVC ao fim da fila.
- **UB2-A:** diff bloqueado em 10.216 pela classificação de textura e pela validação de BC3-B7. UB2-B aprovado no diff em 10.217, com validação conjunta após fechamento de UB2-A.
- **HT3:** desenho fechado em 10.213 por pedido do usuário. A fonte fica fixada sem sair do cache; revisão do diff e Windows pendentes.
- **Portões pós-Windows:** `U4` padrão espera re-par de cauda no Ocarina; `GR2` espera `GR1-F1` `verify=0` + teste integrado de texturas; `BW3` espera `BW-F1` `verify=0` + fronteira de dreno.
- **Pendências antigas:** `D1-B1` (`10.67`), `perf_report` (`10.105`), páginas voláteis (`10.113`).

## 2. Leia antes de agir
- `critical-path-study.md` 10.210–10.213 e 10.183, `plan.md`, `inbox/coder.md` e `inbox/reviewer.md`.

## 3. Aguardando validação
`windows-pending.md`: build MSVC da leva (`UB0`, Dekker, `GR1-F1`, `DC3-F2`, `FN2-F1`, `BW-F1` + `UB2`/`HT3`) e rodada pós-leva + re-par de cauda `U4` no Ocarina; FE na AMD (`QCW`); `F1`/`Q1`/`T2`; Ocarina `High` sem grama; jogos secundários.

## 4. Passagens em aberto
- **Revisor:** fechamento de UB2A-B4/B5 e diff de HT3.
- **Codador:** corrigir UB2-A e implementar HT3 (10.213).
- **Testador:** `handoff-tester.md` (janela estacionária `end-36..end-2` no Ocarina).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/*-ui-temas.md`, `tools/qt-library-harness/`).
- Ocarina: só comparar embaixo da sacada na janela estacionária (`end-36..end-2`, `sd` baixo; `end-61..end-1` pega aquecimento).
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (`LendReason::Diagnostic`).
- Pré-revisão: rodar `stats_sites.py --check` além dos harnesses; em `render-view-mutants.py`, rodar por nome.

