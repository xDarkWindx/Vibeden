# clear-cover-harness

The two pure decisions of `docs/gpu-contract-inventory.md` 7.10 (7.10.8, D4; 7.10.11, step 1), against the real
`src/video_core/texture_cache/clear_cover.h`: "the clear covers the image" (`Evaluate`) and "the range lies inside"
(`RangeInside`). The cases are `src/tests/video_core/clear_cover.cpp`, the file the emulator's test target also builds.

```
sh tools/clear-cover-harness/run.sh       # -O2 and ASan+UBSan; declared order and random order, seeds 11 and 12
sh tools/clear-cover-harness/mutants.sh   # every mutation killed by an assertion; control without mutation: 0
```

Needs Catch2 3 and Python 3 (the mutations run on `tools/common/header_mutants.py`).

**Not covered:** who fills the structures (the two rasterizers and `TextureCache::ClearCoverArea`), the call of
`TransitionImageLayout` in `JoinImages`, the order with the rescale, the counters. The texture cache has no harness;
that part is read in the review of the diff and seen in the `View resolution (P8)` line on Windows.
