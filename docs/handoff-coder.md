# Handoff: codador

Atualizado: 2026-11-21 · branch `dev`

## 1. Agora

- Em curso: nenhum. Entregue no `dev`, sem revisão do diff: **Bloco Crítico 1** (`8ff7262..7fd2469`, relato `draw-path-plan.md` 32.69; Windows pendente). Antes: **AUD-B1/AUD-D** e **Lote 4** (`L4-0`, `L4-1`; 32.55, 32.56); **`LW-2` passo (a) integrado + `LW3-D1`–`D4`** (`7ab233a0..HEAD`, relato `draw-path-plan.md` 32.46); **Lote 2** `BC-U1`/`BC-G1` (`8174258c..2beb9d29`, 32.33); **Lote 1** (`367c74af..954f3059`, `draw-path-plan.md` 32.24; `render-view-mutants.py` tem `block-bytes-kept` velho, rode por nome); `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`, `draw-path-plan.md` 32.18; caixa vazia), L4 `capture_compat=off|on` (`docs/measurement.md` 5), PD2-E4e (`draw-path-plan.md` 31.4 e 32.4: deltas C3-B3, E4e-B1 e E5-B1/B2 entregues) PD2-E5 (32.1 e delta B3/B4' em 32.8, `eec58a2`; `981d9a1..4b7f6e4`; `WaitForIdle` e fences coalescidas ficaram síncronos) GPU-AFFINITY (34.3, `746d747..86f8346`) e JIT-CLOCK (34.4, `bdee3a1..59b8855`).
- Próximo passo: o pedido da caixa (Bloco Crítico 1) foi atendido; esperar a leitura do planejador (que tira o pedido de `inbox/coder.md`). Do branch `dp0-sim` (2026-11-15, não publicado) continua a parte A do lote (recusas do tradutor no Ocarina com `cut`).

## 2. Leia antes de agir

- `inbox/coder.md` e as seções que ele cita.
- `code-index.md` e `findings.md`, antes de criar ou pesquisar algo.

## 3. Aguardando validação

`windows-pending.md`.

## 4. Passagens em aberto

Entregas já feitas e ainda sem revisão do diff: `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`, `draw-path-plan.md` 32.18); `capture_compat=off|on` (`docs/measurement.md` 5); PD2-E4e, PD2-E5, GPU-AFFINITY e JIT-CLOCK (`draw-path-plan.md` 31.1, 32.1, 34.3, 34.4); `plan.md` 1 (item 2) e 3; DP0 simulação (`draw-path-plan.md` 7.2); aplicação das seguradas nas command lists GPU (`gpu-produced-data-plan.md` 15.45, branch `coder-cl-held-apply`); contadores do custo das command lists GPU (15.53, no `dev`); linha da espera da trava por núcleo (`draw-path-plan.md` 11.2, `1e6c58a7`); protótipo de E2a (11.3); MD-0 (14.2); GW (13.1); protótipo de MD (14.3); UM-0 (`unified-memory-plan.md` 4.1).

## 5. Armadilhas desta tarefa

Nenhuma registrada. As entregas anteriores, com branch e faixa de commits: `history/handoff-coder-record.md`.
