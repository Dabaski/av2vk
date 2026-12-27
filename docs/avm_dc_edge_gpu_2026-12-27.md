# Availability-aware DC intra predictors on Vulkan: `dc_128`, `dc_left`, `dc_top` (2026-12-27)

- **Status:** GREEN, all 125 AVM golden cases matched bit-exactly on the RTX 3090 with destination padding preserved.
- **Purpose:** these are the boundary predictors AVM selects when a block has no top and/or no left neighbour. They are prerequisites for a frame-level raster-order intra loop.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/intrapred.c:382` `highbd_dc_128_predictor`: fills `128 << (bd - 8)` over the block.
  - `avm_dsp/intrapred.c:396` `highbd_dc_left_predictor`: `expected_dc = (sum(left[0..bh-1]) + (bh >> 1)) / bh`, fills the block.
  - `avm_dsp/intrapred.c:410` `highbd_dc_top_predictor`: `expected_dc = (sum(above[0..bw-1]) + (bw >> 1)) / bw`, fills the block.
  - Macros at `avm_dsp/intrapred.c:802-860` generate `avm_highbd_dc_128_predictor_<W>x<H>_c`, `avm_highbd_dc_left_predictor_<W>x<H>_c`, `avm_highbd_dc_top_predictor_<W>x<H>_c` for all 25 sizes.
  - Availability selection in AVM: `av2/common/reconintra.c:340-343` `dc_pred_high[have_left][have_top]`: `[0][0] = highbd_dc_128`, `[0][1] = highbd_dc_top`, `[1][0] = highbd_dc_left`, `[1][1] = highbd_dc` (the square predictor in `HighbdDcPredictor`).
  - Artifact license: BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `av2vk::IntraPredictorMode` gained `kDc128 = 4`, `kDcLeft = 5`, `kDcTop = 6` in `src/l2_gpurt/include/av2vk/vk_compute.h`.
  - `VulkanCompute::HighbdIntraPredictor(..., std::vector<uint16_t> *dst, int bit_depth = 12)` now takes a trailing `bit_depth` (validated to 8/10/12; used only by `kDc128`). Existing callers keep the default.
  - `shaders/intra_modes.comp` added modes 4/5/6; push constants grew from 16 to 20 bytes (`width, height, mode, dst_stride, bit_depth`). Modes 4-6 fill only the active `width x height` region; padding is preserved.
  - Same edge layout as the other modes: `above_ext[1..width] = above`, `left_ext[1..height] = left`.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_dc_edge_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM functions for every size.
- Output: `generated/avm_dc_edge_golden.h` (8,854 bytes, 125 cases), committed. Each case stores mode, bit depth, width, height, dst stride, seed, and AVM's constant expected output value. The generator verifies AVM's output is constant across the active block and that padding stays untouched.
- Cases: `dc_128` for all 25 sizes x bit depths 8/10/12 (75 cases); `dc_left` for all 25 sizes at bd 12 (25); `dc_top` for all 25 sizes at bd 12 (25). `dc_left`/`dc_top` ignore `bd` in AVM.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_dc_edge_golden.exe --write generated\avm_dc_edge_golden.h
# WROTE generated\avm_dc_edge_golden.h bytes=8854 cases=125

build\tools\golden_gen\Release\avm_dc_edge_golden.exe --verify generated\avm_dc_edge_golden.h
# RESULT PASS: generated\avm_dc_edge_golden.h matches AVM v1.0.0 DC edge predictor output (8854 bytes, 125 cases)

build\tools\golden_gen\Release\avm_dc_edge_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 919
```

## Test evidence (committed)

- Test: `tests/dc_edge_gpu_test.cpp`, CTest name `dc_edge_gpu`.
- RED evidence before `HighbdIntraPredictor` accepted the bit-depth argument:

```
dc_edge_gpu_test.cpp(43,18): error C2660: 'av2vk::VulkanCompute::HighbdIntraPredictor': function does not take 8 arguments
```

- GREEN evidence (2026-12-27), sample lines:

```
case=dc_128_4x4_bd8 mode=4 bd=8 4x4 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_16x16_bd8 mode=4 bd=8 16x16 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_64x64_bd8 mode=4 bd=8 64x64 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_8x4_bd8 mode=4 bd=8 8x4 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_16x8_bd8 mode=4 bd=8 16x8 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_32x16_bd8 mode=4 bd=8 32x16 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_64x32_bd8 mode=4 bd=8 64x32 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_16x4_bd8 mode=4 bd=8 16x4 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_32x8_bd8 mode=4 bd=8 32x8 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_64x16_bd8 mode=4 bd=8 64x16 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_32x4_bd8 mode=4 bd=8 32x4 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_64x8_bd8 mode=4 bd=8 64x8 expected=128 got[0]=128 mismatches=0 OK
case=dc_128_64x4_bd8 mode=4 bd=8 64x4 expected=128 got[0]=128 mismatches=0 OK
dc_edge_gpu_test PASS (125 cases, bit-exact with AVM v1.0.0 dc_128/dc_left/dc_top)
```

The test prints only every 10th passing case plus all failures; all 125 cases passed. The existing `intra_modes_gpu` test (100 cases) still passes.

- Full suite: `100% tests passed, 0 tests failed out of 54`, `Total Test time (real) = 16.41 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only the constant DC-family boundary modes are added; other availability-aware predictors (e.g., IBP) and directional modes remain.
- These modes are building blocks for a frame-level raster block loop, which does not exist yet.
- No performance measurement yet.
