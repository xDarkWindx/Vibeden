# msvc-check

Catches in the cloud most of the MSVC-only build breaks before they reach the user's Windows build. It runs clang
`-fsyntax-only` with the warnings that stand in for the project's MSVC `/we` list (`src/CMakeLists.txt` and the
`/we4244` targets), and reports only what lands on lines changed since a base commit.

```
sh tools/msvc-check/run.sh <base-commit>                 # changed lines of the working tree since <base>
sh tools/msvc-check/run.sh <base> --all-lines -- <file>  # every line of the given files
```

The last line is the result: files checked, partial, not checked, failed, findings, then the lexical rules (Qt keyword step, member hides a template parameter, RTTI; see below). Exit 1 when there is a finding, 3 when a compiler run or a lexical rule failed (see MSVC-B1 closure below), 0 otherwise. About 20 s
for a usual delivery and 1 min for the 88 files changed between `main` and `dev` at `389d379`, on 4 cores.

The Qt frontend (`src/yuzu`) is not compiled here (no Qt); `sh tools/qt-check/run.sh <base>` covers those files.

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
- A local that hides a global *function* (C4459 on `index`, `read`: `page_ledger.h`, fixed by `d4bde560`). clang's
  `-Wshadow` warns for a local hiding a global variable, a field or a type, never a function (checked with clang 18: a
  `int index` / `int read` local under `<cstring>`, `<strings.h>`, `<unistd.h>` is silent), and which names exist as globals
  depends on the Windows headers. Keep locals off plain C library names (`index`, `read`, `write`, `time`, `remove`, `link`,
  `abs`, `div`); no lexical rule, since the set of names is the MSVC build's, not ours.
- A shadow whose cause is in a file that is not part of the change. The rule below covers a changed line that creates the
  hidden declaration (a member added to a header makes an old local of a changed `.cpp` hide it, `7446e295` against
  `vk_rasterizer.cpp`); but a `.cpp` that the change does not touch is not compiled at all, so a member added to a header
  can still break the locals of the includers that are not in the diff.

A shadow warning on an unchanged line is a finding when clang's "previous declaration is here" note points at a changed
line (any file of the change, `check()` `changed_of`): the changed declaration is what made the old line wrong. Before
2026-12-01 only the line of the warning was looked at, so the C4458 of `vk_rasterizer.cpp` (`render_marks` local from
`af807862`, member added by `7446e295`, fixed by `13f8e182`) passed the check of both commits.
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
`externals/glad/include` (the OpenGL files) and `externals/tz` (`core/core.cpp`); since 2026-12-01 also
`externals/stb` (files that include `common/stb.h`) and the fetched `httplib.h` v0.46.0 (files that include
`common/httplib.h`; needs `libssl-dev`). Before that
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

## Qt keyword step (coder, 2026-11-18; implemented in `lexical.py`, called from `check.py`)

**Problem (verified).** Qt 6.11.1 defines `emit` as nothing, `slots`/`signals` as access-specifier text
(`qtmetamacros.h:43-52`) and `foreach`/`forever` as `Q_FOREACH`/`Q_FOREVER` (`qforeach.h:72-79`); the build defines none
of `QT_NO_KEYWORDS`, `QT_NO_EMIT`, `QT_NO_FOREACH`, `QT_NO_SIGNALS_SLOTS_KEYWORDS` (the user's `cl.exe` line, 2026-11-18). Any
project header that a Qt translation unit reaches and that uses one of these words as an identifier is rewritten by the
preprocessor there. `af30715` made `macro_turing.h` reachable from `yuzu/render/performance_overlay.cpp`
(`back_thread_stats.h` -> `macro_read_md.h` -> `macro_effects.h` -> `macro_turing.h`): MSVC broke on `read, , memory_read`
(lines 95, 102), and line 289 `!emit(method, value)` would have compiled as a comma expression, silently. Fixed by `70b45c3`.
The clang pass cannot see it: it compiles without Qt, and `macro_turing.h` had no changed line in `af30715`.

**What runs** (after the clang pass, every run, whole tree, about 1.5 s for two reachability passes):
1. *Qt roots*: directories under `src/` whose `CMakeLists.txt` mentions `Qt6::` (today `src/yuzu`, `src/qt_common`), printed
   as `msvc-check: Qt roots ...`. Their files are exempt (they use the keywords on purpose). No root found prints a
   `[not checked]` line.
2. *Reachable set*, at `<base>` (`git show`) and on the working tree (tracked and untracked): from every C++ file in the
   roots, follow `#include "..."` and `#include <...>` that resolve to a project file (including file's directory, then
   `src/`); other names are system or third-party and are not followed. Includes under `#if` count (over-approximation).
3. *Scan*: in each reachable file outside the roots, with comments, strings, character and raw string literals blanked,
   the whole words `emit slots signals foreach forever` are hits.
4. *Findings*: a hit on a changed line of a reachable file, or any hit of a file reachable now and not at `<base>`.
   `FINDING <file>:<line>: Qt keyword macro '<word>' (reached from <root file> via <chain>)`. Hits on unchanged lines of
   files already reachable at `<base>` are one line, `[qt-keywords] N hit(s) already present ... (not findings)`.
   `--all-lines` makes every hit a finding.
5. A reachable file that cannot be read is `[failed] <file>: could not read (...)`; the run exits 3. A crash of either
   lexical rule is a `[failed]` line too.

**Summary line** gained `; lexical rules: N Qt-reachable file(s) scanned, T template definition(s) examined, U not checked,
V failed` (N counts the files scanned, outside the roots). Exit codes are unchanged: 1 on any finding, 3 when `failed` (clang
or lexical) is not zero, 0 otherwise.

**Calibration (final script, 2026-11-18, one run each, each commit checked out in a temporary worktree and the script run from this branch):**
`af30715~1` -> `af30715`: 6 findings, `macro_turing.h:94,95,101,102,111,289`, all via `performance_overlay.cpp ->
back_thread_stats.h -> macro_read_md.h -> macro_effects.h`; base `70b45c3~1` at `70b45c3`: 0; base `af30715~1` at `70b45c3`: 0
(349 files scanned each). `origin/dev` at the delivery: 0 (352 scanned). Reachable files differ from the prototype's 580
because that count included the root files.

**Known approximations.** Over: an include under an `#if` not taken on Windows, or a header always included before any Qt
header, is still counted reachable; the remedy is a rename, never an exemption list. Under: includes produced by macros,
and Qt roots not declared through `Qt6::` in a `CMakeLists.txt`. What would bring it down: a real finding that MSVC
builds (then the reachability rule is wrong and is narrowed with evidence), or a Qt TU outside the detected roots.

## Member hides a template parameter (coder, 2026-11-18; implemented in `lexical.py`)

**Problem (verified).** In the out-of-class definition of a member template, a class member of the same name hides
the template parameter (MSVC follows [temp.local]; clang 18 does not diagnose it). `9f23055` defined
`template <typename Draw> void RasterizerVulkan::LendDraw(Draw&& draw)` while `RasterizerVulkan::Draw(...)` exists:
MSVC C2182/C2447 at `vk_rasterizer.cpp:1105`, fixed by `b73c49b`. The clang pass checked the file and stayed clean.

**What runs** (on the files of the clang pass, after it): each `template <...> ... Class::Member(` whose lines, from the
first `template` head (several heads allowed) to the line of `Class::Member(`, include a changed line (or any line, for an
untracked file and with `--all-lines`) is an examined definition. Its `typename`/`class` parameter names are compared with
the member names of `Class`: functions, data members, nested types and aliases declared at the class body's own level
(initializers, `friend` and nested bodies are not members), taken from the first `class|struct Class {` found in the file
and then breadth first in the headers it includes with quotes, comments and literals blanked. A hit is `FINDING <file>:<line>:
template parameter '<name>' is hidden by member <Class>::<name> in this out-of-class definition (MSVC C2182/C2447)`, with
`<line>` the line of `Class::Member(`. A class body not found is `[not checked] <file>:<line>: template definition
Class::Member: no class body ...` and counts in the summary's `not checked`; an unreadable file is `[failed]`.
Decision: non-type parameters and base-class members are not compared (the design named type parameters and the class itself).

**Calibration (final script, 2026-11-18):** `9f23055~1` -> `9f23055`: 1 finding, `vk_rasterizer.cpp:862` (the file
then had the definition at 861-862; the design's `1105` is the same definition in the later state, below). `9f23055~1` at
`b73c49b~1` (the state MSVC broke on): 1 finding, `vk_rasterizer.cpp:1105`. `9f23055~1` at `b73c49b`: 0 findings, 3
definitions examined. Over the whole tree at the delivery (every line of every C++ file, 344 definitions): 0 findings, 8
`not checked` (class defined in a header reached only through `<...>`, or a namespace-qualified name).

## Tests of the two rules (coder, 2026-11-18)

`python3 -I tools/msvc-check/selftest.py`: 23 cases (9 earlier, 14 new, each in its own repository with a `clang++` that
accepts everything, through `main()`): Qt: changed `int slots;` in a reachable header; the same in an unreached header (none);
angle-bracket include followed; a new include making an unchanged `emit(x)` header reachable (finding on it, chain printed);
comment, string and raw string (none); a Qt-root file using `emit` (none); an old hit on an unchanged line (a count);
an unreadable reachable file (`failed`, exit 3). Template: the `9f23055` shape; a data member of that name; the parameter
renamed (none); an in-class member template with the name (none); class body missing (`not checked`, never silent); an old
definition not re-reported. **Mutations** (temporary copy of the directory, each undone by discarding the copy; case failures
with the rule altered): Qt step returns early 5; newly-reachable rule removed 1; no blanking 1; angle includes not followed 1;
old hits as findings 1; unreached files scanned 1; Qt-root files not exempt in the scan 1; unreadable-file failure swallowed at both
sites 1 (at one site alone 0: the other site still reports it); template rule finds nothing 2; every parameter flagged 1; class
not found silent 1; unqualified `Name(` accepted as a definition 1 (twice, two mutations); changed-line filter removed 1.

## RTTI (coder, 2026-12-01; implemented in `lexical.py`, `rtti_step`)

**Problem (verified).** `src/CMakeLists.txt` compiles with `/GR-` (MSVC) and `-fno-rtti`. A `dynamic_cast` or `typeid` on a
polymorphic object then throws `std::__non_rtti_object` / `std::bad_typeid` at run time, not a compile error. `GpuSplit::SwitchEngine`
used `dynamic_cast<const Maxwell3D*>(engine)` (N2 `list_cut_target=verify`) and aborted the FE at boot (`critical-path-study.md`
10.173, 10.174 item 4). `gpu_split.cpp` does not compile in the cloud, so the clang pass could not see it either.

**What runs** (every run, on the changed files, `.inc` includers included): in each changed file under `src/` and outside
`src/yuzu/`, with comments, strings and character literals blanked, the whole words `dynamic_cast` and `typeid` on a changed line
(any line for an untracked file and with `--all-lines`) are `FINDING <file>:<line>: 'dynamic_cast' needs RTTI ...`. A file that
cannot be read is `[failed]` (exit 3), as for the other lexical rules. The summary line says `N file(s) scanned for RTTI`.
Decision: `src/yuzu` is exempt as the task named it (the Qt frontend); the rule is by changed line, so the old uses below are
not findings until a line of them is touched. Not covered: `std::dynamic_pointer_cast`, `std::any`/`type_info`
(no use in `src/` today).

**Existing uses at `origin/dev` (`4b2e146c`+, 2026-12-01):** one code use, `src/video_core/gpu_split.cpp:620` (the N2 one,
replaced by the engine kind field in the next commit); `src/core/hle/service/hle_ipc.cpp:581` only names `dynamic_cast` in a
comment (blanked, not a hit). No `typeid`.

**Tests:** the 6 RTTI cases of `selftest.py` (31 in all): changed `dynamic_cast` in a `.cpp`; `typeid` in a header; the words in
a comment, a string and inside longer names (none); `src/yuzu` (none); an old use on an unchanged line (none); a changed line
that keeps an old use (finding). **3 of the 6 fail with the `origin/dev` `check.py`** (the three finding cases) and pass the three
`none` controls.
