# Handoff: planejador

Atualizado: 2026-11-21 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Bloco Crítico 1:** **100% aprovado** (`5e54ce3`, `32.87`) e pronto para A/B Windows (`windows-pending.md`).
- **Bloco Crítico 2 (`RT-M1` + `PD2-WFI`):** em implementação com o codador (`inbox/coder.md`; relato reservado em `32.88`).
- **Bloco Crítico 3 (`LW-2b`, `FM-1`, `BC-U2`):** `LW-2b` e `BC3-B1`/`B2`/`B4` fechados (`32.93`); delta final **`32.94`** fechando `BC3-B5` (`BufferCache::NoteGuestWrite` sob `buffer_cache.mutex` via `NoteDirectGuestWrite` + `CacheLockMark` em `maxwell_dma` e via gancho do `FenceManager::PopAsyncFlushes` em `texture_cache` + teste TSan), `BC3-B6` (log exaustivo nomeando `keep`/`keep-verify` + declaração 4.1) e `BC3-D15`/`D16` enviado ao revisor (`inbox/reviewer.md`).
- Próximo passo: receber aprovação final do Bloco Crítico 3 (`32.94`) e a entrega do Bloco Crítico 2 (`32.88`; Bloco 3 só vai ao codador após `32.88`, `BC3-D14`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.89–32.94, `inbox/coder.md` e `inbox/reviewer.md`.
- `critical-path-study.md` 4, 6 e 7.

## 3. Aguardando validação
`windows-pending.md`: **Bloco Crítico 1 (`53a880fd`)** pronto para A/B na sacada; pendentes antigos: FE `acquire_answer=verify`, Bananza padrões novos, Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Bloco Crítico 2 (2 commits: `RT-M1` e `PD2-WFI`)** · `inbox/coder.md`.
- Para revisor: **Delta final do Bloco Crítico 3 (`BC3-B5`, `BC3-B6`, `draw-path-plan.md` 32.94)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Rótulo `32.88` em `draw-path-plan.md` segue reservado ao relato do Bloco Crítico 2; Bloco 3 só vai ao codador depois de `32.88` (`BC3-D14`).
