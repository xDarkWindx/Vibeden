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

It is an analysis tool, not a harness. The CSV's `t_ms = 0` is the session's first present, not the `[FrameStats] ligado`
line (a menu or loading screens sit between them). The tool replays the windows from the CSV by the recorder's own rule
(`frame_stats.h`, `WindowAccumulator`) and requires each closed `[FrameStats] #N` line to match its replayed window:
interval count, duration (to the 1 ms it is printed with) and longest interval. A mismatch is `SELF-CHECK FAILED` and exit
1, and no per-frame figure is printed. The first present's log time is each line's time minus its replayed close time
(median). A line more than 0.25 s from that is also a failure: that is a consistency check between the log clock and the
presents, not a proof of the anchor. It also flags a window whose time per draw drifts one way by more than 5%. It only
reads lines the emulator already logs: a counter the report does not print is not there.

Test of the self-check (synthetic log/CSV pairs, including the counterexample of `docs/perf-ledger.md` 3 item 7):

```sh
python3 -I tools/perf-report/test_perf_report.py
```

Mutations and the effect on published numbers: `docs/perf-ledger.md` 3, items 6 and 8.
