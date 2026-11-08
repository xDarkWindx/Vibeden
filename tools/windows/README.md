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
| `vibeden.ps1 status` | Commit of each tree, deployed executables, profiles |
| `vibeden.ps1 all` | `git` fast-forward of the source tree to `origin/dev`, configure, build, deploy |
| `vibeden.ps1 build` / `deploy` | Only that step (`build` always reconfigures CMake, so the version in the log is right) |
| `vibeden.ps1 build -Fresh` | Removes the CMake cache first |
| `vibeden.ps1 all -Tree Pai` | Builds the second tree (`ParentSource`) and deploys it as `vibeden-pai.exe`, for A/B |
| `vibeden.ps1 pai -Commit <hash>` | Fetches every branch of `origin` in the second tree, checks the commit out detached (asks for it when `-Commit` is missing; Enter takes `origin/<Branch>`), then builds and deploys `vibeden-pai.exe`. Refuses a Pai tree with local changes. Menu option 9 does the same |
| `vibeden.ps1 run -Profile legacy64` | Runs with exactly the variables of that profile, waits for it to close and saves the log |
| `vibeden.ps1 run -Profile base -Tree Pai` | The same, with the second tree's executable |
| `vibeden.ps1 logs` / `logs -Pack` | Lists the saved logs / packs them into a zip to send and moves the packed files to `logs\archived`, so the next pack only has new logs |
| `vibeden.ps1 tests` | Configures and builds the Catch2 `tests` target in its own folder (`TestBuildDir`, default `build-tests`; the game build and the deployed executables are not touched), runs it with `TestFilter` from the config, clears every `EDEN_*` variable for the run, and saves the output to `logs\<date>_<tree>_tests_<commit>.txt` (packed by `logs -Pack`). A failed test, scenario or build ends the action with exit code 1, after the log is saved; in the menu it shows the error and the menu stays open |
| `vibeden.ps1 tests -Filter '[upload-reorder]'` | The same with another Catch2 filter; `-Filter '~[.]'` runs every non-hidden test |
| `vibeden.ps1 tests -Scenarios` | Also runs `tools/policy-harness/scenarios.py` on the built `tests.exe` (needs Python: `py` or `python`) |

## What deploy does

- Copies the runtime files of the build (Qt DLLs and plugins, MSVC runtime) into the install folder, so they always
  match the executable. Only for the main tree.
- Copies the executable as `vibeden.exe` (and `vibeden-cli.exe`); the second tree as `vibeden-pai.exe`.
- Keeps the PDBs with their original names in `symbols\<tree>\` (a renamed PDB no longer matches its executable).
- Writes `BUILD-INFO-<name>.txt` with the commit, the branch and the dates.
- **Never touches the portable `user` folder.**

## What run does

- Clears every `EDEN_*` variable of the PowerShell session, sets the profile's variables, starts the executable from the
  install folder, and restores the session's variables afterwards. A run never inherits a variable from an earlier one.
- When the emulator closes, copies `user\log\eden_log.txt` to `logs\<date>_<tree>_<profile>_<commit>.txt`, with a
  `.info` file listing the tree, the commit and the variables. `-NoWait` starts it without waiting (then save the log
  by hand).
- Close the emulator between runs: the diagnostic still keeps state from one game session to the next in the same
  process.

## Profiles

In `vibeden.local.psd1`, under `Profiles`:
```powershell
mytest = @{ EDEN_BACK_THREAD_STATS = '1'; EDEN_DIRTY_GRAIN = '4' }
```
