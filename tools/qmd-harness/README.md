# Native QMD scheduler (G3 of T1)

Covers the cases of `src/tests/video_core/native_semaphore.cpp` (tag `[native-gpu]`, 12 cases: semaphore predicates,
channel resume order, QMD third release, QMD history, VPRS gating) over the pure headers `video_core/native_qmd.h`,
`native_semaphore.h` and `native_vprs.h`. The same file is in `tests.exe`; this harness builds it alone.

- `run.sh`: `-O2` and ASan+UBSan, each in declared order and in random order with seeds 11 and 12 (6 runs). A failing
  case is printed and the script exits non-zero after the other runs; nothing is tagged away.
- `mutants.sh [--controls | name...]`: four temporary mutations of `native_qmd.h` through `tools/common/header_mutants.py`;
  each must be killed by an assertion failure, the no-mutation control by none (`mutants.py`).
- Dependencies: a C++20 compiler and Catch2 3 (`apt-get install -y catch2`); `mutants.sh` also needs Python 3.
- Does not cover: the real scheduler in `core` or `video_core` (`gpu.cpp`, the Vulkan backend), threads, or any game; TSan
  is not run (the cases are single-threaded).
- Cases: `docs/test-suite-health.md` T1.4 (closed design) and T1.5 (report).
