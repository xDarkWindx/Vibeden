# Harness do T4.2 e do T4.3 (reordenação de uploads contra o rastreador)

Compila e roda, **fora do emulador**, `src/tests/video_core/upload_reorder.cpp` (o mesmo arquivo Catch2 do CMake do emulador)
contra o header **real** `src/video_core/buffer_cache/upload_reorder_flow.h` e o `usage_tracker.h` real. Desenho e decisões:
`docs/t4-coherence-fix-plan.md` 10.5 e 10.5.13; resultado e limites: 10.6. Desde o T4.3 (M1: toda escrita de upload marca o destino; M2:
barreira de começo do `upload_cmdbuf`), resultado e limites em 11.6.

## Três camadas (também no cabeçalho do arquivo de teste)

| Camada | O que é |
| --- | --- |
| **REAL** | `UsageTracker`; `MarkUsage` com o tick; o reset por `IsFree`; a permissão (`CanReorderUpload`); a escolha do caminho; as sequências de `MappedUploadMemory` e de `InlineMemoryImplementation`; as receitas A → cópia → B, a cópia reordenada com a barreira de começo (`EmitReorderedCopy`), a barreira antes do `End`, a ordem `[upload, principal]`, a marca de cada cópia (`MarkWrittenCopies`) e a classe `UploadBeginGate` |
| **MODELO** | a fila de submissões, as barreiras que as receitas emitem (traduzidas das máscaras do header), `gpu_tick` e `IsFree` movidos por `Complete(n)`, o **worker** (comandos do produtor numa fila `pending`, `worker_sub`, a alocação de command buffer que rearma o gate; com `worker_lag` e `RunWorkerSome` ele roda atrasado ou pela metade), a origem do staging (roteirizada), os conjuntos sujos/modificados pela GPU (`SynchronizeBuffer`, o filtro público de `InlineMemory`) e o detector |
| **SÓ LIDO** | o encaminhamento às APIs Vulkan (`CopyBuffer`: handles nulos, estatísticas, capturas; o `ClaimUploadBegin` do `Scheduler` e a chamada real de `AllocateWorkerCommandBuffer`), `StagingBufferPool::Request`/`GetStreamBuffer`, `SubmitQueue`, `Refresh`, a thread do `Composite` |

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
  que cada `[!shouldfail]`, rodado sozinho, termina com exatamente **uma** asserção falha esperada. Desde o T4.3 nenhum caso
  tem a tag: a lista vazia é o resultado esperado e o `run.sh` o diz; um erro de build, de listagem ou de execução ainda para o script.
- `mutants.sh` faz primeiro o controle do próprio laço (sem mutação, nenhum caso pode falhar sozinho), recusa um `sed` que não
  mudou nada, e imprime os casos que falham um a um. A mutação `TEST` (do modelo) altera a cópia do teste, não o header.
- Os cinco `[!shouldfail]` do T4.2 (H1, H2a, H2b e H3) perderam a tag no M1: o defeito agora é provado pelas **mutações** (`mark-nothing`,
  `remove-upload-begin-barrier`), que o restauram no header e derrubam esses casos. Um defeito conhecido novo volta como `[!shouldfail]`
  com um irmão sem tag que confere a montagem.
- As mutações do `mutants.sh` são de quatro grupos (docs 11.6): emissão e máscara do M2 no header, modelo do worker no arquivo de teste, M1, e as do T4.2.
  Log do T4.3: `docs/history/coder-t43-mutants.md`.
