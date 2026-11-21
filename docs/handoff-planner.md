# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** pelo revisor (`5e54ce3`, `32.87`, 0 `[B]`) e registrado em `docs/windows-pending.md` para A/B na sacada (`53a880fd`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** desenho aprovado (`32.73`, `32.82`) e **despachado ao codador** em `docs/inbox/coder.md` (2 commits compiláveis: `RT-M1` e `PD2-WFI`, reaproveitando `RenderThread::fatal_halt` + `WaitListCut` + `FlushRegion` já prontos do Bloco 1).
- Próximo passo: receber a entrega do Bloco Crítico 2 (`32.88`) do codador e encaminhar ao revisor; e ler o A/B Windows do Bloco Crítico 1 quando o usuário rodar.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.72–32.87, `inbox/coder.md` e `windows-pending.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md`.
- Para revisor: nenhuma (aguarda entrega de `32.88`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Seguir o Protocolo Anti-Ciclo (`critical-path-study.md` 6): zero trabalho fora do caminho crítico; A/B separa Bloco 1 (antes vs Bloco 1) e depois Bloco 1 vs Blocos 1+2.
