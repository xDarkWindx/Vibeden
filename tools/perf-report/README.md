# perf-report

`perf_report.py` reads a log of `EDEN_BACK_THREAD_STATS=1` (plain or `.gz`) and the frame CSV next to it and prints, for
the window of `AGENTS.md` 7, the figures `docs/perf-ledger.md` uses: FPS and frame time from the CSV, draws per frame,
(lent on E plus posted to the render thread, both from the log, so scenes compare with `render_thread=on`; a log without
the `Render thread` posting part says `posted: not in this log` and keeps the lent count),
the back thread's time per frame and per draw, and what the other threads were waiting for, per frame.

**Levels of the report** (`docs/back-thread-split-plan.md` 3.29). Since the levels, every report opens with
`Statistics report #N: window S s; level L; groups G`, and the block of a report runs from its header to the next one.
A log without that header (every build before the levels, all of `docs/logs` today) is read as before: 32 lines from the
`Back thread:` line, with the same numbers. A figure that is absent below the level full prints `not in this log (level L, groups G)` instead
of being dropped; at level `basic` that is `PrepareCounter`, whose line (`Sample segments`) is in `medium`. The script
reads the level from the log; since 3.38 (the level decides what is measured) the few figures of the run table carry the
level of the line that prints them, and an absent one below it adds `; ask for level medium` (the draw spans, the cache
locks and `PrepareCounter`). The split front's drain waits ("front waiting on the back") are on the basic `Split
handoffs:` line since 3.39 (on `Cache locks:` before; the same pattern reads both). The basic `Threads:` line (the thread
budget of `docs/measurement.md` 2.1) gives, over the window, each group's busiest thread: work and spin in % of a
second, and ms of work per frame with the CSV.

```sh
python3 -I tools/perf-report/perf_report.py docs/logs/<round>/<run>.txt.gz [more runs]
python3 -I tools/perf-report/perf_report.py <run>.txt.gz --from 124 --to 148   # a scene below 40 thousand draws/s
```

**The window** (since 2026-11-17): the last five 4 s reports of the scene's last unbroken run above `--threshold`
draws/s, without the very last one (it can hold the menu or the close). The start of the scene measured the settling
after the save loads (shaders, caches), not the scene. A window whose first and last report differ by more than 5% in
back time per draw prints `WARNING: the window is still settling`. `--early` is the rule of before (the five reports
right after the scene start), kept to reproduce figures already written in the docs.
With `--from/--to` the frame figures (mean, median, p95) and the tail use that same interval, and the `window` line says so
(the time per draw still comes from the reports whose end falls inside it).
Since 2026-11-29 the draws/s of the threshold and the back time per draw count every draw the back prepares: the lent ones
(`Back thread:`) plus the ones posted to the render thread (`Render thread:` ... `draws posted`). With `render_thread=on`
the lent ones alone are a few hundred a second: the scene was never found without `--from`/`--to`, and the time per
draw read ~100 times too high.
The figure is printed as `back busy per draw` (it was `us per draw`): it is the back's busy time over those draws, so it
includes compute, clears, macros, uploads and the waits inside the batch; it is not the cost of a draw alone. `other busy`
is what is left of the busy time after the parts the log line names; with `render_thread=on` it can include preparing
posted draws.

After the window it prints the options of the run, read from the configuration the emulator logs when a game starts: a
fixed list that decides which path is measured (`WATCHED` in the script: video memory mode, ASTC recompression and
decoding, forced clock, asynchronous shaders, resolution), each marked `*` when it is not at its default, and every other
option changed from its default. Two runs are comparable only when these lines match.

`--summary` first prints, for any log (any game, with or without the statistics): the options, counts of the lines that
mean trouble (alarms of the contained-image discard, failed draws, refused programs, panics), the level of the statistics
(`statistics level:`, from the report headers or the `Statistics on:` line of the start of the game; "not in the log"
for a build before the levels) and the FPS of each FrameStats window (its size, from the log's `ligado` line). `vibeden.ps1 run` calls it when the emulator closes, so the user sees at once whether the run is worth sending.

## Health signs (`--summary`)

After the `signs:` line, one `health <group>:` line for shaders, storage and textures and one for the policies. A sign is
shown only when it is not zero, and a clean group says `none`. The signs are the `HEALTH` table in the script (a `Sign` is
group, label, regex with one capture, kind, `stats`, optional `total`): adding one is one entry, with the text copied from
the source that prints it (`shader_cache.cpp`, `back_thread_stats.cpp`, `texture_cache.h`, `shader_environment.cpp`,
`pipeline_helper.h`). Kinds: `count` (lines that match; `total` reads the emulator's own running count on the line,
which matters for warnings that the log budget thins to the first 8 and then the powers of two), `last` (final value of
a "so far" counter), `sum` (over the logged lines, a lower bound when the lines are budgeted), `max` and `range` (a
per-second value over the reports; `range` is over the reports where it is not zero, with how many), `distinct`
(captures, with the values when there are 8 or fewer).

Absent is not zero: a sign that lives in a per-second report (`stats`) says `not in this log: ...` when the log has
reports but this build never printed that field (the 7.9.50 fields and the
`slot unmapped` reason of `null so far`, inventory 7.9.59, in older logs), or `not in this log (level L, groups G): ...` when the report headers say a level below `full` (it names the level and the groups, not the cause), and a log with no `Back thread:` report says `statistics off` for those instead of printing zeros. The warnings
(untracked global accesses, `Software HMMA requires`, `Lane operation in a ... program`, `Storage buffer limit`, the
form-bit warnings, `... is past the pool`, `Buffer-backed texture entry`) are counted with or without the statistics.
Policies: the last `[Policy] effective` line, every entry whose origin is not `default`, and then the effective value of
every entry (`health policies effective values:`), so two builds that changed a default (`macro_query_reads=stale` against
`=exact`) differ in the summary even when every origin is `default`.

## Log volume (`--summary`)

After the health lines, `log volume:` says how many lines and KiB the log has since the last game booted. The default
log does not grow with the time played (the user's rule, 2026-12-09), so with the statistics off a
`log volume WARNING:` line names the sites (source file and function) that keep printing through the session, with
their line counts and their share of the log: a site with lines in 3 or more distinct seconds of the second half of
the session. A line under `Common::LogBudget` doubles its gap and lands there once or twice; the bursts of the start
(the options, one line per shader) are not in that half, and the block of the end is a single second. Not judged: a
log with the statistics on (the report is periodic by design) and a session under 60 s. A line the user turned on
by a setting (`VOLUME_CHOSEN`: the performance overlay's thread budget every 10 s) is said and not warned of. A named site is a periodic
counter that belongs behind the statistics (`BackStats::Enabled()`), or a repeating event that belongs under a log
budget. Measured on the logs that started this (2026-12-09): a 22.5 min default run of Bananza at `01f4803`, 9 sites,
2,191 of 3,251 lines (67%).

## Shaders (`--summary`, docs/speed-round.md V4.3)

After the health lines, four `shaders` lines (`shader_lines` in the script):

- `shaders:` cold or warm. Cold when the log has `[Shaders] pipeline cache deleted: version R read, E expected` (with the
  versions), or, in older logs, `Deleting old pipeline cache` or `Invalid pipeline cache file`, or a load of 0 records;
  warm with the records read (`[Shaders] load:`, or `Pipeline cache read N entries` in older logs).
- `shaders load:` the `[Shaders] load:` line (records, pipelines built and failed, skipped by reason, seconds, threads).
- `shaders builds:` the `Shader builds:` lines of the played stretch (the stretch of the tail, below; the whole log when
  it cannot be established), summed per event (count, ms, the longest), and the session's `[Shaders] slow` line counts.
  Each line is placed at the time of the `Back thread:` report printed just before it, which it closes.
- `shaders attribution:` of the frames above 100 ms in the stretch, how many overlap a `[Shaders] slow:` event, by
  kind, and how many have none. An event covers `[t - its ms, t]` (`t`: the log time of its line, printed at its end); a
  frame covers `[t - its interval, t]` on the log's time base, the CSV placed by the identity check (the CSV's `t_ms`
  counts from the session's first present, not from the `[FrameStats] ligado` line). Only events above 50 ms have a line,
  so "without explanation" includes frames made of several shorter builds.

A log of a build before V4.3 says `not in this log` for the load, the builds and the attribution (never zero), and still
says cold or warm from the older lines. Cases: the `Shaders` class of `test_perf_report.py`.

## Tail of the played stretch

Every run ends with `AGENTS.md` 7, metric 0, from the frame CSV: frames above 40, 50 and 100 ms per minute (count in
parentheses; strictly above, per minute of the stretch's own frame time) and the `1% low` (the recorder's rule,
`frame_stats.h`: `k = max(1, ceil(n/100))`, `1e6 * k / sum of the k longest intervals`), with the frames that entered and a
warning under 1,000. With `--from S --to S` the stretch is that interval of the log. Without them it is found from the
`Back thread:` reports, and **what was taken is printed with the figures**:

- The draws/s of a report are the lent ones plus the posted ones, as in the window; with no report above `--threshold`
  there is no scene and the tail (and the shader summary) say `no scene found` instead of taking a stretch of a menu.
- A report is a *scene report* when its draws/s reach 25% of the run's 75th percentile. Loading and menus draw 10 to 700
  draws/s where the scene draws tens of thousands.
- The stretch is the longest run of consecutive scene reports, from 4 s before its first report (a report covers the 4 s
  before it) to its last. **One** low report between two scene reports is bridged and stays in the tail (a 4 s stall in
  play is what the tail counts, and 4 s cannot tell it from a loading screen; the line says how many were bridged); two
  in a row, a hole of more than 10 s between reports, or a low report at an edge ends or is left out of the run.
- Printed: the seconds of the log, the rule's numbers, the frames outside the stretch (before and after), the other
  stretches of the log that were not measured, and a WARNING when another is at least half as long (the choice is then
  ambiguous: give `--from/--to`).
- Nothing is printed for the tail, and the line says why, when there are fewer than 5 reports (statistics off), no run of
  3 reports, no frame CSV, or the CSV fails the identity check of the window analysis (another run's CSV).

Limits, stated: this is a rule on 4 s reports, not on frames; it does not know the game. It includes a slow, stuttering
start (the Ocarina log below counts 117 to 350 s, shader cache being rebuilt, not the steady 173 to 222 s the planner
picked by hand); read the printed stretch before using the numbers, and give `--from/--to` for a deliberate scene.

It is an analysis tool, not a harness. The CSV's `t_ms = 0` is the session's first present, not the `[FrameStats] ligado`
line (a menu or loading screens sit between them). The tool replays the windows from the CSV by the recorder's own rule
(`frame_stats.h`, `WindowAccumulator`) and requires each closed `[FrameStats] #N` line to match its replayed window:
interval count, duration (to the 1 ms it is printed with) and longest interval. A mismatch is `SELF-CHECK FAILED` and exit
1 (with `--summary` too), and no per-frame figure is printed. The first present's log time is each line's time minus its replayed close time
(median). A line more than 0.25 s from that is also a failure: that is a consistency check between the log clock and the
presents, not a proof of the anchor. It also flags a window whose time per draw drifts one way by more than 5%. It only
reads lines the emulator already logs: a counter the report does not print is not there.

Test of the self-check (synthetic log/CSV pairs, including the counterexample of `docs/perf-ledger.md` 3 item 7):

```sh
python3 -I tools/perf-report/test_perf_report.py
```

Mutations and the effect on published numbers: `docs/perf-ledger.md` 3, items 6 and 8.

## History

- 2026-11-14, null reason `slot unmapped` (inventory 7.9.59): one `HEALTH` entry, `null, slot unmapped (7.9.59)`, read from
  `null so far` where the emulator prints it last, so `null, unmapped` still reads the first reason; one test (the reason
  read, the first reason unchanged, absent in an older line).
- 2026-11-14, health signs and tail (this delivery; `validation-log.md`): `python3 -I tools/perf-report/test_perf_report.py`
  26 tests (6 old, 20 new: every kind of sign, absent against zero, statistics off, the policies, the tail figures by hand,
  the stretch rule with its bridge and its holes, loading and menu excluded with counts, `--from/--to`, no tail when it
  cannot be established or the CSV is another run's, the ambiguity warning). Mutations: 26 temporary mutations of the
  code, every one fails at least one test (distinct as lines, last as first, sum as max, max as last, range with zeros,
  never absent, statistics always on, policy defaults shown, running total off, zeros shown, no bridge, leading low report
  kept, every report a scene, `>=` instead of `>`, floor instead of ceil for `k`, start or end of the stretch not
  enforced, no warning under 1,000 frames, no ambiguity warning, health not in the summary, the two minimums off, a
  wrong position in the Work outcomes pattern, the gap rule off, the CSV identity check ignored, the `signs:` line
  changed). Real logs: see `docs/native-shader-gaps.md` S16.34 and S16.36 for the hand numbers and the reconciliation in
  the validation-log line.
- 2026-11-14, reconciliation with the hand numbers of `native-shader-gaps.md` S16.34 and S16.36 (graus: medido, the
  logs in `docs/logs/2026-11-13-dev-1b3b73b/` and `2026-11-13-dev-6423987/`; of the runs below only `212152` is still
  in the tree, the others left in the 2026-12-09 pruning and are in the git history of `docs/logs/`):
  - Ocarina `212152`: 4 programs with untracked accesses (same hashes), 1,032 unmapped device reads, 1 panic,
    `aspect is not depth` up to 6,655/s: all equal. Table entries: the tool's range is the whole run (4 to 9,815/s in
    66 of 72 reports); the hand "6.3 to 6.8 thousand" was a sub-window (in 173..222 s the reports go from 6,082 to
    8,771/s): the tool's is the complete one. The null reasons are zero in both. Tail over `--from 173 --to 222`: the
    tool gives 1,380 frames, 262/min above 40 ms, 1% low 6.6 FPS (worst 14); the hand 1,379, 261/min, 6.3. The rate
    differs by 0.4% (one frame at the edge or the denominator, 49.0 s of frame time); the 1% low is the mean of 14
    frames and moves 0.3 FPS with the choice of edge; the hand window is not reproducible from the notes, and the
    tool's figures follow the recorder's own rule.
  - Bananza `221015`: 7 distinct programs in 8 lines, as S16.36 says; the emulator's own count is 8 (the program with
    5 accesses is logged twice, two pipelines).
  - Tpoff arm `215651` (no statistics, no CSV): 10 distinct programs in 11 lines, and the emulator's own count is
    **64**: S16.36's "sobem de 4 para 11" counts logged lines, which the budget thins to the first 8 and the powers of
    two; the program count is 64 (the figure of `165754` that S16.34 compares with). The tool prints both.
  - FE `203814`: no untracked program, no rejection, as S16.36; new in the tool: `null so far: unmapped` 30,095,
    `excluded by tag` up to 23,224/s, `image view index ... past the pool` 27 lines of 4,194,304 occurrences and
    `sampler index ... past the pool` 25 lines of 1,048,576 (the logged lines are the budget, not the count).
  - Automatic stretch on `212152`: 116.5 to 350.2 s (235 s, 5,254 frames), 460/min above 40 ms, 1% low 1.4 FPS, against
    the hand pick 173 to 222 (262/min, 6.6): the automatic stretch includes the shader-cache rebuild of 117 to 170 s,
    which S16.34 itself says is not a measure of the goal.
