# perf-report

`perf_report.py` reads a log of `EDEN_BACK_THREAD_STATS=1` (plain or `.gz`) and the frame CSV next to it and prints, for
the window of `AGENTS.md` 7, the figures `docs/perf-ledger.md` uses: FPS and frame time from the CSV, draws per frame,
the back thread's time per frame and per draw, and what the other threads were waiting for, per frame.

```sh
python3 -I tools/perf-report/perf_report.py docs/logs/<round>/<run>.txt.gz [more runs]
python3 -I tools/perf-report/perf_report.py <run>.txt.gz --from 124 --to 148   # a scene below 40 thousand draws/s
```

It is an analysis tool, not a harness: it has no test of its own. Its self-check compares the FPS it computes from the
CSV with the `[FrameStats]` lines of the log and exits 1 when they differ by more than 3%; it also flags a window whose
time per draw drifts one way by more than 5%. It only reads lines the emulator already logs: a counter the report does
not print is not there. Checked against the rounds of 2026-11-10 (`docs/perf-ledger.md` 3).
