# Filtered directional intra prediction (`HighbdDrIntraPredictor`) on Vulkan (2026-12-28)

- **Status:** GREEN. The project now matches AVM v1.0.0's high-level `av2_build_intra_predictors_high_default` for directional prediction, including AVM's angle-to-derivative mapping, intra edge filtering, corner filtering, `V_PRED`/`H_PRED`, luma IDIF and chroma plain prediction. All 14 AVM golden cases match bit-exactly on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` (the public AVM oracle used by the golden generator)
  - `av2/common/reconintra.c:1454-1468` directional edge-availability overrides for `need_above`, `need_left`, `need_above_left`
  - `av2/common/reconintra.c:1597-1613` edge filtering and corner filtering order
  - `av2/common/reconintra.c:958-995` `intra_edge_filter_strength`
  - `av2/common/reconintra.c:997-1018` `av2_filter_intra_edge_high_c` (kernel rows `{0,4,8,4,0}`, `{0,5,6,5,0}`, `{2,4,4,4,2}`, `(sum + 8) >> 4`)
  - `av2/common/reconintra.c:1020-1028` `filter_intra_edge_corner_high` (kernel `{5, 6, 5}`, `(sum + 8) >> 4`, top-left written for both edges)
  - `av2/common/reconintra.c:1616` `highbd_dr_predictor_idif` (luma, plane 0) and `:1620` `highbd_dr_predictor` (chroma)
  - `av2/common/reconintra.h:189-213` `av2_get_dx` / `av2_get_dy`; `av2/common/av2_common_int.h:5482` `dr_intra_derivative[90]`
  - `av2/common/reconintra.h:275-289` `POWER_DR_INTERP_FILTER = 7` and `av2_dr_interp_filter[32][4]`
  - `avm_ports/mem.h:43` `ROUND_POWER_OF_TWO`; `avm_dsp/avm_dsp_common.h:84` `clip_pixel_highbd`
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l2_gpurt/include/av2vk/vk_compute.h` / `src/l2_gpurt/vk_compute.cpp`:
    - `VulkanCompute::HighbdDirectionalPredictor` gained optional arguments `int edge_filter_above = 0`, `int edge_filter_left = 0`, `bool filter_corner = false`. Its push constants grew from 32 to 44 bytes (three new ints). Zones 0 (vertical, angle 90) and 4 (horizontal, angle 180) were added alongside zones 1/2/3. Existing callers using the default filter values still pass the 13 raw golden cases.
    - New `VulkanCompute::HighbdDrIntraPredictor(int angle, bool use_idif, bool disable_edge_filter, int filter_type, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int dst_stride, int bit_depth, std::vector<uint16_t> *dst)`.
      - `angle` is 1..269. Mapping: 90 -> zone 0; 180 -> zone 4; 0<angle<90 -> zone 1, `dx=dr_intra_derivative[angle]`, `dy=1`; 90<angle<180 -> zone 2, `dx=dr_intra_derivative[180-angle]`, `dy=dr_intra_derivative[angle-90]`; 180<angle<270 -> zone 3, `dx=1`, `dy=dr_intra_derivative[270-angle]`.
      - `filter_type` is 0 or 1 (AVM `get_filt_type()` result). If `disable_edge_filter` is false and angle is not 90/180, strength is computed with the ported `intra_edge_filter_strength` (same block-size and angle-delta cases); corner filtering is enabled only for zone 2 with `width + height >= 24`.
      - Calls the same `dr_prediction.comp` shader. The shader copies the edge buffers into private storage, applies the 5/6/5 corner filter first, then the edge filter over the same ranges as AVM (`w+h+1` samples for zone 1/3, `w+1` above and `h+1` left for zone 2), and finally runs the selected predictor.
  - Shader: `shaders/dr_prediction.comp` (updated; now includes `EK[15]` = AVM edge filter kernel rows, private edge arrays of 132 ints, zone 0/4 handling, and the IDIF filter table).
- **Golden generator (`tools/golden_gen/avm_dr_intra_golden.cpp`):**
  - Includes `av2/common/reconintra.h`, links `avm.lib` plus the reference link list, calls `av2_init_intra_predictors()` and the real `av2_build_intra_predictors_high_default` for each case. It constructs a minimal `MACROBLOCKD` (no smooth neighbors for `filter_type=0`, `SMOOTH_PRED`/`UV_SMOOTH_PRED` neighbors for `filter_type=1`) and a deterministic reference buffer with the project edge layout.
  - Output: `generated/avm_dr_intra_golden.h` (106,490 bytes, 14 cases), committed.
  - Cases: `v_4x4_bd8_luma`, `h_8x8_bd10_chroma`, `z1_a30_4x4_bd8_luma`, `z1_a67_16x16_bd10_luma_smooth`, `z1_a45_32x32_bd12_chroma`, `z1_a14_64x64_bd12_luma_nofilter`, `z2_a113_8x8_bd10_luma`, `z2_a135_32x32_bd8_chroma_smooth`, `z2_a157_64x64_bd12_luma`, `z2_a100_16x16_bd10_luma_nofilter`, `z3_a203_4x4_bd8_luma`, `z3_a225_16x16_bd10_chroma_smooth`, `z3_a250_32x32_bd12_luma`, `z3_a260_64x64_bd10_luma_nofilter`.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_dr_intra_golden.h bytes=106490 cases=14`
    - `--verify`: `RESULT PASS: generated/avm_dr_intra_golden.h matches AVM v1.0.0 filtered directional intra predictor output (106490 bytes, 14 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 104630`
  - Generator fix made while bringing the golden up: AVM shares one top-left sample between the above and left edges; the first generator version produced different `above[0]` and `left[0]` values, producing mismatches in the four cases that read the top-left through the left edge (`z2_a113_8x8_bd10_luma`, `z2_a100_16x16_bd10_luma_nofilter`, `z3_a203_4x4_bd8_luma`, `z3_a225_16x16_bd10_chroma_smooth`). Setting `left[0] = above[0]` fixed the oracle input; the GPU shader did not need a matching change for that issue.

## Test evidence (committed)

- Test: `tests/dr_intra_gpu_test.cpp`, CTest name `dr_intra_gpu`.
- RED evidence before `HighbdDrIntraPredictor` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dr_intra_gpu_test.cpp(38,18): error C2039: 'HighbdDrIntraPredictor': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\dr_intra_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=v_4x4_bd8_luma 4x4 angle=90 idif=1 disable_edge_filter=0 filter_type=0 bd=8 expected[0]=114 got[0]=114 expected[15]=153 got[15]=153 mismatches=0 OK
case=h_8x8_bd10_chroma 8x8 angle=180 idif=0 disable_edge_filter=0 filter_type=0 bd=10 expected[0]=139 got[0]=139 expected[63]=342 got[63]=342 mismatches=0 OK
case=z1_a30_4x4_bd8_luma 4x4 angle=30 idif=1 disable_edge_filter=0 filter_type=0 bd=8 expected[0]=144 got[0]=144 expected[15]=208 got[15]=208 mismatches=0 OK
case=z1_a67_16x16_bd10_luma_smooth 16x16 angle=67 idif=1 disable_edge_filter=0 filter_type=1 bd=10 expected[0]=128 got[0]=128 expected[255]=395 got[255]=395 mismatches=0 OK
case=z1_a45_32x32_bd12_chroma 32x32 angle=45 idif=0 disable_edge_filter=0 filter_type=0 bd=12 expected[0]=139 got[0]=139 expected[1023]=939 got[1023]=939 mismatches=0 OK
case=z1_a14_64x64_bd12_luma_nofilter 64x64 angle=14 idif=1 disable_edge_filter=1 filter_type=0 bd=12 expected[0]=209 got[0]=209 expected[4095]=1791 got[4095]=1791 mismatches=0 OK
case=z2_a113_8x8_bd10_luma 8x8 angle=113 idif=1 disable_edge_filter=0 filter_type=0 bd=10 expected[0]=138 got[0]=138 expected[63]=196 got[63]=196 mismatches=0 OK
case=z2_a135_32x32_bd8_chroma_smooth 32x32 angle=135 idif=0 disable_edge_filter=0 filter_type=1 bd=8 expected[0]=152 got[0]=152 expected[1023]=152 got[1023]=152 mismatches=0 OK
case=z2_a157_64x64_bd12_luma 64x64 angle=157 idif=1 disable_edge_filter=0 filter_type=0 bd=12 expected[0]=170 got[0]=170 expected[4095]=1306 got[4095]=1306 mismatches=0 OK
case=z2_a100_16x16_bd10_luma_nofilter 16x16 angle=100 idif=1 disable_edge_filter=1 filter_type=0 bd=10 expected[0]=160 got[0]=160 expected[255]=325 got[255]=325 mismatches=0 OK
case=z3_a203_4x4_bd8_luma 4x4 angle=203 idif=1 disable_edge_filter=0 filter_type=0 bd=8 expected[0]=199 got[0]=199 expected[15]=62 got[15]=62 mismatches=0 OK
case=z3_a225_16x16_bd10_chroma_smooth 16x16 angle=225 idif=0 disable_edge_filter=0 filter_type=1 bd=10 expected[0]=221 got[0]=221 expected[255]=54 got[255]=54 mismatches=0 OK
case=z3_a250_32x32_bd12_luma 32x32 angle=250 idif=1 disable_edge_filter=0 filter_type=0 bd=12 expected[0]=291 got[0]=291 expected[1023]=2012 got[1023]=2012 mismatches=0 OK
case=z3_a260_64x64_bd10_luma_nofilter 64x64 angle=260 idif=1 disable_edge_filter=1 filter_type=0 bd=10 expected[0]=388 got[0]=388 expected[4095]=814 got[4095]=814 mismatches=0 OK
dr_intra_gpu_test PASS (14 cases, bit-exact with AVM v1.0.0 filtered directional intra predictor)
```

- The earlier 13-case raw directional golden (`dr_prediction_gpu`, commit `a9bfecb`) still passes with the updated shader and default filter arguments.
- Full suite: `100% tests passed, 0 tests failed out of 109`, `Total Test time (real) = 20.68 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=18 functions=139 unique_names=129`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,010.26 ms; report 462,275 bytes.

## Limits and next steps

- `mrl_index` is fixed at 0; multi-reference-line indexing is not implemented.
- AVM's `mode_to_angle_map`, `angle_delta`, and `wide_angle_mapping` are not yet exposed; callers pass the final prediction angle directly.
- The filtered predictor is a standalone `VulkanCompute` primitive; it is not yet wired into `IntraPredictorMode`, the mode search, or the frame loop.
