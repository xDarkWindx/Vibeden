# perf-report

`perf_report.py` reads a log of `EDEN_BACK_THREAD_STATS=1` (plain or `.gz`) and the frame CSV next to it and prints, for
the window of `AGENTS.md` 7, the figures `docs/perf-ledger.md` uses: FPS and frame time from the CSV, draws per frame,
the back thread's time per frame and per draw, and what the other threads were waiting for, per frame.

```sh
python3 -I tools/perf-report/perf_report.py docs/logs/<round>/<run>.txt.gz [more runs]
python3 -I tools/perf-report/perf_report.py <run>.txt.gz --from 124 --to 148   # a scene below 40 thousand draws/s
```

After the window it prints the options of the run, read from the configuration the emulator logs when a game starts: a
fixed list that decides which path is measured (`WATCHED` in the script: video memory mode, ASTC recompression and
decoding, forced clock, asynchronous shaders, resolution), each marked `*` when it is not at its default, and every other
option changed from its default. Two runs are comparable only when these lines match.

`--summary` first prints, for any log (any game, with or without the statistics): the options, counts of the lines that
mean trouble (alarms of the contained-image discard, failed draws, refused programs, panics) and the FPS of each FrameStats
window (its size, from the log's `ligado` line). `vibeden.ps1 run` calls it when the emulator closes, so the user sees at once whether the run is worth sending.

It is an analysis tool, not a harness: it has no test of its own. The CSV's `t_ms = 0` is the session's first present,
not the `[FrameStats] ligado` line (a menu or loading screens sit between them); the tool places it from the closed
`[FrameStats] #N` lines (each printed by the present that closes its window: line time minus the durations so far, median
over the windows) and prints where it put it. Two self-checks exit 1: (a) for each closed window inside the analysed
span, the CSV rows in it and its longest interval match the line (the CSV belongs to the run); (b) each such line sits
within 0.25 s of the anchor plus the durations (the anchor is right). Mutations and effect on the published numbers:
`docs/perf-ledger.md` 3, item 6. It also flags a window whose time per draw drifts one way by more than 5%. It only reads
lines the emulator already logs: a counter the report does not print is not there.
