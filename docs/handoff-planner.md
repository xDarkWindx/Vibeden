# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Blocos Críticos 1, 2, 3 e 4: 100% implementados e 100% aprovados no diff** (`32.87`, `32.102`, `32.104`, `32.113`, `32.114`)!
- Todas as caixas (`inbox/coder.md` e `inbox/reviewer.md`) estão **limpas**.
- Próximo passo: **build MSVC e A/B no Windows** (Ocarina na sacada + conferência FE para `TC-M1`, conforme `windows-pending.md`); após medir os Blocos 1–4, decidir se `PD2-COMPUTE` (`DispatchCompute` em `R`) entra ou não.
- Bloqueio: nenhum (aguardando rodadas Windows do usuário).

## 2. Leia antes de agir
- `windows-pending.md`, `draw-path-plan.md` 32.113–32.114 e `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Blocos Críticos 1–4** (`24a8236`+, todos aprovados) prontos para build MSVC e A/B no Windows; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: nenhum (`inbox/coder.md` limpa).
- Para revisor: nenhum (`inbox/reviewer.md` limpa).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
