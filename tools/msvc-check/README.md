# msvc-check

Catches in the cloud most of the MSVC-only build breaks before they reach the user's Windows build. It runs clang
`-fsyntax-only` with the warnings that stand in for the project's MSVC `/we` list (`src/CMakeLists.txt` and the
`/we4244` targets), and reports only what lands on lines changed since a base commit.

```
sh tools/msvc-check/run.sh <base-commit>                 # changed lines of the working tree since <base>
sh tools/msvc-check/run.sh <base> --all-lines -- <file>  # every line of the given files
```

The last line is the result: files checked, partial, not checked, findings. Exit 1 when there is a finding. About 20 s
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
libboost-dev catch2`).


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
