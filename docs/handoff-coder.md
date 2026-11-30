# Handoff: codador

Atualizado: 2026-11-30 · branch `ui/temas-v1`

## 1. Agora

- **Delta do `EDEN_REPORT_VERSION_READ`** entregue em `critical-path-study.md` 10.98 (peça 1; dominante não fechado,
  candidato WFI); aguarda a linha do Windows (`handoff-tester.md` 1).

- **E1** entregue nas duas partes (`critical-path-study.md` 10.8 e 10.9); delta de 10.12 (B1, B3, B4) em 10.13; E1-A-B1 de 10.18 (IDs estáveis nas ações de syncpoint) entregue em 10.20, aguarda revisão do diff. **E1-A-B2:** passos 1 e 2 de 10.14 entregues (10.15); passo 3 pelo adendo 10.16 entregue (10.17): sessões e `audio_core` destruídos depois da Fase 4; adiamento dos desmapeamentos pelo adendo 10.19 entregue (10.21); os resíduos de 10.22 pelo adendo 10.23 (`MapSparse`, reuso de faixas, barreira de corpos em andamento, guarda do nulo) entregues em 10.25 (branch `coder/e1-a-b2-10-23`, sem push); o último resíduo (10.26: mapa ou reserva sobre liberação retida) recusado na janela em 10.32 (branch `coder/e1-a-b2-10-26`, sem push; STOP em `HeapMapper::Map`); o lote que libera e remapeia (10.33) recusado inteiro em 10.35 (branch `e1-batch-refusal`, sem push; STOP no despejo de `NvMap::PinHandle`); aguarda revisão do diff.

- **E1-A-B2 (fecho de 10.36)** entregue em 10.41 e **D1** em 10.42, os dois no `dev` e pré-revisados (10.40); aguardam o revisor e o Windows. Próximo: **E2-2** (`inbox/coder.md`). **D1 delta** (10.47) entregue em 10.50 (branch `coder/d1-delta`, sem push; `4f0b634..41eb8b9`).

- **E2-2** (`e2_samples_budget=off|e2-2a|e2-2`, padrão `off`) entregue em `critical-path-study.md` 10.45 (branch `coder/e2-2-samples-budget`, sem push); aguarda a pré-revisão, o revisor e o A/B (`windows-pending.md`).

- **DS-1** (servidor de depuração portado do Lichii) entregue; aguarda revisão do diff (`inbox/reviewer.md`). Numa sessão na máquina do usuário, o agente dirige o jogo por `tools/debug-server/debug_mcp.py` (`debug-server.md` 1).
- Micro-delta final **BC4-B5** (QC-1) entregue em `0991ef8` (`draw-path-plan.md` 32.112); aguarda revisão do diff. BC3-B7 e BC4-B1 aprovados (32.113).
- Próximo na fila: Bloco Crítico 4 (32.100).
- **Temas Qt** (`ui/temas-v1`, `desenho-tecnico-ui-temas.md` 8): `5a`, `5b`, `6`, `8`, `6b` e `8.4` entregues (relatos 6.3, 8.3, 6b.1, 8.5); aguardam revisor e Windows. Depois: `8.1c`.

## 2. Leia antes de agir

- `inbox/coder.md` e as seções que ele cita.
- `code-index.md` e `findings.md`, antes de criar ou pesquisar algo.

## 3. Aguardando validação

`windows-pending.md`.

## 4. Passagens em aberto

Entregas ainda sem revisão do diff: Bloco Crítico 3 (32.97); `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`, `draw-path-plan.md` 32.18); `capture_compat=off|on` (`docs/measurement.md` 5); PD2-E4e, PD2-E5, GPU-AFFINITY e JIT-CLOCK (`draw-path-plan.md` 31.1, 32.1, 34.3, 34.4); `plan.md` 1 (item 2) e 3; DP0 simulação (`draw-path-plan.md` 7.2); aplicação das seguradas nas command lists GPU (`gpu-produced-data-plan.md` 15.45, branch `coder-cl-held-apply`); contadores do custo das command lists GPU (15.53, no `dev`); linha da espera da trava por núcleo (`draw-path-plan.md` 11.2, `1e6c58a7`); protótipo de E2a (11.3); MD-0 (14.2); GW (13.1); protótipo de MD (14.3); UM-0 (`unified-memory-plan.md` 4.1).

- Fora do delta: parte A do lote de command lists do Ocarina em `dp0-sim` (2026-11-15, branch local da sessão anterior).

## 5. Armadilhas desta tarefa

Em `render-view-mutants.py`, rode os mutantes por nome. O `ir_suite.sh` só compila em O0: O2 e ASan/UBSan do TU de teste à mão (32.110; UBSan pelo clang, com `libclang-rt-18-dev` e `-no-pie`). frame-stats pede fmt 10 (`CXX="g++ -isystem /tmp/native-ir/fmtinc -DFMT_HEADER_ONLY"`). `block-bytes-kept` segue com padrão antigo. As entregas anteriores, com branch e faixa de commits: `history/handoff-coder-record.md`.
- Harness Qt: CHECK falho sai por `std::exit` (o SIGSEGV depois não conta); visibilidade só depois do laço de eventos.
- Harness Qt: `Json::parse` lá ordena as chaves (o app usa `ordered_json`): ache escolhas por ID, não por índice.
