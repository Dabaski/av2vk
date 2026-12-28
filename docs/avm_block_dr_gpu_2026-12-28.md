# Compositional directional intra block encoder (`l6_pipeline` `EncodeIntraBlockDr`) (2026-12-28)

- **Status:** GREEN. The filtered directional predictor is now wired through a composed block encode path (prediction -> residual -> FDCT -> quantization -> IDCT reconstruction). All 4 AVM-composed golden cases match bit-exactly on the RTX 3090, covering 8x8 chroma/plain adaptive, 16x16 luma/IDIF non-adaptive, 32x32 luma/IDIF non-adaptive, and 64x64 luma/IDIF adaptive with filter type 1.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `struct IntraBlockDrResult { int width; int height; std::vector<uint16_t> prediction; std::vector<int32_t> coeff; std::vector<int32_t> qcoeff; std::vector<int32_t> dqcoeff; uint16_t eob; std::vector<uint16_t> recon; };`
  - `bool EncodeIntraBlockDr(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int angle, bool use_idif, bool disable_edge_filter, int filter_type, const IntraBlock4x4Params &params, IntraBlockDrResult *result)`.
  - Supports square block sizes 4, 8, 16, 32, 64. `above_ext`/`left_ext` use the project edge layout (`[0]` top-left, `[1+i]` AVM edge sample `i`) and must hold at least `width + height + 3` samples. `angle` is 1..269; `filter_type` is 0 or 1.
  - `params.scan` must hold at least `ncoeff` entries (`area` for 4/8/16/32, 1024 for 64). `params.lossless` is accepted only for width 4 (FWHT/IWHT4x4).
  - Prediction calls `HighbdDrIntraPredictor` (AVM filtered prediction with corner/edge filtering, luma IDIF or chroma plain, V/H at 90/180). Forward/inverse transforms use `Fdct4x4`/`HighbdFwht4x4`/`HighbdIdct4x4Add`/`HighbdIwht4x4` for 4x4, `HighbdFdct8x8`/`HighbdIdct8x8Add` for 8x8, and `HighbdFdct16x16/32x32/64x64` with the corresponding inverse methods for 16/32/64.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  1. `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` (directional prediction with edge/corner filtering).
  2. residual `src - pred` as int16.
  3. 8x8: `avm_highbd_fdct8x8_c`; 16x16/32x32/64x64: `fwd_txfm_c` DCT_DCT (`fwd_txfm_c` at `av2/encoder/hybrid_fwd_txfm.c:948`). TX_64X64 keeps the first 1,024 packed low-frequency coefficients.
  4. `avm_highbd_quantize_b_c` or `avm_highbd_quantize_b_adaptive_c` with AVM `default_scan_8x8`/`default_scan_16x16`/`default_scan_32x32` (TX_64X64 uses the TX_32X32 scan).
  5. `inv_txfm_c` TX_8X8/16X16/32X32/64X64 DCT_DCT non-lossless add (`av2/common/idct.c:643`) on the prediction.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_block_dr_golden.cpp`):**
  - Includes `av2/common/reconintra.h`, links `avm.lib` plus the reference link list, calls real `av2_build_intra_predictors_high_default` with a minimal `MACROBLOCKD`, then calls the real AVM transforms, quantizer and inverse transform. It verifies that AVM TX_64X64 forward coefficients `[1024..4095]` are zero.
  - Output: `generated/avm_block_dr_golden.h` (123,602 bytes, 4 cases), committed.
  - Cases:
    - `block8x8_bd10_angle113_chroma_adaptive`: 8x8, angle 113, `use_idif=0`, adaptive, bd10, ncoeff 64, eob 64, pred[0]=219, recon[63]=383.
    - `block16x16_bd10_angle135_luma_nonadaptive`: 16x16, angle 135, `use_idif=1`, non-adaptive, bd10, ncoeff 256, eob 256, pred[0]=238, recon[255]=695.
    - `block32x32_bd8_angle45_luma_nonadaptive`: 32x32, angle 45, `use_idif=1`, non-adaptive, bd8, ncoeff 1024, eob 1024, pred[0]=157, recon[1023]=255.
    - `block64x64_bd12_angle225_luma_adaptive`: 64x64, angle 225, `use_idif=1`, `filter_type=1`, adaptive, bd12, ncoeff 1024, eob 559, pred[0]=293, recon[4095]=2405.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_block_dr_golden.h bytes=123602 cases=4`
    - `--verify`: `RESULT PASS: generated\avm_block_dr_golden.h matches AVM v1.0.0 directional block composition output (123602 bytes, 4 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 122224`

## Test evidence (committed)

- Test: `tests/block_dr_gpu_test.cpp`, CTest name `block_dr_gpu`.
- RED evidence before `IntraBlockDrResult` / `EncodeIntraBlockDr` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_dr_gpu_test.cpp(144,12): error C2039: 'IntraBlockDrResult': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_dr_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_dr_gpu_test.cpp(144,12): error C2065: 'IntraBlockDrResult': undeclared identifier [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_dr_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_dr_gpu_test.cpp(144,31): error C2146: syntax error: missing ';' before identifier 'r' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_dr_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=block8x8_bd10_angle113_chroma_adaptive 8x8 angle=113 idif=0 filter_type=0 bd=10 adaptive=1 ncoeff=64 expected_eob=64 got_eob=64 pred[0]=219/219 recon[63]=383/383 mismatches=0 OK
case=block16x16_bd10_angle135_luma_nonadaptive 16x16 angle=135 idif=1 filter_type=0 bd=10 adaptive=0 ncoeff=256 expected_eob=256 got_eob=256 pred[0]=238/238 recon[255]=695/695 mismatches=0 OK
case=block32x32_bd8_angle45_luma_nonadaptive 32x32 angle=45 idif=1 filter_type=0 bd=8 adaptive=0 ncoeff=1024 expected_eob=1024 got_eob=1024 pred[0]=157/157 recon[1023]=255/255 mismatches=0 OK
case=block64x64_bd12_angle225_luma_adaptive 64x64 angle=225 idif=1 filter_type=1 bd=12 adaptive=1 ncoeff=1024 expected_eob=559 got_eob=559 pred[0]=293/293 recon[4095]=2405/2405 mismatches=0 OK
block_dr_gpu_test PASS (4 cases, bit-exact with AVM v1.0.0 directional block composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 113`, `Total Test time (real) = 21.17 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=146 unique_names=134`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,957.19 ms; report 462,399 bytes.

## Limits and next steps

- Only square blocks 4/8/16/32/64; rectangular blocks are not supported by this entry point.
- `mrl_index` is fixed at 0; AVM mode-to-angle mapping, wide-angle mapping, and edge-filtering availability/IBP decisions remain outside this API (the caller supplies the final angle and filter type).
- The path is not yet selected by `EncodeIntraFrameDc` or a mode search; it is a composed primitive for directional intra coding.
