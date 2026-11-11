# BC encoder (inventory 7.11.12)

`gpu.sh` compiles the **production** `bc_encoder.comp` and `astc_decoder.comp` with the production flags,
validates the SPIR-V and runs them on Vulkan. Needs Catch2, the Vulkan headers and loader, `glslangValidator`,
`spirv-val` and an ICD (`apt-get install -y catch2 libvulkan-dev glslang-tools spirv-tools mesa-vulkan-drivers`;
lavapipe is enough). No device is a failure, never a pass or a skip. The output names the driver.

- `[bc-encoder-ref]`: the test's own BC1/BC3 reference decoder against hand-written blocks (both colour
  modes, `c0 == c1` in both formats, both BC3 alpha modes), the endpoint model, and the level layout of
  `texture_cache/bc_transcode.h`.
- `[bc-encoder-gpu]`: the cases of 7.11.1, 7.11.7 and 7.11.9 and 16 384 random blocks per format (seeds
  11 to 14), each block checked against properties 1 to 6 of 7.11.7 with property 5 of 7.11.9. A failure
  names the property (`P1`..`P5`). One case runs the production ASTC decoder into an `R8G8B8A8_UNORM`
  storage image (the temporary of 7.11.12) and the encoder after it, on a two-layer array, and checks
  that the bytes come through without a gamma curve.
- The same binary is then rebuilt with ASan+UBSan and run in random order (seed 11).

`python3 -I tools/bc-encoder-harness/mutants.py` (after `gpu.sh`): eleven shader mutations and two
mutations of the push-constant layout in `bc_transcode.h`; each must be killed by an assertion in its
named case, by the property the design expects; the unmutated control must fail no case. Uses
`tools/common/catch2_executor.py`. Output under `BC_ENCODER_OUT` (default `/tmp/bc-encoder-harness`).

Not covered here: the wiring in the texture cache (route, temporary, barriers, retirement, reuse). That
is read in the diff review, compiled by `tools/msvc-check` and validated on Windows.
