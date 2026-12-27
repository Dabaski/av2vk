# Additional intra predictors on Vulkan: Paeth, Smooth, Smooth-V, Smooth-H (2026-12-27)

- **Status:** GREEN, all 100 cases (4 modes x 25 AVM sizes) matched bit-exactly on the RTX 3090, with strided destination padding preserved.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/intrapred.c:262` `highbd_paeth_predictor`
  - `avm_dsp/intrapred.c:283` `highbd_smooth_predictor`
  - `avm_dsp/intrapred.c:318` `highbd_smooth_v_predictor`
  - `avm_dsp/intrapred.c:350` `highbd_smooth_h_predictor`
  - `avm_dsp/intrapred.c:277` `blk_size_log2[65]` table (`BLEND_WEIGHT_MAX = 32`)
  - `avm_dsp/intrapred.c:802-860` macros generate the exported `avm_highbd_<type>_predictor_<W>x<H>_c(uint16_t *dst, ptrdiff_t stride, const uint16_t *above, const uint16_t *left, int bd)` functions for 25 sizes. All four predictors ignore `bd` (`(void)bd`).
  - `divide_round(value, bits) = ((value) + (1 << ((bits) - 1))) >> (bits)` (macro in `avm_dsp/intrapred.c`).
- **Project implementation:**
  - `VulkanCompute::HighbdIntraPredictor(IntraPredictorMode mode, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int dst_stride, std::vector<uint16_t> *dst)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - `enum class av2vk::IntraPredictorMode : int32_t { kPaeth = 0, kSmooth = 1, kSmoothV = 2, kSmoothH = 3 }`.
  - Shader: `shaders/intra_modes.comp`, GLSL compute, one invocation, 3 storage buffers (`above`, `left`, `dst`), push constants `{width, height, mode, dst_stride}`, embedded `blk_size_log2[65]`.
  - Edge layout (host API): `above_ext` holds at least `width + 2` samples: `[0] = above[-1]` (top-left), `[1..width] = above[0..width-1]`, `[width+1] = above[width]` (top-right). `left_ext` holds at least `height + 2`: `[0] = left[-1]`, `[1..height] = left[0..height-1]`, `[height+1] = left[height]` (bottom-left). Top-right and bottom-left are used by Smooth/Smooth-H/Smooth-V.
  - The shader writes only the active `width x height` region into a strided destination; padding columns are preserved.
  - `to_i16` in GLSL reproduces AVM's `(int16_t)` casts in the smooth predictors exactly.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_intra_modes_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM functions for every mode and size.
- Output: `generated/avm_intra_modes_golden.h` (388,821 bytes, 100 cases), committed. Each case stores mode, width, height, stride, deterministic edge seed and AVM's expected active-region output. The generated `AvmIntraEdgeInput` reconstructs the edge samples identically in the test.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_intra_modes_golden.exe --write generated\avm_intra_modes_golden.h
# WROTE generated\avm_intra_modes_golden.h bytes=388821 cases=100

build\tools\golden_gen\Release\avm_intra_modes_golden.exe --verify generated\avm_intra_modes_golden.h
# RESULT PASS: generated\avm_intra_modes_golden.h matches AVM v1.0.0 intra predictor output (388821 bytes, 100 cases)

build\tools\golden_gen\Release\avm_intra_modes_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 381211
```

## Test evidence (committed)

- Test: `tests/intra_modes_gpu_test.cpp`, CTest name `intra_modes_gpu`.
- RED evidence before `HighbdIntraPredictor` / `IntraPredictorMode` existed:

```
intra_modes_gpu_test.cpp(45,18): error C2039: 'HighbdIntraPredictor': is not a member of 'av2vk::VulkanCompute'
intra_modes_gpu_test.cpp(46,32): error C2039: 'IntraPredictorMode': is not a member of 'av2vk'
```

- GREEN evidence (2026-12-27), final lines:

```
case=smooth_h_64x8 mode=3 64x8 expected[0]=2656 got[0]=2656 mismatches=0 OK
case=paeth_4x64 mode=0 4x64 expected[0]=2595 got[0]=2595 mismatches=0 OK
case=smooth_4x64 mode=1 4x64 expected[0]=2415 got[0]=2415 mismatches=0 OK
case=smooth_v_4x64 mode=2 4x64 expected[0]=2583 got[0]=2583 mismatches=0 OK
case=smooth_h_4x64 mode=3 4x64 expected[0]=2247 got[0]=2247 mismatches=0 OK
case=paeth_64x4 mode=0 64x4 expected[0]=171 got[0]=171 mismatches=0 OK
case=smooth_64x4 mode=1 64x4 expected[0]=1735 got[0]=1735 mismatches=0 OK
case=smooth_v_64x4 mode=2 64x4 expected[0]=3289 got[0]=3289 mismatches=0 OK
case=smooth_h_64x4 mode=3 64x4 expected[0]=180 got[0]=180 mismatches=0 OK
intra_modes_gpu_test PASS (100 cases, bit-exact with AVM v1.0.0 intra predictors)
```

- Full suite: `100% tests passed, 0 tests failed out of 39`, `Total Test time (real) = 13.56 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Modes ported so far: DC (`HighbdDcPredictor`) plus Paeth, Smooth, Smooth-V, Smooth-H (`HighbdIntraPredictor`). Directional modes, CFL, DIP, IBP and the intra mode search remain.
- The bit depth parameter is not part of these four predictors because AVM ignores it (`(void)bd`); golden uses 12-bit-valued edges.
- Each call creates/destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously. Correctness-first Phase 1 only.
- No performance measurement yet.
