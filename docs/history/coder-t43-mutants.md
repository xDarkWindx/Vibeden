# T4.3: resultado das mutações (2026-11-07, `sh tools/upload-reorder-harness/mutants.sh`)

Saída literal do script sobre o `dev` com M1 (`0122967`, testes `6c4d75a`) e M2 (`33ccbda`, testes `00aee78`), 87 casos. Cada caso é rodado **sozinho**; `FAIL` é um caso que falhou (o prefixo `upload reorder: ` foi tirado dos nomes). O controle do laço
(sem mutação, nenhum caso falha) vem primeiro. As 39 mutações compilaram e todas derrubaram pelo menos um caso; falha de compilação não conta.
Mutação `FLOW` altera a cópia do header real (`upload_reorder_flow.h`); `TEST` altera a cópia do arquivo de teste (modelo do worker ou detector).

Grupos:

- **Emissão (M2, no header):** `remove-upload-begin-barrier`, `begin-barrier-on-every-reordered-copy`, `begin-barrier-after-copy`, `gate-not-rearmed-in-gate`.
- **Máscara (M2, no header):** `begin-barrier-weak-source-access`, `begin-barrier-destination-read-only`, `begin-barrier-source-stage-compute`,
  `begin-barrier-destination-stage-compute`.
- **Modelo (M2, a parte LIDA do `Scheduler`, reproduzida no mundo do teste):** `model-gate-rearmed-by-the-producer`, `model-gate-rearmed-every-chunk`,
  `model-gate-not-rearmed-on-allocation`, `model-begin-barrier-eager-on-allocation`. Provam que os casos distinguem esses pontos de rearme; **não** provam que o
  `vk_scheduler.cpp` real rearma onde o modelo rearma (isso é leitura e build).
- **M1:** `mark-nothing`, `mark-before-permission`, `mark-first-copy-only`, `mark-src-offset`, `mark-only-in-order`, `mark-only-reordered` (os dois últimos por
  permissão, não por caminho: a escrita de H1 tem permissão verdadeira e vai em ordem por causa da origem, então `mark-only-reordered` não a derruba).
- **As 21 do T4.2** (permissão, rastreador, ordem, A, B, fim, modelo da sincronização, detector): continuam.

Pontos que a revisão (11.5.11) pediu para registrar:

- `model-B-dst-includes-transfer` derruba só 2 casos (o traço literal de A/cópia/B e o autoteste do detector de B) e **não** derruba H2c: a barreira de começo já o protege.
- `remove-upload-begin-barrier` não derruba os autotestes do detector da descrição (eles só instanciam a barreira), nem o controle `H2c control` (a barreira A de outra cópia
  fecha a lacuna), nem `H2c, two submissions later`. Derruba os dois H2c, o aleatório, o traço da receita e o ciclo do gate.
- `mark-nothing` derruba H2c também, mas por uma **pré-condição** do construtor (a marca de W1 do M1 tem de existir antes do reset), não pela asserção de ordem.
- `model-gate-rearmed-by-the-producer` sobreviveu na primeira versão do harness (0 casos); o caso "o produtor fecha a submissão com o worker no meio do command buffer" o
  derruba agora (1 caso).

```
== baseline (no mutation): 0 of 87 cases fail alone
== permission-always-true: compiled; cases that fail, each run alone:
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2b protected, in order to in order on the same bytes in the next submission
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (27 of 87 cases fail)
== permission-always-false: compiled; cases that fail, each run alone:
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  10.2-2, an independent region stays eligible (this case does not pass with never reordering)
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  a range that crosses the 4 KiB word of the tracker
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H2c, two submissions later the end barrier of the intervening one closes the gap with or without the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (27 of 87 cases fail)
== permission-ignores-disable: compiled; cases that fail, each run alone:
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  disable_buffer_reorder sends everything in order
   (2 of 87 cases fail)
== track-no-effect: compiled; cases that fail, each run alone:
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  a range that crosses the 4 KiB word of the tracker
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2b protected, in order to in order on the same bytes in the next submission
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (31 of 87 cases fail)
== tick-not-refreshed: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (13 of 87 cases fail)
== reset-without-isfree: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 87 cases fail)
== reorder-outside-stream: compiled; cases that fail, each run alone:
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (15 of 87 cases fail)
== remove-barrier-A: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (15 of 87 cases fail)
== remove-barrier-B-call: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (10 of 87 cases fail)
== remove-upload-end-barrier: compiled; cases that fail, each run alone:
   FAIL  recipe, the end of a submission is barrier, End of upload, End of main, and the upload runs first
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   (13 of 87 cases fail)
== swap-submit-order: compiled; cases that fail, each run alone:
   FAIL  recipe, the end of a submission is barrier, End of upload, End of main, and the upload runs first
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 87 cases fail)
== outside-render-pass-on-reordered: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it
   FAIL  begin barrier, chunks and dispatches without a submission do not rearm it
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   (4 of 87 cases fail)
== barrier-ignored-in-order: compiled; cases that fail, each run alone:
   FAIL  recipe, barrier = false records the copy alone, still outside the render pass
   (1 of 87 cases fail)
== model-B-dst-includes-transfer: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  detector: a transfer write followed by a barrier whose destination excludes TRANSFER leaves the next transfer write unordered
   (2 of 87 cases fail)
== mapped-offset-not-applied: compiled; cases that fail, each run alone:
   FAIL  the staging offset of a mapped upload is applied to every copy
   (1 of 87 cases fail)
== inline-diagnostic-last: compiled; cases that fail, each run alone:
   FAIL  the order of the calls of InlineMemory is the diagnostic first, then the subtraction, then the synchronization
   (1 of 87 cases fail)
== mark-nothing: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (22 of 87 cases fail)
== mark-before-permission: compiled; cases that fail, each run alone:
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  10.2-2, an independent region stays eligible (this case does not pass with never reordering)
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  a range that crosses the 4 KiB word of the tracker
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H2c, two submissions later the end barrier of the intervening one closes the gap with or without the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (26 of 87 cases fail)
== mark-first-copy-only: compiled; cases that fail, each run alone:
   FAIL  M1, every copy of a batch marks its own destination
   (1 of 87 cases fail)
== mark-src-offset: compiled; cases that fail, each run alone:
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (9 of 87 cases fail)
== mark-only-in-order: compiled; cases that fail, each run alone:
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (17 of 87 cases fail)
== mark-only-reordered: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  M1, InlineMemory marks the payload on the reordered branch and on the in-order ones
   FAIL  M1, the reset waits for the pending write and the next upload goes in order (H2a, minimal)
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 87 cases fail)
== remove-upload-begin-barrier: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it
   FAIL  begin barrier, chunks and dispatches without a submission do not rearm it
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (13 of 87 cases fail)
== begin-barrier-on-every-reordered-copy: compiled; cases that fail, each run alone:
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  begin barrier, the gate claims once and is rearmed only by Rearm
   FAIL  begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it
   FAIL  begin barrier, chunks and dispatches without a submission do not rearm it
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   (7 of 87 cases fail)
== begin-barrier-after-copy: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  10.2-2, an independent region stays eligible (this case does not pass with never reordering)
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it
   FAIL  begin barrier, chunks and dispatches without a submission do not rearm it
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (13 of 87 cases fail)
== gate-not-rearmed-in-gate: compiled; cases that fail, each run alone:
   FAIL  begin barrier, the gate claims once and is rearmed only by Rearm
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (5 of 87 cases fail)
== begin-barrier-weak-source-access: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  begin barrier, the descriptor has the masks of the design with Vulkan's numeric values
   FAIL  detector: the begin barrier orders a TRANSFER write of the previous submission before the first transfer of the next upload buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (6 of 87 cases fail)
== begin-barrier-destination-read-only: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  begin barrier, the descriptor has the masks of the design with Vulkan's numeric values
   FAIL  detector: the begin barrier orders a TRANSFER write of the previous submission before the first transfer of the next upload buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (6 of 87 cases fail)
== begin-barrier-source-stage-compute: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  begin barrier, the descriptor has the masks of the design with Vulkan's numeric values
   FAIL  detector: the begin barrier orders a TRANSFER write of the previous submission before the first transfer of the next upload buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (6 of 87 cases fail)
== begin-barrier-destination-stage-compute: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  begin barrier, the descriptor has the masks of the design with Vulkan's numeric values
   FAIL  detector: the begin barrier orders a TRANSFER write of the previous submission before the first transfer of the next upload buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (6 of 87 cases fail)
== model-gate-rearmed-by-the-producer: compiled; cases that fail, each run alone:
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   (1 of 87 cases fail)
== model-gate-rearmed-every-chunk: compiled; cases that fail, each run alone:
   FAIL  begin barrier, chunks and dispatches without a submission do not rearm it
   (1 of 87 cases fail)
== model-gate-not-rearmed-on-allocation: compiled; cases that fail, each run alone:
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (4 of 87 cases fail)
== model-begin-barrier-eager-on-allocation: compiled; cases that fail, each run alone:
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-2, an independent region stays eligible (this case does not pass with never reordering)
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  begin barrier, a new command buffer after a submission carries it again, one per command buffer
   FAIL  begin barrier, a submission without a reordered upload records none, neither the in-order one nor the empty one
   FAIL  begin barrier, the producer closes the submission while the worker is in the middle of its command buffer: no second barrier
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 by occupancy of the stream (frequency unknown) keeps the program order too
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the write's mark carries its tick, the reset waits for the pending write and U2 goes in order
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H2b protected, in order to in order on the same bytes in the next submission
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H2c no pair of transfer writes without a dependency
   FAIL  H2c, two submissions later the end barrier of the intervening one closes the gap with or without the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (31 of 87 cases fail)
== model-barrier-between-reordered-copies: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch is the begin barrier then the copy, with no A, no B and no render-pass request
   FAIL  M1, regions of other blocks in the same submission are both reordered (the mark of one does not block the other)
   FAIL  begin barrier, the first reordered copy of a command buffer is begin then copy and the rest do not repeat it
   FAIL  begin barrier, a producer that records ahead of a lagging worker still gets one barrier in each right command buffer
   FAIL  H2c, a completed in-order write, the legitimate reset and a reordered upload in the next submission are ordered by the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 sibling, two calls over the same bytes: the second goes in order
   (7 of 87 cases fail)
== detector-memory-scope-widened: compiled; cases that fail, each run alone:
   FAIL  detector R1: a write at the vertex stage is not made available by a barrier whose source is only the fragment stage
   FAIL  detector R1: a barrier whose destination is only the vertex stage does not make the write visible to a fragment read
   FAIL  detector R1: the access and the range are checked at BOTH ends of the memory dependency
   (3 of 87 cases fail)
== detector-single-barrier-range: compiled; cases that fail, each run alone:
   FAIL  detector R2: two buffer barriers that cover the two halves of a 64-byte hazard between them synchronize it
   FAIL  detector R2: a gap of one byte between the barriers leaves a hazard without memory dependency
   FAIL  detector R2: only the bytes the two accesses share must be covered
   (3 of 87 cases fail)
== model-sync-clipped-to-request: compiled; cases that fail, each run alone:
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  M1, a mapped upload marks the destination of each copy, not the staging offsets, after the permission and the record
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 87 cases fail)
== model-gpu-not-subtracted: compiled; cases that fail, each run alone:
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  M1, every copy of a batch marks its own destination
   FAIL  H1 sibling, the write in order marks its bytes and the upload of the same submission follows it in order
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2b sibling, an in-order write marks its bytes, so the upload of the next submission goes in order after it
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H2b, one more submission in between keeps the mark and the order
   FAIL  H2c control, the barrier A of another in-order copy between the two closes the gap without the begin barrier
   FAIL  H3 sibling, one InlineMemory call: the synchronization's copies mark R and the payload goes in order
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (12 of 87 cases fail)
```
