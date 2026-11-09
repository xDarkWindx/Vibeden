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
