# Handoff: codador

Atualizado: 2026-11-30 · delta `4b` dos temas na branch `ui/temas-v1`

## 1. Agora

- Em curso: nenhum. Entregues na branch `ui/temas-v1`: delta e fechamento do bloco de manifestos, descoberta de pacotes, busca por ID e caso Pokopia (`686a924..7d3e440`, relato 2.2), o delta 2.4 (`2a5dc72..40eec29`, relato 2.5) e 2.5-D1 (`34cc194`, relato 2.8) a 3a (`dc850d1^..30ace9a`, relato 3.1) o delta 3.3 (`60ceae3..07f94ba`, relato 3.4) e a 3b (`dc0b63c..8282b5a`, relato 3.7) o delta 3.9 (`d8224f5..6444282`, relato 3.10) a 3c (`9fe7945..6bd857b`, relato 3.13) o delta 3.14 com 3c-B1 (`f061d5f..510a0f6`, relato 3.16), o delta 3.14-B1 (`ea25835`, relato 3.20), a 3.22 (`b52bf89..12e5f52`, relato 3.23; encerrada em 3.31), a 3d (`afee0ce..775d7b8`), a 4a (`8654174..5dc61cf`, relato 4a.4) o delta 4a (`55a2ec7..678b75f`, relato 4a.7) a 4b (`2694098..748e4b3`, relato 4b.4) e o delta 4b (`1c81a57..039eb87`, relato 4b.8), todos em `desenho-tecnico-ui-temas.md`.
- Entregues no branch `dp0-sim`, sem revisão do diff nem push: cortes locais 1 (`draw-path-plan.md` 18.4, `49b36f7a..ad366d99`; item 3 não feito), protótipo de E2a (11.3, `724d0e8b..21212136`), MD-0 (14.2, `4d61af56..4073a3a1`), GW (13.1, `4073a3a1..35cdf38a`) protótipo de MD (14.3, `d2be8b21..6219f20a`) e UM-0, a sonda `guest_memory_import=probe` (`unified-memory-plan.md` 4.1, `deb417a6..3c988026`); ID e `diag_skip` sem a apresentação de CPU (`draw-path-plan.md` 20.4, `95a4012f..HEAD`, sem push).
- Próximo passo: leitura do planejador e revisão do diff do delta `4b` (relato 4b.8); build Windows.

## 2. Leia antes de agir

- `inbox/coder.md` e as seções que ele cita.
- `code-index.md` e `findings.md`, antes de criar ou pesquisar algo.

## 3. Aguardando validação

`windows-pending.md`.

## 4. Passagens em aberto

Entregas já feitas e ainda sem revisão do diff: `plan.md` 1 (item 2) e 3; DP0 simulação (`draw-path-plan.md` 7.2); aplicação das seguradas nas command lists GPU (`gpu-produced-data-plan.md` 15.45, branch `coder-cl-held-apply`); contadores do custo das command lists GPU (15.53, no `dev`); linha da espera da trava por núcleo (`draw-path-plan.md` 11.2, `1e6c58a7`); protótipo de E2a (11.3); MD-0 (14.2); GW (13.1); protótipo de MD (14.3); UM-0 (`unified-memory-plan.md` 4.1).

## 5. Armadilhas desta tarefa

- Harness Qt: um CHECK falho sai por `std::exit` e o processo cai com SIGSEGV depois; vale a linha `theme.cpp:N` impressa antes.
- `MediaProvider::CancelAll` mata os pedidos das folhas também: a lista cancela só os slots `legacy:N`.

As entregas anteriores, com branch e faixa de commits: `history/handoff-coder-record.md`.
