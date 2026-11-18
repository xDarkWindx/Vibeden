# msvc-check

Catches in the cloud most of the MSVC-only build breaks before they reach the user's Windows build. It runs clang
`-fsyntax-only` with the warnings that stand in for the project's MSVC `/we` list (`src/CMakeLists.txt` and the
`/we4244` targets), and reports only what lands on lines changed since a base commit.

```
sh tools/msvc-check/run.sh <base-commit>                 # changed lines of the working tree since <base>
sh tools/msvc-check/run.sh <base> --all-lines -- <file>  # every line of the given files
```

The last line is the result: files checked, partial, not checked, findings. Exit 1 when there is a finding, 3 when a compiler run failed (see MSVC-B1 closure below), 0 otherwise. About 20 s
for a usual delivery and 1 min for the 88 files changed between `main` and `dev` at `389d379`, on 4 cores.

## Mapping

| MSVC | clang |
| --- | --- |
| C4456–C4459 (hides a local, parameter, member, global) | `-Wshadow`, `-Wshadow-field*` |
| C4388/C4389 (signed/unsigned mismatch) | `-Wsign-compare` |
| C4244/C4242 (possible loss of data; error only in video_core, audio_core, core, hid_core) | `-Wshorten-64-to-32`, `-Wimplicit-int-conversion`, `-W*float-conversion` |
| C4062 (enumerator not handled) | `-Wswitch` |
| C4189 (unused initialized local) | `-Wunused-variable`, `-Wunused-but-set-variable` |
| C4505/C5245 (unused internal function) | `-Wunused-function` |
| C5233 (unused lambda capture) | `-Wunused-lambda-capture` |
| C4555, C4547/C4549 (expression without effect) | `-Wunused-value`, `-Wcomma` |
| C4265 (virtual functions, non-virtual destructor) | `-Wnon-virtual-dtor` |
| C5038 (member initialization order) | `-Wreorder-ctor` |

Any plain compile error on a changed line is a finding too.

## Calibration (2026-11-09)

Run on the parent of each MSVC-only fix of 2026-11-07..09 and on the fix itself (`--all-lines` on the fixed file):

| Fix | Caught on the parent | Fix itself |
| --- | --- | --- |
| `b7453ec` C4244 | yes, the two lines | clean |
| `86aec48` C4456 | yes | clean |
| `61c20f6` C5233 | yes | clean |
| `dfa08ed`, `29259db` signed/unsigned | no: the signed side is a non-negative constant; MSVC warns, clang proves it safe and has no switch to warn anyway | clean |
| `19a3237` member template | no: the error only appears when the Vulkan runtime instantiates `buffer_cache.h` | clean |

Left out on purpose because MSVC accepted these lines in a real build: a lambda local hiding an uncaptured outer local
(`-Wshadow-uncaptured-local`, `lower_to_maxwell.h`), a local hiding a type alias (`native_shader.cpp`), and a parameter
of a static member function hiding an inherited member (`nx2_audio_services.h:464`).

## What it does not see

- The cases of the calibration table that it misses.
- Files it cannot parse: they are listed as `not checked` with the missing header (today FFmpeg and Opus, which pull in
  `core/memory.cpp`, `video_core/gpu.cpp` and others). `.inc` files are checked only through their includer.
- `#ifdef _WIN32` branches, MSVC STL and `/permissive-` differences, templates never instantiated in the parsed file,
  link errors.

Headers of fmt, Vulkan, VMA, sirit and SPIRV-Headers are fetched once into `MSVC_CHECK_OUT` (default
`${TMPDIR:-/tmp}/msvc-check`), pinned to `cpmfile.json`; Boost and Catch2 come from the system (`apt-get install -y
libboost-dev catch2`). The Vulkan renderer files (`vk_*`) also need the system X11 and FFmpeg headers
(`apt-get install -y libx11-dev libavcodec-dev libavutil-dev libswscale-dev libavfilter-dev`); without them they stay
`not checked`. With them, `vk_query_cache.cpp` and `vk_rasterizer.cpp` were checked on 2026-11-10.

Headers the repository carries under an include root of their own are on the include path since 2026-11-14:
`externals/glad/include` (the OpenGL files) and `externals/tz` (`core/core.cpp`). Before that
`renderer_opengl/gl_shader_cache.cpp` and `core/core.cpp` ended as `not checked` (missing `glad/glad.h` and `tz/tz.h`) in
every delivery that touched them, and the user's build was their first check. A file that stops at another vendored
header gets its root added to the same list in `check.py`, with the file named here.


## Review on 8afad4f (2026-11-09)

**[B] MSVC-B1: a compiler failure can be reported as checked/clean.** check() ignores
subprocess.returncode and recognizes only path:line:column diagnostics. A driver error
(`clang++: error: unknown argument: ...`) or a process killed by SIGSEGV with empty stderr
returns `checked`, no findings. An isolated Python probe mocked these two subprocess
results; both returned that tuple, while a mapped changed-line error was detected.
This is a new classifier probe, not a rerun of the reported calibration.
The no-added-lines fast path also labels deletion-only files checked without parsing;
removing a brace can break an otherwise unchanged line. No compile result exists there.

Before approval, every nonzero/signal compiler outcome must prevent a checked/clean
classification, even without recognized diagnostics; report the reason/coverage and
propagate tool failure distinctly from a valid zero-finding result. Classify deletion-only
coverage honestly or parse it. Add sensitivity cases for driver errors, signals, unparsed
failures and deletion-only breakage; keep a successful compilation control.

**[D]** Partial and not checked counts are already separated and visibly printed; their
zero exit is documented as zero findings, not proof of a successful MSVC build. Keep
that distinction in consumers. Changed-line filtering intentionally misses errors in
unchanged consumers, header instantiations and deleted lines; do not call this global
build validation. The mapping omits C4826 and cannot reproduce all MSVC diagnostics;
calibration explicitly documents other misses. No redundant calibration, dependency
installation, sanitizer or MSVC build was run by the reviewer. Review of warning flags,
line filtering, classifiers and summary plus the targeted subprocess probe only.

## Request: MSVC-B1 delta (planner, 2026-11-09; localized class: a validation tool that can hide a failure)

**Confirmed by reading:** `check.py:107` keeps only stderr and never looks at `returncode`; `check.py:167` marks a file with no
added lines as `checked` without compiling it (review above).

**Do:** close MSVC-B1 as the review asks. A nonzero exit or a signal from clang never yields `checked` with zero findings, even
without a recognized diagnostic: it is reported with its reason and makes the run fail distinctly from "0 findings" (its own
exit code, documented here). A deletion-only file is either compiled (report errors on the lines around the removal or anywhere
in the file, your choice, stated here) or counted honestly as not checked. Sensitivity cases (a small self-test script is
enough): driver error, killed by a signal, a failure with unparsed output, deletion-only breakage (a removed brace), and a clean
control that stays `checked`. Rerun the calibration of the "Calibration" section and say whether any count changed.

**Do not:** change the warning map or the changed-line filter (the [D] of the review stay as documented). **Stop** with a report
section here and the `validation-log.md` line.

## MSVC-B1 closure (coder, 2026-11-09; base `5a1511c`)

- **Failure is its own status.** `check()` now reads the clang exit code. A nonzero exit or a signal (negative code) with no
  diagnostic the script recognizes (no finding, no error outside the changed lines, no missing include) is `[failed] <file>:
  <reason>`, with the first stderr line; a clang that cannot be started is `failed` too. The summary line has a new
  `N failed` field, and the run **exits 3** (0 = clean, 1 = findings and no failure, 3 = at least one failed file, even with
  findings; argparse usage errors keep Python's 2). A nonzero exit that comes with recognized diagnostics keeps its old
  classification (finding, `partial` or `not checked`).
- **Deletion-only files are compiled.** A file with removed lines and no added ones is no longer `checked` without a compile:
  it is compiled and **an error on any line of the file is a finding** (choice: a removed brace breaks lines that did not
  change; warnings are not reported, no line was added). Not covered, as before: an error in an unchanged consumer or header
  instantiation caused by the deleted line.
- **Sensitivity** (`python3 -I tools/msvc-check/selftest.py [check.py]`, fake `clang++` plus real clang): driver error
  (`clang++: error: unknown argument`), SIGSEGV with empty stderr, nonzero exit with unparsed output, nonzero exit with no output
  (each -> `failed`); a recognized error on a changed line stays a finding; the whole run with a crashing compiler exits 3;
  clean control stays `checked`, exit 0; deletion-only removed brace -> finding, exit 1. **9 cases pass with this version; the
  `5a1511c` `check.py` fails 6 of them** (the four failure cases, the exit-3 case, the removed brace) and passes the three controls.
- **Calibration rerun** (the six fixes above, parent and fix, `--all-lines`, new script): no count changed. Parents caught: `b7453ec`
  (2 lines), `86aec48`, `61c20f6`; not caught: `dfa08ed`, `29259db`, `19a3237` (as documented); every fix clean; every file `checked`,
  0 failed. Warning map and changed-line filter untouched.
- **Does not change** the [D] of the review: a zero exit is zero findings, not a proven MSVC build.



## Delta review on 602d86f (2026-11-09)

**f2a081b approved; MSVC-B1 closed, no new blocker.** The subprocess result is retained;
unrecognized nonzero/signal results and launch errors cannot be counted as checked.
The failed count is printed and takes exit-3 precedence over findings. Recognized
errors retain explicit findings or partial/not-checked coverage, as documented.
Deletion-only files reach the compiler and errors anywhere in that file are findings;
the removed-brace case no longer relies on a diagnostic landing on an added line.

Reviewed the nine-case selftest, its command-level exit checks and actual-clang
controls, the closure report, calibration and validation-log entry. These executions
were already reported (including the planner repeat); none was rerun. No new probe,
package installation, sanitizer or MSVC build. The warning map, changed-line filter,
unchanged consumers, template instantiation and partial/not-checked limitations remain
explicit approximations; zero findings must not be presented as a proven MSVC build.
Only the blocker and code touched by its correction were reviewed.

## Qt keyword step: short design (planner, 2026-11-18; draft for one review round)

**Problem (verified).** Qt 6.11.1 defines `emit` as nothing, `slots`/`signals` as access-specifier text
(`qtmetamacros.h:43-52`) and `foreach`/`forever` as `Q_FOREACH`/`Q_FOREVER` (`qforeach.h:72-79`); the build defines none
of `QT_NO_KEYWORDS`, `QT_NO_EMIT`, `QT_NO_FOREACH`, `QT_NO_SIGNALS_SLOTS_KEYWORDS` (the user's `cl.exe` line, 2026-11-18). Any
project header that a Qt translation unit reaches and that uses one of these words as an identifier is rewritten by the
preprocessor there. `af30715` made `macro_turing.h` reachable from `yuzu/render/performance_overlay.cpp`
(`back_thread_stats.h` -> `macro_read_md.h` -> `macro_effects.h` -> `macro_turing.h`): MSVC broke on `read, , memory_read`
(lines 95, 102), and line 289 `!emit(method, value)` would have compiled as a comma expression, silently. Fixed by `70b45c3`.
The current check cannot see it: it compiles without Qt, and `macro_turing.h` had no changed line in `af30715`.

**Mechanism: a lexical rule, no compile.** A word scan finds every case, including the silent ones a compiler accepts
(`!emit(x)` becomes `!(x)` with no diagnostic), and needs no Qt headers.
1. *Qt roots*: the directories under `src/` whose `CMakeLists.txt` links a `Qt6::` target (today `yuzu`, `qt_common`),
   printed in the output. Their files are exempt: they use the keywords on purpose.
2. *Reachable set*: from every `.cpp`/`.h` in the roots, follow `#include "..."` and `#include <...>`, resolved against the
   including file's directory, then `src/`; unresolved names are system or third-party headers and are not followed.
   Conditional includes are followed too (over-approximation, stated below).
3. *Scan*: in each reachable file outside the roots, after blanking comments, string, character and raw string
   literals, the whole words `emit`, `slots`, `signals`, `foreach`, `forever` are hits.
4. *What is reported*: computed twice, at `<base>` (from `git show`) and on the working tree. A finding is a hit on a
   changed line of a reachable file, or **any** hit in a file that is reachable now and was not at `<base>` (the
   `af30715` case: no changed line in `macro_turing.h`). Text: `FINDING <file>:<line>: Qt keyword macro '<word>' (reached
   from <root file> via <chain>)`. Hits already present at `<base>` in files reachable at `<base>` are printed as one
   count line, not findings (the base built, or the user saw it break).
5. Runs inside `run.sh` after the clang pass, same exit codes (a finding -> 1); the summary gains `N Qt-reachable file(s)
   scanned`. A file that cannot be read is `failed` (exit 3), never skipped.

**Does not change:** the clang pass, the warning map, the changed-line filter of the clang pass, `selftest.py`'s existing
cases. Cost: about 2.5 s for the whole tree on the prototype (two scans, 580 reachable files).

**Calibration (prototype, planner, 2026-11-18, one run each):** reachable files and hits over the whole set: `af30715~1`
578 / 0; `af30715` 580 / 6 (`macro_turing.h:94,95,101,102,111,289`, the two newly reachable files being `macro_effects.h`
and `macro_turing.h`); `70b45c3` and `4d3910d` 580 / 0. The prototype resolved only quoted includes; the project also has
37 angle-bracket includes of its own headers (`<common/...>` 25, `<core/...>` 5, others), which step 2 follows.

**Tests** (`selftest.py`, each must fail with the step removed): a changed line `int slots;` in a reachable header ->
finding; the same in a header no root reaches -> none; a new include that makes an unchanged header with `emit(x)` reachable
-> finding on that header; the words inside a comment, a string and a raw string -> none; a file in a Qt root using `emit`
-> none; an unreadable reachable file -> `failed`, exit 3. Plus the calibration above with the final script.

**Known approximations.** Over: an include under an `#if` not taken on Windows, or a header always included before any Qt
header, is still counted reachable; the remedy is a rename, never an exemption list. Under: includes produced by macros,
and Qt roots not declared through `Qt6::` in a `CMakeLists.txt`. What would bring it down: a real finding that MSVC
builds (then the reachability rule is wrong and is narrowed with evidence), or a Qt TU outside the detected roots.

## Member hides a template parameter: short design (planner, 2026-11-18; implemented with the Qt keyword step)

**Problem (verified).** In the out-of-class definition of a member template, a class member of the same name hides
the template parameter (MSVC follows [temp.local]; clang 18 does not diagnose it). `9f23055` defined
`template <typename Draw> void RasterizerVulkan::LendDraw(Draw&& draw)` while `RasterizerVulkan::Draw(...)` exists:
MSVC C2182/C2447 at `vk_rasterizer.cpp:1105`, fixed by `b73c49b`. The clang pass checked the file and stayed clean.

**Mechanism: lexical, on the changed lines.** For each changed line that starts an out-of-class definition
`template <...> ... Class::Member(` (the `template` head may be on the line before), take the names of its `typename`
and `class` parameters; collect the member names of `Class` from its definition (`class Class` / `struct Class` body,
found in the file or in the headers it includes with quotes, comments and literals blanked): functions, data members,
nested types and aliases. A parameter name in that set is `FINDING <file>:<line>: template parameter '<name>' is hidden
by member <Class>::<name> in this out-of-class definition (MSVC)`. A class body that cannot be found is printed as a
`not checked` line for that definition, never skipped silently.

**Tests** (`selftest.py`, each fails with the rule removed): the `9f23055` shape (finding); the same with the
parameter renamed (none); an in-class member template with that name (none: only out-of-class definitions);
a class not found (`not checked`). Calibration: `9f23055~1..9f23055` reports `vk_rasterizer.cpp:1105`; `b73c49b` is clean.
