# IDTX selectable in composed intra block paths (`l6_pipeline` `IntraTransformType::kIdtx`) (2026-12-28)

- **Status:** GREEN. The composed 4x4, 8x8, 16x16 and 32x32 intra block paths (and the composed directional block path for sizes 4..32) now honor `IntraBlock4x4Params::transform_type = IntraTransformType::kIdtx`, using the AVM-parity IDTX forward/inverse Vulkan kernels added in round 39. All 4 AVM-composed IDTX block cases match bit-exactly for prediction, coefficients, qcoeff, dqcoeff, eob and reconstruction.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `enum class IntraTransformType : int32_t { kDctDct = 0, kIdtx = 1 };`
  - `IntraBlock4x4Params::transform_type` defaults to `kDctDct`.
  - `EncodeIntraBlock4x4`, `EncodeIntraBlock8x8`, `EncodeIntraBlock16x16`, `EncodeIntraBlock32x32` and `EncodeIntraBlockDr` use `HighbdIdtxForward` / `HighbdIdtxInverseAdd` when `transform_type == kIdtx` (non-lossless).
  - `EncodeIntraBlock64x64` rejects non-default transform types because AVM has no TX_64X64 IDTX kernel.
  - Lossless 4x4 uses FWHT as before; `lossless == true` combined with `kIdtx` is rejected.
  - `EncodeIntraFrameDc` forwards `params` unchanged, so callers can select IDTX for frame-loop block sizes 4/8/16/32.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  1. Square DC prediction: `avm_highbd_dc_predictor_4x4/8x8/16x16/32x32_c` (`avm_dsp/intrapred.c`).
  2. Residual `src - pred` as int16.
  3. `fwd_txfm_c` with `tx_type=IDTX`, `tx_size=TX_4X4/8X8/16X16/32X32` (`fwd_txfm_idtx_size4/8/16/32_c`, `av2/encoder/hybrid_fwd_txfm.c:363-453`, scale `128/181/256/362`).
  4. `avm_highbd_quantize_b_c` or `_adaptive_c` with AVM `default_scan_4x4`/`8x8`/`16x16`/`32x32`.
  5. `inv_txfm_c` with `tx_type=IDTX` (`inv_txfm_idtx_size4/8/16/32_c`, `av2/common/idct.c:207-277`) on the prediction.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_block_idtx_golden.cpp`):**
  - Links the pinned AVM library and calls the real DC predictors, `fwd_txfm_c`, quantizers and `inv_txfm_c` with `tx_type=IDTX`.
  - Output: `generated/avm_block_idtx_golden.h` (52,378 bytes, 4 cases), committed.
  - Cases:
    - `block4x4_bd8_idtx_nonadaptive`: 4x4, bd8, non-adaptive, eob 16, pred[0]=161, recon[15]=91.
    - `block8x8_bd10_idtx_adaptive`: 8x8, bd10, adaptive, eob 64, pred[0]=524, recon[63]=572.
    - `block16x16_bd12_idtx_nonadaptive`: 16x16, bd12, non-adaptive, eob 256, pred[0]=1747, recon[255]=306.
    - `block32x32_bd10_idtx_nonadaptive`: 32x32, bd10, non-adaptive, log_scale=1, eob 1024, pred[0]=482, recon[1023]=364.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_block_idtx_golden.h bytes=52378 cases=4`
    - `--verify`: `RESULT PASS: generated\avm_block_idtx_golden.h matches AVM v1.0.0 IDTX block composition output (52378 bytes, 4 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 51061`

## Test evidence (committed)

- Test: `tests/block_idtx_gpu_test.cpp`, CTest name `block_idtx_gpu`. It calls `EncodeIntraBlock4x4`, `EncodeIntraBlock8x8`, `EncodeIntraBlock16x16` or `EncodeIntraBlock32x32` with `params.transform_type = IntraTransformType::kIdtx` and compares prediction, coeff, qcoeff, dqcoeff, eob and recon.
- RED evidence before the round-40 `IntraBlock4x4Params::transform_type` field existed (test built against the previous commit):

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_idtx_gpu_test.cpp(149,12): error C2039: 'transform_type': is not a member of 'av2vk::IntraBlock4x4Params' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_idtx_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_idtx_gpu_test.cpp(149,36): error C2039: 'IntraTransformType': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_idtx_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\block_idtx_gpu_test.cpp(149,36): error C3083: 'IntraTransformType': the symbol to the left of a '::' must be a type [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\block_idtx_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=block4x4_bd8_idtx_nonadaptive 4x4 bd=8 adaptive=0 transform=IDTX expected_eob=16 got_eob=16 pred[0]=161/161 recon[15]=91/91 mismatches=0 OK
case=block8x8_bd10_idtx_adaptive 8x8 bd=10 adaptive=1 transform=IDTX expected_eob=64 got_eob=64 pred[0]=524/524 recon[63]=572/572 mismatches=0 OK
case=block16x16_bd12_idtx_nonadaptive 16x16 bd=12 adaptive=0 transform=IDTX expected_eob=256 got_eob=256 pred[0]=1747/1747 recon[255]=306/306 mismatches=0 OK
case=block32x32_bd10_idtx_nonadaptive 32x32 bd=10 adaptive=0 transform=IDTX expected_eob=1024 got_eob=1024 pred[0]=482/482 recon[1023]=364/364 mismatches=0 OK
block_idtx_gpu_test PASS (4 cases, bit-exact with AVM v1.0.0 IDTX block composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 119`, `Total Test time (real) = 22.03 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=149 unique_names=137`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,016.18 ms; report 462,474 bytes.

## Limits and next steps

- No IDTX for 64x64 (AVM has no TX_64X64 IDTX kernel); `EncodeIntraBlock64x64` rejects it.
- The frame loop still defaults to DC-family prediction and DCT_DCT unless the caller sets `transform_type = kIdtx`; no rate-distortion transform selection exists yet.
- IDTX does not support rectangular transform sizes in this API.
