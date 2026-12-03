# Handoff: codador

Atualizado: 2026-12-03 · branch `dev`

## 1. Agora

- **BW-F1:** entregue em verify (10.204). Diff aprovado em 10.206, Windows pendente. **UB2-A:** volta ao planejador pela classificação de verify (UB2A-B3).

- **GR1-F1:** entregue em verify (`cef42c45`, 10.201). Faltam diff e Windows.

- **UB0 e ordem Dekker:** entregues (10.193–10.194). Build MSVC ao fim da fila por decisão do usuário.
- **DC3-F2:** liberado para implementação com o fechamento da época também em exceção (10.199 §1, aprovado em 10.200).
- **FN2-F1:** liberado para implementação com a composição imediata antes de concluir a fence de registro (10.199 §2, aprovado em 10.200).
- **HT3:** retirada de HT1/HT2 entregue (`6e3efda5`). `staged` tem desenho fechado (10.183 §2) e fica por último.
- Entregas anteriores ainda sem parecer: seção 4 e `history/handoff-coder-record.md` (2026-12-02).

## 2. Leia antes de agir

- `inbox/coder.md` e as seções que ele cita.
- `code-index.md` e `findings.md`, antes de criar ou pesquisar algo.

## 3. Aguardando validação

`windows-pending.md`.

## 4. Passagens em aberto

Entregas ainda sem revisão do diff: Bloco Crítico 3 (32.97); `PD2-E5-S1` (`66cbd7a`) e `PD2-E5-H1` (`127f916`, `draw-path-plan.md` 32.18); `capture_compat=off|on` (`docs/measurement.md` 5); PD2-E4e, PD2-E5, GPU-AFFINITY e JIT-CLOCK (`draw-path-plan.md` 31.1, 32.1, 34.3, 34.4); `plan.md` 1 (item 2) e 3; DP0 simulação (`draw-path-plan.md` 7.2); aplicação das seguradas nas command lists GPU (`gpu-produced-data-plan.md` 15.45, branch `coder-cl-held-apply`); contadores do custo das command lists GPU (15.53, no `dev`); linha da espera da trava por núcleo (`draw-path-plan.md` 11.2, `1e6c58a7`); protótipo de E2a (11.3); MD-0 (14.2); GW (13.1); protótipo de MD (14.3); UM-0 (`unified-memory-plan.md` 4.1).

- Fora do delta: parte A do lote de command lists do Ocarina em `dp0-sim` (2026-11-15, branch local da sessão anterior).

## 5. Armadilhas desta tarefa

Em `render-view-mutants.py`, rode os mutantes por nome (27 padrões já quebrados em `origin/dev`, 10.179). WSL: o git não lê o worktree (clone `--shared` em `/tmp`), scripts `.sh` em CRLF pedem `tr -d '\r'`, TSan só com `setarch -R`. O `ir_suite.sh` só compila em O0: O2 e ASan/UBSan do TU de teste à mão (32.110; UBSan pelo clang, com `libclang-rt-18-dev` e `-no-pie`). frame-stats pede fmt 10 (`CXX="g++ -isystem /tmp/native-ir/fmtinc -DFMT_HEADER_ONLY"`). `block-bytes-kept` segue com padrão antigo. As entregas anteriores, com branch e faixa de commits: `history/handoff-coder-record.md`.
