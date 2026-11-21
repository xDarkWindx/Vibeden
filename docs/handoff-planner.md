# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) e pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** em implementação com o codador (`inbox/coder.md`; relato reservado em `32.88`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** desenho **100% aprovado** (`2250ff3`, `32.95`, 0 `[B]`, com `BC3-D17` para usar `MemoryTrackerBase` + `UniformKeepTable` reais no teste TSan). Por `BC3-D14`, entra na caixa do codador logo após `32.88` entrar na `dev`.
- Próximo passo: receber a entrega do Bloco Crítico 2 (`32.88`), encaminhar o diff do Bloco 2 ao revisor (conferindo `BC3-D16`: `GpuModified` em `E` no WFI) e despachar o Bloco Crítico 3 aprovado ao codador.
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.72–32.95, `inbox/coder.md` e `windows-pending.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md` (Bloco Crítico 3 aprovado na fila logo após `32.88`).
- Para revisor: nenhuma (aguarda entrega de `32.88`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.88` em `draw-path-plan.md` segue reservado ao relato do Bloco Crítico 2; ao despachar o Bloco 3, incluir `BC3-D17` (teste TSan com `MemoryTrackerBase` e `UniformKeepTable` reais).
