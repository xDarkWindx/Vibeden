# clear-cover-harness

The pure headers of `docs/gpu-contract-inventory.md` 7.10, each against its real file:

- `src/video_core/texture_cache/clear_cover.h` (7.10.8, D4; 7.10.11, step 1): "the clear covers the image" (`Evaluate`)
  and "the range lies inside" (`RangeInside`). Cases: `src/tests/video_core/clear_cover.cpp`.
- `src/video_core/texture_cache/discarded_ranges.h` (7.10.16; 7.10.18, step 2): the set of guest ranges where images
  were discarded (`Set`: merge, split by an unmap keeping the layout origins, mixed shapes, refusal at the limit, query
  by range), the cover question of an alarm (`LosesOldBytes`) and the query of the published copy (`TouchesSorted`).
  Cases: `src/tests/video_core/discarded_ranges.cpp`.
- `src/video_core/texture_cache/superseded_target.h` (7.10.37): whether the sweep deletes a superseded render target
  (`Decide`: conditions 1 to 6 and their order; `Coverer`; the alive gauge, `Superseded`). Cases:
  `src/tests/video_core/superseded_target.cpp`.
- `src/video_core/texture_cache/collector_budget.h` (7.10.37): the budget of a collector pass (deletions spent only by
  a deletion, a cap on the images looked at) and the bytes of the sentenced images it keeps out of the driver usage
  (`SentencedBytes`). Cases: `src/tests/video_core/collector_budget.cpp`.
- `src/video_core/texture_cache/video_memory_census.h` (7.10.38, VM-0): the class (costly load, needs download, bad
  overlap, other) and the age bucket of a live image, and the census sums. Cases: `src/tests/video_core/video_memory_census.cpp`;
  it does not cover the walk over the slots (`TextureCache::MaybeRunVideoMemoryCensus`) nor the report line.

The case files are the ones the emulator's test target builds.

```
sh tools/clear-cover-harness/run.sh       # -O2 and ASan+UBSan; declared order and random order, seeds 11 and 12
sh tools/clear-cover-harness/mutants.sh   # every mutation killed by an assertion; control without mutation: 0
```

Needs Catch2 3 and Python 3 (the mutations run on `tools/common/header_mutants.py`).

**Not covered:** who fills the structures (the two rasterizers, `TextureCache::ClearCoverArea`, `DiscardShape`), the
call of `TransitionImageLayout` and the discard in `JoinImages`, the order with the rescale, the publication of the
ranges and the readers that query them, the counters. The texture cache has no harness; that part is read in the review
of the diff and seen in the log and in the `View resolution (P8)` line on Windows.
