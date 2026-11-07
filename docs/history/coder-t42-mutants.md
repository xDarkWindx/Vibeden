# T4.2: resultado das mutações (2026-11-07, `sh tools/upload-reorder-harness/mutants.sh`)

Saída literal do script depois das correções R1–R3 do harness (`t4-coherence-fix-plan.md` 10.8). Cada caso é rodado **sozinho**; `FAIL` é um
caso que falhou. Um `[!shouldfail]` que passou (XPASS) aparece como `FAIL`; o nome dele começa por `H1 the final bytes`, `H2a no pair`,
`H2b no pair` ou `H3 no pair`. O controle do laço (sem mutação, nenhum caso falha) vem primeiro. As 21 mutações compilaram.
Mutação `TEST` altera a cópia do teste (o modelo ou o detector); as outras alteram cópias dos headers reais. As quatro últimas
(`detector-*` e `model-sync-*`, `model-gpu-*`) são as de R1, R2 e R3.

```
== baseline (no mutation): 0 of 65 cases fail alone
== permission-always-true: compiled; cases that fail, each run alone:
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b, the barrier A of another in-order copy between the two closes the gap
   FAIL  H2b protected, in order to in order on the same bytes in the next submission
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (14 of 65 cases fail)
== permission-always-false: compiled; cases that fail, each run alone:
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  10.2-2, an independent region stays eligible (this case does not pass with never reordering)
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  a range that crosses the 4 KiB word of the tracker
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  H1 sibling, a write in order without a mark and a reordered upload in the same submission invert
   FAIL  H1 by occupancy of the stream (frequency unknown) inverts the same way
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b sibling, an in-order write unmarked and a reordered upload of the next submission have no dependency
   FAIL  H2b, one more submission in between closes the gap
   FAIL  H2b, the barrier A of another in-order copy between the two closes the gap
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H3 sibling, one InlineMemory call puts two overlapping transfer writes in the upload buffer
   FAIL  H3 sibling, two calls over the same bytes
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (19 of 65 cases fail)
== permission-ignores-disable: compiled; cases that fail, each run alone:
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  disable_buffer_reorder sends everything in order
   (2 of 65 cases fail)
== track-no-effect: compiled; cases that fail, each run alone:
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  a range that crosses the 4 KiB word of the tracker
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b, the barrier A of another in-order copy between the two closes the gap
   FAIL  H2b protected, in order to in order on the same bytes in the next submission
   FAIL  H2b protected, a reordered upload and the next submission's write
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (14 of 65 cases fail)
== tick-not-refreshed: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  a buffer is born marked (preparation modelled) and eligible only after the first reset
   FAIL  size zero marks nothing but still refreshes the tick, and the permission of an empty copy is separate
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (8 of 65 cases fail)
== reset-without-isfree: compiled; cases that fail, each run alone:
   FAIL  10.2-3, the reset before IsFree keeps the marks, at the limit and after it clears them
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (3 of 65 cases fail)
== reorder-outside-stream: compiled; cases that fail, each run alone:
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  H1 sibling, a write in order without a mark and a reordered upload in the same submission invert
   FAIL  H1 by occupancy of the stream (frequency unknown) inverts the same way
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2b sibling, an in-order write unmarked and a reordered upload of the next submission have no dependency
   FAIL  H2b, one more submission in between closes the gap
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (9 of 65 cases fail)
== remove-barrier-A: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  10.2-3, the boundary of submissions: a use at t, an upload at t+1 without a reset
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a control, a write from a bind renews the tick and the reset waits for it
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b, the barrier A of another in-order copy between the two closes the gap
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (11 of 65 cases fail)
== remove-barrier-B-call: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  recipe, a source that is not the stream buffer goes in order even with permission
   FAIL  10.2-1, an upload over bytes a draw used does not pass ahead of it
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   (5 of 65 cases fail)
== remove-upload-end-barrier: compiled; cases that fail, each run alone:
   FAIL  recipe, the end of a submission is barrier, End of upload, End of main, and the upload runs first
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  disable_buffer_reorder sends everything in order
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a, an intervening submission closes the gap (its end barrier lies between the two)
   FAIL  H2b, one more submission in between closes the gap
   FAIL  H3 sibling, one InlineMemory call puts two overlapping transfer writes in the upload buffer
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (8 of 65 cases fail)
== swap-submit-order: compiled; cases that fail, each run alone:
   FAIL  recipe, the end of a submission is barrier, End of upload, End of main, and the upload runs first
   FAIL  recipe, a reordered upload is ordered before the draw that reads it by the barrier at the end of the upload buffer
   FAIL  H1 sibling, a write in order without a mark and a reordered upload in the same submission invert
   FAIL  H1 the final bytes follow the program order
   FAIL  H1 by occupancy of the stream (frequency unknown) inverts the same way
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2b sibling, an in-order write unmarked and a reordered upload of the next submission have no dependency
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  H3 control, a mark between the two uploads sends the second in order
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (11 of 65 cases fail)
== outside-render-pass-on-reordered: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch has no barrier and no render-pass request
   (1 of 65 cases fail)
== barrier-ignored-in-order: compiled; cases that fail, each run alone:
   FAIL  recipe, barrier = false records the copy alone, still outside the render pass
   (1 of 65 cases fail)
== model-B-dst-includes-transfer: compiled; cases that fail, each run alone:
   FAIL  recipe, the in-order copy is A, copy, B and asks for a context outside the render pass
   FAIL  detector: a transfer write followed by a barrier whose destination excludes TRANSFER leaves the next transfer write unordered
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H2a no pair of accesses without a dependency
   FAIL  H2b sibling, an in-order write unmarked and a reordered upload of the next submission have no dependency
   FAIL  H2b no pair of transfer writes without a dependency
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 65 cases fail)
== mapped-offset-not-applied: compiled; cases that fail, each run alone:
   FAIL  the staging offset of a mapped upload is applied to every copy
   (1 of 65 cases fail)
== inline-diagnostic-last: compiled; cases that fail, each run alone:
   FAIL  the order of the calls of InlineMemory is the diagnostic first, then the subtraction, then the synchronization
   (1 of 65 cases fail)
== model-barrier-between-reordered-copies: compiled; cases that fail, each run alone:
   FAIL  recipe, the reordered branch has no barrier and no render-pass request
   FAIL  H2a sibling, the reset clears the marks with the write still pending and U2 goes to the upload buffer of the next submission
   FAIL  H3 sibling, one InlineMemory call puts two overlapping transfer writes in the upload buffer
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, one call
   FAIL  H3 sibling, two calls over the same bytes
   FAIL  H3 no pair of overlapping transfer writes in the upload buffer, two calls
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (7 of 65 cases fail)
== detector-memory-scope-widened: compiled; cases that fail, each run alone:
   FAIL  detector R1: a write at the vertex stage is not made available by a barrier whose source is only the fragment stage
   FAIL  detector R1: a barrier whose destination is only the vertex stage does not make the write visible to a fragment read
   FAIL  detector R1: the access and the range are checked at BOTH ends of the memory dependency
   (3 of 65 cases fail)
== detector-single-barrier-range: compiled; cases that fail, each run alone:
   FAIL  detector R2: two buffer barriers that cover the two halves of a 64-byte hazard between them synchronize it
   FAIL  detector R2: a gap of one byte between the barriers leaves a hazard without memory dependency
   FAIL  detector R2: only the bytes the two accesses share must be covered
   (3 of 65 cases fail)
== model-sync-clipped-to-request: compiled; cases that fail, each run alone:
   FAIL  the staging limit is on the TOTAL of the copies, not on each
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  H3 sibling, one InlineMemory call puts two overlapping transfer writes in the upload buffer
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (4 of 65 cases fail)
== model-gpu-not-subtracted: compiled; cases that fail, each run alone:
   FAIL  the CPU dirtiness is per 4 KiB page and the GPU ranges are subtracted afterwards (SynchronizeBuffer)
   FAIL  H1 sibling, a write in order without a mark and a reordered upload in the same submission invert
   FAIL  H1 control, a bind marks right after its synchronization and the next upload is blocked
   FAIL  H2b sibling, an in-order write unmarked and a reordered upload of the next submission have no dependency
   FAIL  H2b, one more submission in between closes the gap
   FAIL  H2b, the barrier A of another in-order copy between the two closes the gap
   FAIL  H3 sibling, one InlineMemory call puts two overlapping transfer writes in the upload buffer
   FAIL  random by families against the enumerated pairs and the program-order oracle
   (8 of 65 cases fail)
```
