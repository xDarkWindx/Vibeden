# Pedido em aberto ao revisor

Fila de **volta de 3 deltas `[B]`** do parecer `ce576695` (revisar **só o delta**; itens aprovados em `29.21`, `30.8` e `34.5` não voltam). Cada parte é independente e pode ser respondida em ordem. **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 3 — Volta do delta `PD2-E5-B1`, `PD2-E5-B2` e `ResetCounter` postado

```text
Papel: revisor. Traga a ponta do `dev`.
Item: volta dos deltas PD2-E5-B1 (`7d4d7360`) e PD2-E5-B2 + `ResetCounter(ZPassPixelCount64)` postado (`54dbcfed`). Classe: contrato (delta de `draw-path-plan.md` 32.2 + extensão do mesmo desenho em 32.3).
Desenho e relato: `draw-path-plan.md` 32.2 (parecer), 32.3 (fechamento) e 32.4 (entrega do codador).
Diff a conferir: `git show 7d4d7360 54dbcfed` (`render_pages.h`, `render_view.h`, `vk_query_cache.h/.cpp`, `vk_rasterizer.h/.cpp`, `render_view.cpp`, `render-pages-mutants.py`, `render-view-mutants.py`).
Pontos a fechar:
1. B1 (`7d4d7360`): página de relatório postado marca `render_pages.h` para que escrita posterior de E na mesma página (mesmo sem imagem/pool/shader ali) envie/drene R antes.
2. B2 + `ResetCounter` (`54dbcfed`): clear, relatório de amostras e `ResetCounter(ZPassPixelCount64)` só são postados com folga estrita no snapshot do contador de amostras (`samples_room`), garantindo que R nunca alcance `Drain`/fence/buffer_cache com E rodando, e que o contador de alarme `samples drains in a posted packet` fica em 0.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `draw-path-plan.md` logo após 32.4, linha em `docs/history/validation-log.md`, e retirar esta Parte 3 de `docs/inbox/reviewer.md`.
```
