# S11 software HMMA

`NATIVE_HMMA_SIRIT=/path/to/Sirit-v1.0.5 SPIRV_VAL=/path/to/spirv-val sh tools/native-hmma-harness/run.sh`
builds the full real SPIR-V backend and Sirit, then runs emitted-function value tests and the size measurement.
The IR objects are built by `native-shader-harness/ir_suite.sh`; fmt 10 and SPIRV headers use that harness's include
folders. Catch2 3 and Boost are required. Outputs default to `/tmp/native-hmma` (`NATIVE_HMMA_OUT` overrides).
`SPIRV_VAL` is optional; without it the external validation is not performed.

`native_hmma.cpp` interprets the **emitted SPIR-V instructions**, including the loop, half conversions, local storage,
FMA and shuffle, over 32 lanes. Unsupported instructions, nonuniform test branches and runaway loops fail closed.
The oracle multiplies independent dense row/column matrices and rounds each eight products.
Inputs include subnormals, infinity, NaN, half overflow and an order-sensitive cancellation sequence. NaN conversion
in the software test uses the existing CPU reference's explicit 0xfe01 encoding; no hardware NaN payload guarantee is claimed. The existing IR tests
also compare compact vs retained inline bits, aliases and the previously measured hardware fragments.
This is software validation, not execution on a Vulkan driver/GPU. GLSL/GLASM explicitly refuse compact HMMA.

`NATIVE_HMMA_SIRIT=/path/to/Sirit-v1.0.5 python3 tools/native-hmma-harness/mutants.py` mutates copies of the real
emitter, compiling/linking them against the same tests, real context/Sirit and frontend objects. It checks swapped A/B
fragments, omitted intermediate rounding, a wrong row-lane bit, omitted subgroup refusal and reversed summation order,
plus the per-stage width test (required size ignored, required bit accepted for any stage, exact-32 path dropped).
A profile must guarantee 32 lanes in the program's stage (`Profile::GuaranteesGuestWarpSize`): either exactly 32 with
no larger-warp flag, or a wider device whose pipeline for that stage requires 32 (`required_guest_warp_size_stages`;
today only compute). 16/64 lanes without that requirement and uncertain width are explicitly refused. Run after `run.sh`.
`python3 tools/native-hmma-harness/lowering_mutants.py` checks disabled default and compact under a predicate guard.
The common Catch2 executor calibrates ten controls; only normal assertions count as kills.

`measure.cpp` uses 372 native K=16 instructions with a dependent accumulator and lane-dependent inputs, lowers them
through the real Maxwell visitor, rewrites SSA and emits full compute modules with final shared-memory stores.
The inline arm uses P0=true to select the retained expansion; its arithmetic is unchanged from the pre-S11 lowering.
`inline_words.cpp` can additionally prove the Maxwell words against a baseline source tree: compile once with
`-I <baseline>/src` and run without arguments; compile with current `src` and run with `guarded`. Compare stdout.
Only the execution predicate is normalized to PT. Both depths and C/RZ are compared word-for-word.
The size fixture uses SPIR-V 1.5, subgroup size 32, vote/shuffle support and Vulkan 1.2 validation.
No driver compile-time, runtime cost, image or fix for a driver crash is claimed from file size alone.

`NATIVE_HMMA_DUMP_DIR=/path/to/raw/dump` additionally measures the actual 36/144-HMMA streams extracted from
296cac2f00/296cadda00. With no raw dump that diagnostic case is explicitly skipped. Each HMMA result has a shared-memory
test sink so DCE keeps the entire stream; constant propagation folds RZ before SPIR-V emission. The original register
fields are kept, but memory operations/control flow are NOT reproduced: these are projections, not complete captured
shaders. The complete shaders need their QMD/cbuf/memory context, which this raw rejected-program zip does not supply.
