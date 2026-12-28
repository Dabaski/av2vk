# Directional intra prediction zones 1/2/3 (with and without IDIF) on Vulkan (2026-12-28)

- **Status:** GREEN. The project has Vulkan implementations of the AVM v1.0.0 directional intra predictors for zones 1, 2 and 3, both the plain interpolators and the IDIF 4-tap filter variants. All 13 AVM golden cases match bit-exactly on the RTX 3090 (`mrl_index = 0`, sizes from 4x4 through 64x64, bit depths 8/10/12).
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/reconintra.c:526` `av2_highbd_dr_prediction_z1_c`
  - `av2/common/reconintra.c:566` `av2_highbd_dr_prediction_z2_c`
  - `av2/common/reconintra.c:606` `av2_highbd_dr_prediction_z3_c`
  - `av2/common/reconintra.c:639` `av2_highbd_dr_prediction_z1_idif_c`
  - `av2/common/reconintra.c:693` `av2_highbd_dr_prediction_z2_idif_c`
  - `av2/common/reconintra.c:758` `av2_highbd_dr_prediction_z3_idif_c`
  - `av2/common/reconintra.c:804-846` `highbd_dr_predictor_idif`: fills the IDIF edge buffers (`above[max_base+1..2] = above[max_base]`, `left[max_base+1..2] = left[max_base]`, and for zone 2 `above[bw] = above[bw-1]`, `left[bh] = left[bh-1]`).
  - `av2/common/reconintra.h:275-289`: `POWER_DR_INTERP_FILTER = 7` and `av2_dr_interp_filter[32][4]` (all 128 filter taps are embedded in the shader).
  - `avm_ports/mem.h:43` `ROUND_POWER_OF_TWO(value, n)` and `avm_dsp/avm_dsp_common.h:84` `clip_pixel_highbd`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`:
    `bool VulkanCompute::HighbdDirectionalPredictor(int zone, bool use_idif, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int dst_stride, int dx, int dy, int bit_depth, std::vector<uint16_t> *dst)`.
  - Shader: `shaders/dr_prediction.comp`, GLSL compute, one invocation, three storage buffers (`above`, `left`, `dst`), 32-byte push constants `{width, height, zone, use_idif, dx, dy, dst_stride, bit_depth}`.
  - Edge layout matches `HighbdIntraPredictor`: `above_ext[0] = top-left`, `above_ext[1+i] = AVM above[i]`; `left_ext[0] = top-left`, `left_ext[1+i] = AVM left[i]`. Both vectors must hold at least `width + height + 3` samples.
  - Validation: `zone` in `{1, 2, 3}`, `bit_depth` in `{8, 10, 12}`, `width > 0`, `height > 0`, `dst_stride >= width`, `dx > 0`, `dy > 0`; zone 1 requires `dy == 1`; zone 3 requires `dx == 1`; `dst` non-null. The active `width x height` pixels are overwritten and destination padding is preserved.
  - The shader reproduces AVM's integer arithmetic: plain zones use `ROUND_POWER_OF_TWO(val, 5)`; IDIF zones use `av2_dr_interp_filter` with `ROUND_POWER_OF_TWO(val, 7)` followed by `clip_pixel_highbd`. Negative and out-of-range edge indexes are handled exactly as AVM's IDIF wrapper pads them for `mrl_index = 0`.
- **Golden generator (`tools/golden_gen/avm_dr_prediction_golden.cpp`):**
  - Includes declarations for all six AVM functions, links `avm.lib` plus the reference link list, and calls the real AVM function selected by `zone` and `idif`.
  - Output: `generated/avm_dr_prediction_golden.h` (80,416 bytes, 13 cases), committed.
  - Cases: zone 1 (`z1_4x4_dx14_nonidif`, `z1_8x8_dx64_nonidif`, `z1_16x16_dx409_nonidif`, `z1_16x16_dx14_idif`, `z1_32x32_dx64_idif`, `z1_64x64_dx32_idif`); zone 2 (`z2_4x4_dx32_dy32_nonidif`, `z2_16x16_dx64_dy32_nonidif`, `z2_16x16_dx32_dy64_idif`, `z2_32x32_dx64_dy64_idif`); zone 3 (`z3_8x4_dy14_nonidif`, `z3_32x32_dy64_idif`, `z3_64x64_dy32_idif`). Edges are deterministic LCG-range patterns; bit depths are 8/10/12.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_dr_prediction_golden.h bytes=80416 cases=13`
    - `--verify`: `RESULT PASS: generated\avm_dr_prediction_golden.h matches AVM v1.0.0 directional predictor output (80416 bytes, 13 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 78925`
  - Generator fixes made while bringing the golden up: the first version fed `above[0]` as the first top pixel instead of treating index 0 as top-left (one-sample offset), and the second applied zone-2 IDIF end padding (`above[w] = above[w-1]`, `left[h] = left[h-1]`) to every zone. Both were generator bugs; the committed generator pads only the entries read by the selected zone and uses the project edge layout.

## Test evidence (committed)

- Test: `tests/dr_prediction_gpu_test.cpp`, CTest name `dr_prediction_gpu`.
- RED evidence before `HighbdDirectionalPredictor` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dr_prediction_gpu_test.cpp(37,18): error C2039: 'HighbdDirectionalPredictor': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\dr_prediction_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=z1_4x4_dx14_nonidif 4x4 zone=1 idif=0 dx=14 dy=1 bd=8 expected[0]=27 got[0]=27 expected[15]=74 got[15]=74 mismatches=0 OK
case=z1_8x8_dx64_nonidif 8x8 zone=1 idif=0 dx=64 dy=1 bd=10 expected[0]=49 got[0]=49 expected[63]=231 got[63]=231 mismatches=0 OK
case=z1_16x16_dx409_nonidif 16x16 zone=1 idif=0 dx=409 dy=1 bd=12 expected[0]=133 got[0]=133 expected[255]=453 got[255]=453 mismatches=0 OK
case=z1_16x16_dx14_idif 16x16 zone=1 idif=1 dx=14 dy=1 bd=10 expected[0]=57 got[0]=57 expected[255]=295 got[255]=295 mismatches=0 OK
case=z1_32x32_dx64_idif 32x32 zone=1 idif=1 dx=64 dy=1 bd=8 expected[0]=79 got[0]=79 expected[1023]=117 got[1023]=117 mismatches=0 OK
case=z1_64x64_dx32_idif 64x64 zone=1 idif=1 dx=32 dy=1 bd=12 expected[0]=79 got[0]=79 expected[4095]=1307 got[4095]=1307 mismatches=0 OK
case=z2_4x4_dx32_dy32_nonidif 4x4 zone=2 idif=0 dx=32 dy=32 bd=8 expected[0]=68 got[0]=68 expected[15]=87 got[15]=87 mismatches=0 OK
case=z2_16x16_dx64_dy32_nonidif 16x16 zone=2 idif=0 dx=64 dy=32 bd=12 expected[0]=67 got[0]=67 expected[255]=67 got[255]=67 mismatches=0 OK
case=z2_16x16_dx32_dy64_idif 16x16 zone=2 idif=1 dx=32 dy=64 bd=10 expected[0]=76 got[0]=76 expected[255]=175 got[255]=175 mismatches=0 OK
case=z2_32x32_dx64_dy64_idif 32x32 zone=2 idif=1 dx=64 dy=64 bd=8 expected[0]=73 got[0]=73 expected[1023]=73 got[1023]=73 mismatches=0 OK
case=z3_8x4_dy14_nonidif 8x4 zone=3 idif=0 dx=1 dy=14 bd=10 expected[0]=121 got[0]=121 expected[31]=253 got[31]=253 mismatches=0 OK
case=z3_32x32_dy64_idif 32x32 zone=3 idif=1 dx=1 dy=64 bd=10 expected[0]=148 got[0]=148 expected[1023]=922 got[1023]=922 mismatches=0 OK
case=z3_64x64_dy32_idif 64x64 zone=3 idif=1 dx=1 dy=32 bd=12 expected[0]=140 got[0]=140 expected[4095]=2880 got[4095]=2880 mismatches=0 OK
dr_prediction_gpu_test PASS (13 cases, bit-exact with AVM v1.0.0 directional predictors)
```

- Full suite: `100% tests passed, 0 tests failed out of 106`, `Total Test time (real) = 19.50 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=18 functions=137 unique_names=127`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,815.23 ms; report 462,208 bytes.

## Limits and next steps

- `mrl_index` is fixed at 0; multi-reference-line edge indexing is not yet supported.
- The caller supplies `dx`/`dy`; AVM's mode-to-angle mapping, wide-angle mapping, and intra edge filtering (`av2_filter_intra_edge_high`, `intra_edge_filter_strength`) are not yet ported.
- The predictors are standalone `VulkanCompute` primitives; they are not yet wired into `HighbdIntraPredictor`'s mode enum or the frame loop.
