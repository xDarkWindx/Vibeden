# Windows: build, deploy and run (`vibeden.ps1`)

One script for the local workflow on Windows. Not tested in the cloud (there is no PowerShell there): the first run on
Windows is its test. It targets Windows PowerShell 5.1 and PowerShell 7.

## First use

1. Allow local scripts once, for your user:
   ```powershell
   Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
   ```
2. Run the script once. It creates `vibeden.local.psd1` next to itself from `vibeden.local.example.psd1`:
   ```powershell
   E:\GitRepos\Vibeden\tools\windows\vibeden.ps1
   ```
3. Check the paths in `vibeden.local.psd1` (`Source`, `ParentSource`, `Install`). The file is not committed.

Visual Studio with "Desktop development with C++" and Git for Windows are the only requirements: the script loads the
MSVC environment itself (`load-msvc-env.ps1`), and CMake downloads Qt.

## Actions

| Command | What it does |
| --- | --- |
| `vibeden.ps1` | Interactive menu |
| `vibeden.ps1 status` | Commit of each tree, deployed executables, numbered profiles. A red WARNING when the deployed executable is not the tree's commit (a build that failed keeps the old one deployed; `run` repeats the warning). Also says when the script you are running differs from the one in the source tree (a copy in `vibeden-tools` does not update itself), and prints the tracked profiles file it read |
| `vibeden.ps1 all` | `git` fast-forward of the source tree to `origin/dev`, configure, build, deploy |
| `vibeden.ps1 build` / `deploy` | Only that step (`build` always reconfigures CMake, so the version in the log is right) |
| `vibeden.ps1 build -Fresh` | Removes the CMake cache first |
| `vibeden.ps1 all -Tree Pai` | Builds the second tree (`ParentSource`) and deploys it as `vibeden-pai.exe`, for A/B |
| `vibeden.ps1 pai -Commit <hash>` | Fetches every branch of `origin` in the second tree, checks the commit out detached (asks for it when `-Commit` is missing; Enter takes `origin/<Branch>`), then builds and deploys `vibeden-pai.exe`. Refuses a Pai tree with local changes. Menu option 9 does the same |
| `vibeden.ps1 run -Profile combo` | Runs with exactly the variables of that profile, waits for it to close and saves the log. Without `-Profile` (or Enter at the menu prompt): `play`, no variables |
| `vibeden.ps1 run -Profile base -Tree Pai` | The same, with the second tree's executable |
| `vibeden.ps1 logs` / `logs -Pack` | Lists the saved logs / packs them into a zip to send and moves the packed files to `logs\archived`, so the next pack only has new logs; then prunes `logs\archived` (below) |
| `vibeden.ps1 logs -Push` (menu: `p`) | Sends the saved logs (with their `.info`, frame CSVs and any `.json` of a converted CPU profile dropped in `logs\`) to the `logs` branch of `origin` (`LogsBranch` in the config), one commit per push, under a folder per day, and moves them to `logs\archived`. Nothing to zip or attach: tell the planner the short hash it prints. Built with git plumbing on a temporary index, so the source tree's files, index and branch are not touched. If the push fails the logs stay where they are and `-Pack` still works. The branch is a mailbox, not history: it can be deleted on the remote when it grows |
| (pruning, in `logs -Push` and `logs -Pack`) | The saved logs no longer only grow: `tools\logs-prune\logs_prune.py` (needs Python: `python` or `py`) runs on `logs\archived` after the move and, in a push, on the tree that goes to the branch (the same push carries the removal). **A debugging session is not disturbed:** the logs not yet pushed or packed (`logs\`) are never looked at; in `logs\archived` nothing of the `LogsKeepDays` days (default 3) before the newest run is removed, repeats, failed starts and the output of `tests` included; on the branch, nothing of the last 24 h (a session across midnight is one session). To keep a session for good, move its files to a subfolder of `logs\archived`: only the files directly in it are looked at. Of the older runs, per game: the newest up to `LogsKeepPerGame` (default 8; `0` in the config turns the pruning off), without repeats of a build and arm on a machine and without runs that booted no game; the baseline runs with a frame CSV stay outside the count as the performance history (one per day for 14 days, then one per week). It prints what stays and what goes; without Python, or on an error of the tool, it says so and removes nothing. To see it first: `python -I tools\logs-prune\logs_prune.py folder <Install>\logs\archived --keep-days 3 --dry-run` |
| `vibeden.ps1 tests` | Configures and builds the Catch2 `tests` target in its own folder (`TestBuildDir`, default `build-tests`; the game build and the deployed executables are not touched), runs it with `TestFilter` from the config, clears every `EDEN_*` variable for the run, and saves the output to `logs\<date>_<tree>_tests_<commit>.txt` (packed by `logs -Pack`). A failed test, scenario or build ends the action with exit code 1, after the log is saved; in the menu it shows the error and the menu stays open |
| `vibeden.ps1 tests -Filter '[upload-reorder]'` | The same with another Catch2 filter; `-Filter '~[.]'` runs every non-hidden test |
| `vibeden.ps1 tests -Scenarios` | Also runs `tools/policy-harness/scenarios.py` on the built `tests.exe` (needs Python: `py` or `python`) |

## What deploy does

- Copies the runtime files of the build (Qt DLLs and plugins, MSVC runtime) into the install folder, so they always
  match the executable. Only for the main tree.
- Copies the executable as `vibeden.exe` (and `vibeden-cli.exe`); the second tree as `vibeden-pai.exe`.
- Keeps the PDBs with their original names in `symbols\<tree>\` (a renamed PDB no longer matches its executable).
  Only the last build's PDB is kept (PDBs are large); to read a dump of an older build, build that commit in the
  second tree (`Pai`) and use its PDB.
  The main tree also gets them next to the executable, replaced on every deploy, because that is where a profiler or
  debugger looks first and a stale PDB there hides the current one.
- Writes `BUILD-INFO-<name>.txt` with the commit, the branch and the dates.
- Refuses to start while the emulator is running from the install folder (the main tree: any process started from
  it, since the runtime files are shared; the second tree: only `vibeden-pai`), instead of failing halfway on a
  locked file.
- **Never touches the portable `user` folder.**

## What run does

- Clears every `EDEN_*` variable of the PowerShell session, sets the profile's variables, starts the executable from the
  install folder, and restores the session's variables afterwards. A run never inherits a variable from an earlier one.
- Prints the deployed build's commit and warns about every `EDEN_*` variable of the profile that the emulator's source
  in that tree does not read (`git grep` of the quoted names under `src`, without `src/tests`): a mistyped or removed
  name would otherwise be ignored in silence. It is only a warning (the tree can be on another commit than the
  deployed executable), repeated in the `.info`.
- When the emulator closes and the log is saved, prints the run report (`tools\perf-report\perf_report.py --summary`: the
  options of the run, counts of the lines that mean trouble, the FPS of each 5 s window and, when the log has one, the
  measurement window) and appends it to the `.info`. Needs `python` (or `py`) in `PATH`; without it the run is saved as
  before and a line says the report was skipped.
- When the emulator closes, copies `user\log\eden_log.txt` to `logs\<date>_<tree>_<profile>_<commit>.txt`, with a
  `.info` file listing the tree, the commit, the variables and the `[Policy]` lines of the log, and the frame CSVs of
  the run moved next to it (out of `user\log`, so that folder does not fill up). `-NoWait` starts it without waiting; that run's log is not saved (copy it by hand).
- `-Game <path>` boots that game at once (the emulator's `-g`) instead of opening the game list: a run an agent drives
  through the debug server (`docs/debug-server.md`).
- `-DebugServer` also sets `EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545` (on a copy of the profile's variables; a profile that
  already sets it keeps its value), so the log keeps the profile's name: typed into the profile, the variable makes the
  run `custom`. The variable is in the `.info` like any other. Only with `run`.
- The diagnostic has one session per game session (validated 2026-11-07): loading another game in the same process
  starts clean. The variables are still read once per process, so a different profile needs a new run.
- In the menu, the profile prompt takes anything `-Profile` takes (below), plus `r<n>` for a recent custom run. `c`
  (`cp` for Pai) asks only `Custom:`, for variables typed as `EDEN_BACK_THREAD_STATS=1;EDEN_POLICY=contained_images=keep`.

## Profiles

The profiles are tracked, in `tools/windows/vibeden.profiles.psd1`. The script reads that file from the main tree
(`Source` of the local config; next to the script if the tree has none) on every use, so `update` or a `git pull` brings
the new profiles and nothing is registered by hand; `status` prints the file it read. A profile is one line:
```powershell
mytest = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_POLICY = 'contained_images=keep' }
```
What is yours alone goes under `LocalProfiles` in `vibeden.local.psd1`; a local profile with a tracked name is replaced
by the tracked one. A `Profiles` block left there by an older script is not read any more (a name that is not found says so): delete
it, or rename it to `LocalProfiles`. `play` (no variables) comes first in the list and is what runs when nothing is typed. The script itself is the part that does not follow the tree when it runs from a copy:
`status` says when the tree's script differs.

The variables and their values are in `docs/env-switches.md`. The file keeps two groups. Everyday: `play`; `base`, which
turns the statistics on at the basic level (the performance lines of the report and the `Threads:` line, measured at the
least cost: counters, and stamps only around waits, per frame, per submission and the two of each prepared draw); and
`medio`, `full` and `verify`, which add a level (and what it measures: the draw spans and the cache lock timers from
`medio`; everything at `full`, which also changes some behaviour, said in the report) or the check of the binding memos
(`base medio`, `base verify`; `docs/back-thread-split-plan.md` 3.29 and 3.38); and
the video pieces `eosnow` (the workaround for the Ocarina stopping after the opening video) and `av1ff`. The
open performance rounds: the pieces `pin`, `combo`, `ind`, `nrte`, `nrtec` and `idle` (the read traps with the early copies of 32.188, with and without the check, and the acquire without the GPU wait),
without statistics (`medio combo` adds them). An arm whose A/B is done leaves the file, and so does
a variable that leaves the code; a one-off run is typed at the `Custom:` prompt.

Since `docs/draw-path-plan.md` 32.215 the new base is the default: `play` runs the seven policies of `base-nova`, which
stays as the explicit name of that arm. The pieces name only those defaults (`pin`, `combo`, `ind`, `nrte`, `idle`), so
they stay for writing the arms of before and alone they run as `play`. The profiles of the policies retired by E1-B
(`sl`, `sl134`, `sl-todas`, `combo-sl`, `qmdi`, `nrt`, `nrta`, `iur`) and the control `antigo` are gone with the modes they
named; an old arm is typed at the `Custom:` prompt with the surviving keys.

**Without editing the file.** `-Profile` (and the menu prompt) also takes:

| Spec | Runs with |
| --- | --- |
| `medio combo` or `medio+combo` | the variables of both profiles |
| `base EDEN_POLICY=contained_images=keep` | `base` plus a variable typed on the spot |
| `EDEN_BACK_THREAD_STATS=1; EDEN_LIST_DIAG=pop,blk` | only the typed variables |
| `2 9` | profiles by their number in the list |

- Separators: spaces, `;` or `+`, any number of them in a row (`A=1 ;;  B=2` is two variables). Spaces next to `=` or
  `,` are dropped, so `EDEN_POLICY = contained_images=keep, native_table_pointers=off` is one variable with two items.
- Quotes, `"..."` or `'...'`, are optional and removed; inside them every character is kept, so a value with a space
  needs them (`DXVK_HUD="fps, frametimes"`). An unclosed quote stops the run.
- `EDEN_POLICY`, `EDEN_LIST_DIAG` and `EDEN_BACK_THREAD_STATS` are comma lists: the spaces around their items and
  around the `=` of each item are dropped, and empty items too. The value of any other variable keeps its inner spaces.
- Variable names are upper case. A lower-case `key=value` on its own (`EDEN_POLICY=a=b c=d`, a missing comma) stops
  the run instead of becoming a variable named `c`.
- An empty value (`EDEN_POLICY=""`) stops the run: it would unset the variable.
- The console and the `.info` show the line as typed and as read (`profile typed:`, `profile read as:`, one canonical
  line, `NAME=value` separated by `; `), then every variable the emulator got. The recent list keeps the line as read.
- Composing: the same variable with the same value in two parts is fine (`pin` and `base-nova` both set the placement).
  `EDEN_POLICY`, `EDEN_LIST_DIAG` and `EDEN_BACK_THREAD_STATS` are comma lists, so their items are joined (`pin combo`
  runs with `EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale`; `base medio` with
  `EDEN_BACK_THREAD_STATS=1,2`, the medium level, as the emulator takes the highest level of the list). Any other variable with two values, or one policy key
  with two values, stops the run with the two values: the run would not be the one asked for.
- The log file is named after the composed profiles (`medio+combo`), or `custom` when something was typed; the `.info`
  has the spec and every variable either way.
- Every custom spec that ran goes to `vibeden.recent.txt` next to the config (newest first, eight kept); the menu lists
  them as `r1`, `r2`, ... A one-off run does not need a profile in the file any more: keep the file for the profiles
  you reuse, and arms you compose.
- A typed variable outside `EDEN_*` (a driver's, say) is set for the run and the session gets its old value back.

## Clang build (clang-cl instead of cl)

Experimental and **not tested yet** (written without PowerShell or clang-cl at hand; the first run is the test). The
reference forks ship Windows builds made with Clang (the title of Lichii `build-386` says `Clang 22.1.8`); ours is MSVC.
Needs the "C++ Clang tools for Windows" component of the Visual Studio Installer. The normal build is not touched:
folder `<BuildDir>-clang`, executable `vibeden-clang.exe`, symbols in `symbols\Main-clang`.
```powershell
.\vibeden.ps1 build -Clang; .\vibeden.ps1 deploy -Clang
.\vibeden.ps1 run -Clang -Profile pin
```
Compare with `run -Profile pin` on the same day and commit (the window title names the compiler). `-Clang` and `-Pgo` do
not combine. If the configure or the build stops, send the first error: the tree has never been compiled with clang-cl.

## PGO build (profile-guided optimization, MSVC)

Experimental and **not tested yet**: the script and CMake were written without MSVC or PowerShell at hand, so the first
run is the test; compare the result with a normal build before trusting any gain. It uses `cl` and `link` only
(`/GL`, then `/LTCG /GENPROFILE` to instrument and `/LTCG /USEPROFILE` to optimize). Without `-Pgo` nothing changes: the
CMake option `VIBEDEN_PGO` stays `OFF` and adds no flag. The flags go to the emulator's own code (`src/`, except
dynarmic); the externals and dynarmic are built as usual.

1. Instrumented build (folder `<BuildDir>-pgo`, deployed as `vibeden-pgogen.exe`, with `pgort140.dll`):
   ```powershell
   .\vibeden.ps1 build -Pgo Generate; .\vibeden.ps1 deploy -Pgo Generate
   ```
2. Training run: `.\vibeden.ps1 run -Pgo Generate -Profile base`. Play the scenes that matter, a couple of minutes each:
   Zelda Ocarina at the balcony scene and Fire Emblem at the plaza, then **exit the emulator normally** (the counts are
   written on exit; a kill writes nothing).
3. Optimized build (the same folder: the objects are reused, only the link runs again, deployed as `vibeden-pgo.exe`):
   ```powershell
   .\vibeden.ps1 build -Pgo Use; .\vibeden.ps1 deploy -Pgo Use
   ```
   `run -Pgo Use -Profile ...` runs it. Steps 1 and 3 share the build folder and its `bin`: deploy step 1 before
   building step 3 (after step 3 the folder holds the optimized executable), and only `yuzu` is built there. It stops with an error, and builds nothing, when the `.pgd` or a `.pgc` newer
   than it is missing.

Where things land (`PgoDir` of the config, default `<Install>\pgo`): `vibeden.pgd` (written by the instrumented link),
`runs\*.pgc` (copied there from the install folder or the instrumented `bin` when step 3 starts) and
`vibeden-merged.pgd` (the `.pgd` plus the runs, merged by `pgomgr`; the original is kept, so step 3 can be repeated).
The normal build, the normal deploy and `vibeden.exe` are not touched; the PDBs go to `symbols\Main-pgogen` or
`symbols\Main-pgo`. The script prints the active mode and the profile path on each step.

Cost and caveats:
- Both builds link with `/LTCG`, so linking is slow and needs much memory, and everything under `src/` is recompiled;
  expect each to take longer than a normal build (not measured here), plus the disk of two more build folders. The
  `.pgc` files can be large (not measured here).
- The instrumented build runs much slower: **never use it for measurements or A/B**, only for the training run.
- A profile belongs to the code it was made from. After changing source, the optimized build warns about out-of-date
  functions and uses the profile for the rest; repeat steps 1 and 2 for a profile of the current commit.
- Not verified: where the runtime writes the `.pgc` files, and that `pgomgr` accepts them under the renamed executable;
  the script looks in the install folder, the instrumented `bin` and `<PgoDir>\runs`.

## Mods recomendados por título

`mods/<ID do jogo>/` traz mods em `pchtxt` (dados, não código) e um `README.md` por jogo: copie as pastas para
`<instalação>\user\load\<ID>\` e ligue em Add-Ons. Hoje: Ocarina (`mods/0400486024DEC000/`) e FE (`mods/04007EF01F8AE000/`, com IPS e cheat).
