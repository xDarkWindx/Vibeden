# Harness do T4.2 (reordenação de uploads contra o rastreador)

Compila e roda, **fora do emulador**, `src/tests/video_core/upload_reorder.cpp` (o mesmo arquivo Catch2 do CMake do emulador)
contra o header **real** `src/video_core/buffer_cache/upload_reorder_flow.h` e o `usage_tracker.h` real. Desenho e decisões:
`docs/t4-coherence-fix-plan.md` 10.5 e 10.5.13; resultado e limites: 10.6.

## Três camadas (também no cabeçalho do arquivo de teste)

| Camada | O que é |
| --- | --- |
| **REAL** | `UsageTracker`; `MarkUsage` com o tick; o reset por `IsFree`; a permissão (`CanReorderUpload`); a escolha do caminho; as sequências de `MappedUploadMemory` e de `InlineMemoryImplementation`; as receitas A → cópia → B, o ramo reordenado sem barreiras, a barreira antes do `End` e a ordem `[upload, principal]` |
| **MODELO** | a fila de submissões, as barreiras que as receitas emitem (traduzidas das máscaras do header), `gpu_tick` e `IsFree` movidos por `Complete(n)`, a origem do staging (roteirizada), os conjuntos sujos/modificados pela GPU (`SynchronizeBuffer`, o filtro público de `InlineMemory`) e o detector |
| **SÓ LIDO** | o encaminhamento às APIs Vulkan (`CopyBuffer`: handles nulos, estatísticas, capturas), `StagingBufferPool::Request`/`GetStreamBuffer`, `SubmitQueue`, `Refresh`, a thread do `Composite` |

Uma thread só. Os rótulos D/W/G do roteiro de H2a são rótulos, não concorrência.

## Como rodar

Precisa de Catch2 3 (`libcatch2-dev`).

```sh
sh tools/upload-reorder-harness/run.sh          # -O2 e ASan+UBSan; ordem declarada e aleatória (sementes 11 e 12)
sh tools/upload-reorder-harness/run.sh 1000     # mais iterações do caso aleatório (padrão 300)
sh tools/upload-reorder-harness/mutants.sh      # as mutações de 10.5.9 sobre cópias dos headers; cada caso rodado sozinho
sh tools/upload-reorder-harness/mutants.sh remove-barrier-A swap-submit-order
```

- `run.sh` confere também que o teste só menciona `ResetUsageTracking` onde o define (nenhum caso zera o rastreador à mão) e
  que cada `[!shouldfail]`, rodado sozinho, termina com exatamente **uma** asserção falha esperada.
- `mutants.sh` faz primeiro o controle do próprio laço (sem mutação, nenhum caso pode falhar sozinho), recusa um `sed` que não
  mudou nada, e imprime os casos que falham um a um. A mutação `TEST` (do modelo) altera a cópia do teste, não o header.
- Os casos `[!shouldfail]` documentam H1, H2a, H2b e H3; não os apague. Cada um tem um irmão sem tag que confere a montagem.
