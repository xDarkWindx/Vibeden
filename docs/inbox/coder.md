# Pedido em aberto ao codador

Fila organizada em **3 deltas `[B]` independentes** (Parte 1, `C3-B3`, entregue: `draw-path-plan.md` 30.10), vindos do parecer do revisor (`ce576695`; as outras duas partes — `PD2-E4-B8`, `GPU-AFFINITY` e `JIT-CLOCK` — foram aprovadas). Peça ao codador um por vez, na ordem; cada delta gera commits pequenos, compiláveis e prontos para `git bisect`, sempre trazendo a ponta atual do `dev` antes de começar. **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 2 — Delta `PD2-E4e-B1` (+ `PD2-E4e-D1`) (`CaptureHandles`: tradução estável entre limpeza e leitura)

```text
Papel: codador. Traga a ponta do `dev`.
Item: PD2-E4e-B1 + PD2-E4e-D1 (delta do parecer `draw-path-plan.md` 31.2). Classe: contrato.
Desenho fechado: `draw-path-plan.md` 31.3 (ler também 31.2).
Escopo: `src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_graphics_pipeline.cpp`, `src/tests/video_core/render_view.cpp` e `tools/render-view-mutants.py` (ou o script de mutantes de `render_view.h`).
Não tocar: caminho `render_thread=off`/`lent`, `CbufArray`, nem `vk_rasterizer.cpp`.
Verificação: `frame-stats-harness` em O2, ASan+UBSan e TSan (cobrindo tabela e registro com A limpa remapeada para B GPU-modified, alteração aberta, e registro GPU-modified sem leitura); mutantes novos e afetados de `render_view.h` (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados (conferindo `vk_graphics_pipeline.cpp`); `docs_check.py --check` e `code_index.py --check`.
Entrega: relato curto no modelo de `docs/handoff-template.md` em `draw-path-plan.md` (logo após 31.3), linha em `docs/history/validation-log.md`, e retirar esta Parte 2 de `docs/inbox/coder.md`.
```

---

## Parte 3 — Delta `PD2-E5-B1`, `PD2-E5-B2` e `ResetCounter` postado (ordenação de relatórios e orçamento de pressão de samples)

```text
Papel: codador. Traga a ponta do `dev`.
Item: PD2-E5-B1, PD2-E5-B2 e ResetCounter(ZPassPixelCount64) postado (delta do parecer `draw-path-plan.md` 32.2 + achado da rodada `19e4854`). Classe: contrato.
Desenho fechado: `draw-path-plan.md` 32.3 (ler também 32.2).
Escopo:
- Commit 1 (`PD2-E5-B1`): `src/video_core/render_pages.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/tests/video_core/render_view.cpp` e mutantes de `render_pages.h` / `render_view.h`.
- Commit 2 (`PD2-E5-B2` + `ResetCounter`): `src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_query_cache.cpp` (e cabeçalho se precisar expor snapshot), `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/tests/video_core/render_view.cpp` e mutantes de `render_view.h`.
Não tocar: `WaitForIdle`, `SignalFenceCoalesced*`, `CatchUpSite` (já aprovados em 32.2 como deixas).
Verificação: `frame-stats-harness` em O2, ASan+UBSan e TSan (cobrindo relatório→escrita→entrega em página sem imagem/pool/shader com R atrasada, e fila cheia / bancos esgotados para clear, relatório e reset); mutantes novos e afetados (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; `docs_check.py --check` e `code_index.py --check`.
Entrega: relato curto no modelo de `docs/handoff-template.md` em `draw-path-plan.md` (logo após 32.3), linha em `docs/history/validation-log.md`, e retirar esta Parte 3 de `docs/inbox/coder.md`.
```
