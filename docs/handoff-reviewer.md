# Handoff: revisor

Atualizado em 2026-11-22. Micro-delta de BC-U2 e TC-M1 revisto sobre `6b0d1f85`.

## 1. Agora

- Bloco Crítico 3: LW-2b e FM-1 aprovados (32.104); BC-U2 aprovado com BC3-B7 fechado (32.113).
- TC-M1 aprovado com BC4-B1 fechado (32.113) e BC4-B2 fechado (32.109).
- QC-1 com BC4-B3/B4 fechados e bloqueado por BC4-B5 (alocação de proxy no MSVC Debug, 32.111).
- Blocos 1 e 2 aprovados no diff (32.87 e 32.102).

## 2. Aguardando validação

- `windows-pending.md` para build e A/B dos Blocos 1 e 2, LW-2b, FM-1, BC-U2 e TC-M1. QC-1 aguarda o próximo delta.
- Em BC-U2, `keep-verify` primeiro na Base+`pin` e no Combo com WFI.

## 3. Passagens em aberto

- O codador já recebeu BC4-B5 (32.111). O planejador registra o fechamento de BC3-B7 e BC4-B1.
