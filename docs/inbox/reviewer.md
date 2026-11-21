# Pedido em aberto ao revisor

Delta final fechando **`BC2-B2` e `BC2-B5`** de `PD2-WFI` em `docs/draw-path-plan.md` 32.78 (sobre `b488739`; `RT-M1` e `BC2-B3` já fechados):
- `BC2-B2`: em vez de tentar `MarkRegionAsCpuModified` e retomar pelo legado, qualquer exceção após o ponto sem retorno (abertura de `DrawCommandsScope`) encerra explicitamente o caminho — `SCOPE_EXIT` dá `DetachDrawCommands` sem replay em `E` sob a trava, levanta o mesmo `wfi_fatal_halt` terminal (impedindo `R` e Frente de avançar), descarta o slot não postado, libera trava/`PrepareScope` e **relança (`throw;`)** a exceção sem retomar o stream (igual ao `WaitForIdle` legado, que também propaga exceção de alocação).
- `BC2-B5`: `front_drain_hook` (`WaitForRenderAtDrain()`, chamado em `GpuSplit::Drain`, `WaitUntil` e `WaitListCutSlow`) checa `wfi_fatal_halt.load(acquire)` logo após `WaitForAllPosted()` e lança `std::runtime_error` **antes** de `GpuSplit::Drain` retornar ou chamar `EnterFrontDrain()`, impedindo a Frente (mesmo com `E` ociosa) de ler semáforo com valor antigo, sem deadlock. Teste injetando miss com `E` ociosa + Frente esperando o dreno, além de `R` e `DrawIndirect`.







