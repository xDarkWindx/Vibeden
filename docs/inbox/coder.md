# Pedido em aberto ao codador

Fila com **1 item** (classe: localizada). Os 3 deltas `[B]` anteriores (`C3-B3`, `PD2-E4e-B1`+`D1`, `PD2-E5-B1`/`B2` + `ResetCounter`) já foram entregues até `332ea06f`. **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Item 1 — Política `capture_compat=off|on` (modo compatível com Nsight Graphics / RenderDoc)

```text
Papel: codador. Traga a ponta do `dev`.
Item: política L4 `capture_compat=off|on` (padrão `off`). Classe: localizada.
Desenho fechado: `docs/measurement.md` 5.
Escopo:
- `src/core/policy_registry.h` (registrar `capture_compat=off|on`, padrão `off`; quando `on`, efetivar `render_thread=Off`, `draw_sides_parallel=false`, `gpu_thread_placement_pin=false` no `Snapshot`);
- `src/core/arm/dynarmic/arm_dynarmic_64.cpp` e `src/core/arm/dynarmic/arm_dynarmic_32.cpp` (quando `capture_compat`, `fastmem_pointer = std::nullopt` e `fastmem_exclusive_access = false`);
- `src/video_core/renderer_vulkan/renderer_vulkan.cpp` (quando `capture_compat`, `enable_validation = false` em `CreateInstance` e sem `debug_messenger`);
- `src/video_core/vulkan_common/vulkan_device.cpp` (quando `capture_compat`, remover `extensions.descriptor_buffer` antes do bloco que remove `buffer_device_address`, forçar `use_diagnostics_nv = false` e logar `[Policy] capture_compat=on: ...`);
- `src/video_core/renderer_vulkan/vk_present_manager.cpp` e `src/video_core/renderer_vulkan/vk_swapchain.cpp` (quando `capture_compat`, tratar `async_presentation` como `false`);
- `src/video_core/renderer_vulkan/vk_pipeline_cache.cpp` (quando `capture_compat`, `use_asynchronous_shaders = false` e `use_vulkan_pipeline_cache = false`);
- testes em `tools/policy-harness/` (cobrindo `capture_compat=off` padrão, `capture_compat=on` derrubando `render_thread`/`draw_sides=parallel`/`gpu_thread_placement=pin`, valor inválido rejeitado e mutação temporária confirmando falha sem a mudança);
- `docs/env-switches.md` no mesmo commit (`AGENTS.md` 4).
Não tocar: caminho quente de draw/dispatch/CPU (quando `capture_compat=off`, comportamento idêntico e zero ramificação quente), frente de UI.
Verificação: `sh tools/policy-harness/run.sh` (O2 e ASan+UBSan + `scenarios.py`), mutantes novos/afetados em `tools/policy-harness/mutants.sh`, `sh tools/msvc-check/run.sh <base>` com 0 achados, `docs_check.py --check` e `code_index.py --check`.
Entrega: atualizar tabela 2 de `docs/measurement.md` citando `EDEN_POLICY=capture_compat=on`, registrar linha em `docs/history/validation-log.md`, e esvaziar `docs/inbox/coder.md`.
```
