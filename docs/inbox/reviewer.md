# Pedido em aberto ao revisor

Volta de **delta único de desenho**: `PD2-E5-T1-B1` (`A1` e `A2` já aprovados em `f87dbb58`). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Delta único — Fechamento de `PD2-E5-T1-B1` (`draw-path-plan.md` 32.13)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: volta do delta de desenho PD2-E5-T1-B1 (só este [B]; A1 e A2 já aprovados em 32.12). Classe: contrato.
Desenho e fechamento: `docs/draw-path-plan.md` 32.12 (parecer) e 32.13 (fechamento).
Ponto a conferir: `enum class FramebufferRemoval { Flush, Defer }` entra como 3º parâmetro de `DeleteImage` (após `immediate_delete = false`), mantendo intacta a chamada do coletor em `texture_cache.h:204`, com `PendingRemovalPlan` em `src/video_core/texture_cache/pending_framebuffer_removals.h` (`T1-D3`) e apenas `TextureCache::UnmapMemory` passando `FramebufferRemoval::Defer`.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `docs/draw-path-plan.md` logo após 32.13, linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/reviewer.md`.
```
