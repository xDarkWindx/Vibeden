# Harness da L4 (onda 1)

Roda os mesmos arquivos Catch2 do alvo integrado `tests`: `common/policy.cpp`,
`policy_session_peer.cpp` e `video_core/compute_write_order.cpp` (as receitas puras da política `compute_write_order`,
`renderer_vulkan/compute_write_order.h`, `docs/native-shader-gaps.md` S16.44; não cobre a gravação no rasterizador nem no scheduler) e `video_core/native_acquire_fences.cpp` (a decisão pura da política `native_acquire_fences`,
`engines/native_acquire_fences.h`, `docs/speed-round.md` V1.2; não cobre a fiação no `Puller`, no `Scheduler` nem no laço da frente) e `video_core/pipeline_cache_owner.cpp` (a decisão e a linha de log da política `vk_pipeline_cache`, `renderer_vulkan/pipeline_cache_owner.h`, `docs/speed-round.md` V3.1 item 4; não cobre a fiação no `PipelineCache` do Vulkan). A máquina, a folha, o registro, os wrappers grain/merge e o gerenciador são os headers reais.
O único stub é `tools/list-diag-harness/stub/core/device_memory_manager.h` (tamanho de página);
não há cópia do gerenciador ou de seus consumidores. O vínculo de `GPU::InvalidateGPUCache`,
o anúncio de `GPU::Start`, o diagnóstico de `core.cpp` e o relatório de `back_thread_stats.cpp`
ainda dependem da integração Windows.
O oráculo `policy_legacy_l4.h` é a cópia congelada de `e4b5fd4`, só para equivalência.
Precisa de C++20, Catch2 3 e Python 3.

```sh
sh tools/policy-harness/run.sh
sh tools/policy-harness/mutants.sh             # todos, cada caso sozinho
sh tools/policy-harness/mutants.sh ignore-policy
```

`POLICY_OUT` e `POLICY_MUTANTS_OUT` escolhem pastas de saída; `CXX` escolhe o compilador.
`run.sh` apaga os binários antes de compilar `-O2` e ASan+UBSan e roda a bateria pura
em ordem declarada e aleatória (11 e 12) nos dois builds. `scenarios.py` limpa
`EDEN_POLICY`, ambos os aliases e todos os `POLICY_EXPECT_*` antes de cada processo;
os cenários reais e a captura D2 nunca dividem processo. Confere seleção e contagem.

O mutador exige uma alteração aplicada, compilação, seleção de um caso e **falha normal de
`CHECK`/`REQUIRE`**, lida do relatório XML do Catch2 (sinal, exceção, `FAIL`, seleção vazia, relatório
ilegível e falha de ferramenta encerram com código 2 e sem linha de conclusão). Antes de mutar ele roda
os controles de `tools/common/catch2_executor_controls.cpp` (`sh tools/policy-harness/mutants.sh --controls` roda só eles).
Falha de build ou sobrevivência também encerra com erro. O controle
sem mutação também roda cada caso sozinho. Logs individuais e `results.json` ficam
na pasta do mutador, com todos os casos que derrubam cada mutação.

No Windows: configurar com `YUZU_TESTS=ON`, compilar o alvo `tests` e executar
`tests.exe "[policy-pure]"`. Com Python disponível, `python tools/policy-harness/scenarios.py
<caminho/para/tests.exe>` também executa os processos isolados com ambiente literal.
Não rodar `[policy-capture]` junto com outra seleção que já acessou `Session()`.
