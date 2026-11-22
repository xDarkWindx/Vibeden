# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Blocos Críticos 1, 2, 3 e `TC-M1` (Bloco 4): 100% aprovados** (`32.87`, `32.102`, `32.104`, `32.113`) → prontos para build/A/B Windows (`windows-pending.md`).
- **Bloco Crítico 4 (`QC-1`, `0991ef8`, `32.112`):** micro-delta final **`BC4-B5`** entregue (`TakeSpareOperations` por `clear()` + `swap()`, 0 alocações sob `guard`, 2 mutantes novos + 10 de reciclagem derrubados) → enviado ao revisor (`inbox/reviewer.md`). O `pending_operations.emplace_back(std::move(...))` sob `guard` foi decidido como resíduo teórico pré-existente (idêntico ao `std::deque` anterior em MSVC Debug, `AGENTS.md` 4).
- Próximo passo: receber aprovação de `BC4-B5` (`0991ef8`) do revisor → **100% dos Blocos Críticos 1–4 aprovados** para build e A/B no Windows!
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.111–32.113 e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos 1, 2, 3 e `TC-M1`** 100% aprovados; **`QC-1`** entra assim que o revisor aprovar `0991ef8`; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: nenhum (`inbox/coder.md` limpa; aguarda A/B Windows dos Blocos 1–4).
- Para revisor: **Diff do micro-delta final `BC4-B5` (`0991ef8`, `32.112`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
