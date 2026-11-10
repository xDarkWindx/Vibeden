# Occlusion segments (7.5)

`run.sh` builds the production `sample_segments.h` ledger, cursor, epoch totals and pressure protocol
with Catch2: O2, ASan+UBSan and TSan, declared order and seeds 11/12. Its second binary uses the **real**
`fence_manager.h`, with the publication harness's stand-ins for settings/GPU/unrelated caches. Fake query
values and GPU completion are supplied by the fixture; Commit → Pop → report operation → retirement is
executed by the actual asynchronous FenceManager. A delayed-completion case also checks that
`WaitPendingFences(true)` waits for Pop with relaxed fences. `query_segments.cpp` is also in `tests.exe`.

`gpu.sh` compiles the **production GLSL**, validates its SPIR-V and runs it on Vulkan. It requires
Catch2, Vulkan headers/loader, `glslangValidator`, `spirv-val` and an ICD. No device means a failure,
never a pass/skip. Set `VK_ICD_FILENAMES` to a software driver's JSON to run without a physical GPU.
It checks synthetic slot values, not real occlusion draws or the emulator's Vulkan adapter. Output
names the driver. `GLSLANGVALIDATOR` and `SPIRV_VAL` override tool paths.

`python3 -I tools/query-segments-harness/mutants.py` requires the GPU binary from `gpu.sh`; it uses
`tools/common/catch2_executor.py`. Each ledger/progress mutation runs a named value/lifetime case;
GLSL mutations run the snapshot/overflow/reset case on Vulkan. Compiler/validator errors, exceptions,
signals and empty selections fail the runner. Logs and XML reports go under `QUERY_SEGMENTS_OUT`
(default `/tmp/query-segments-harness`).

`cloud_compile.sh` generates the real compute headers and compiles `vk_query_cache.cpp`,
`vk_compute_pass.cpp`, `vk_scheduler.cpp` and `vk_rasterizer.cpp` to objects. Supply Boost, fmt, Vulkan,
VMA, SPIRV-Headers and FFmpeg headers through `CPATH` (the versions in `cpmfile.json`); `CXX` selects the
compiler. This does not configure/link the complete emulator and does not replace MSVC/Windows.
`QUERY_COMPILE_OUT` selects its output directory. Run `tools/msvc-check/run.sh <base>` separately.

Cloud session 2026-11-09 used GCC 14.2, Clang 19.1.7, glslang 12.0.0, spirv-tools 2025.1, Vulkan-Headers
1.4.345 and Mesa 25.0.7 lavapipe (LLVM 19.1.7). Dependencies were extracted locally, not stubbed:
Debian clang-19/libclang-cpp19/libclang1-19/libclang-common-19-dev 19.1.7-3+b1, libx11-dev 1.8.14-1,
x11proto-dev 2025.1-1, libxext-dev 1.3.4-1+b4, and mesa-vulkan-drivers 25.0.7-2+deb13u1.
The two platform headers missing from msvc-check's fetch list are `vulkan_wayland.h` and
`vulkan_xlib.h` from the same Vulkan-Headers tag. See the item report for results and Windows limits.

Since the write-after-write barrier of the query value copies (inventory 7.5.38), `run.sh` also needs the Vulkan headers:
`apt-get install -y catch2 libvulkan-dev`. Without them it fails to compile; it never reports zero cases.
