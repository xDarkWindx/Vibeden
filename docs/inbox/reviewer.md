# Pedido em aberto ao revisor

Fila de **volta de 3 deltas `[B]`** do parecer `ce576695` (revisar **só o delta**; itens aprovados em `29.21`, `30.8` e `34.5` não voltam). Cada parte é independente e pode ser respondida em ordem. **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 1 — Volta do delta `C3-B3` (`acquire_answer`: tradução estável em volta da consulta)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: volta do delta C3-B3 (`8ac28570`). Classe: contrato (só o delta do `[B]` de `draw-path-plan.md` 30.8).
Desenho e relato: `draw-path-plan.md` 30.8 (parecer), 30.9 (fechamento) e 30.10 (entrega do codador).
Diff a conferir: `git show 8ac28570` (`acquire_answer.h`, `puller.cpp`, `acquire_answer.cpp`, `acquire-answer-mutants.py`).
Ponto a fechar: confirmar que a leitura de `MapGeneration` antes e depois da consulta fecha a corrida de remap A→B (inclusive sob troca concorrente no mesmo quadro) e que não sobra ramo sem checagem de geração.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `draw-path-plan.md` logo após 30.10, linha em `docs/history/validation-log.md`, e retirar esta Parte 1 de `docs/inbox/reviewer.md`.
```

---

## Parte 2 — Volta do delta `PD2-E4e-B1` (+ `D1`) (`CaptureHandles`: tradução estável e registro GPU-modified)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: volta do delta PD2-E4e-B1 + D1 (`fe631626`). Classe: contrato (só o delta do `[B]` de `draw-path-plan.md` 31.2).
Desenho e relato: `draw-path-plan.md` 31.2 (parecer), 31.3 (fechamento) e 31.4 (entrega do codador).
Diff a conferir: `git show fe631626` (`render_view.h`, `vk_graphics_pipeline.cpp`, `render_view.cpp`, `render-view-mutants.py`).
Ponto a fechar: confirmar que prova de limpeza e cópia da tabela e do registro usam uma única tradução estável (sem janela de remap A limpa → B GPU-modified), que alteração aberta e registro GPU-modified (D1) caem em empréstimo sem ler memória do jogo, e que o caso de reuso do slot segue fechado.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `draw-path-plan.md` logo após 31.4, linha em `docs/history/validation-log.md`, e retirar esta Parte 2 de `docs/inbox/reviewer.md`.
```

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

---

## Parte 4 — Revisão do diff `capture_compat=off|on` (modo compatível com Nsight Graphics / RenderDoc)

```text
Papel: revisor. Traga a ponta do `dev`.
Item: política L4 `capture_compat=off|on` (`ac68d9b`, docs em `7e15a78`). Classe: localizada (uma revisão do diff).
Desenho fechado: `docs/measurement.md` 5.
Diff a conferir: `git show ac68d9b` (`policy_registry.h`, `arm_dynarmic_32.cpp`, `arm_dynarmic_64.cpp`, `renderer_vulkan.cpp`, `vulkan_device.cpp`, `vk_present_manager.cpp`, `vk_swapchain.cpp`, `vk_pipeline_cache.cpp`, `src/tests/common/policy.cpp`, `tools/policy-harness/mutants.py`, `docs/env-switches.md`).
Pontos a conferir: padrão `off` sem alterar comportamento nem tocar caminho quente; `on` desliga todos os itens do desenho (`fastmem`, `descriptor_buffer`+`buffer_device_address`, `aftermath`, `validation`, `async_presentation`, `async_shaders`, `vk_pipeline_cache`, `render_thread`, `draw_sides=parallel`, `gpu_thread_placement=pin`) e loga `[Policy] capture_compat=on: ...`.
Entrega: parecer curto (modelo `docs/handoff-template.md`) em `docs/measurement.md` logo após a seção 5, linha em `docs/history/validation-log.md`, e retirar esta Parte 4 de `docs/inbox/reviewer.md`.
```

