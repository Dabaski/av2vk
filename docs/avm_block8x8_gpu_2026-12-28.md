# 8x8 composed intra encode path on Vulkan (`l6_pipeline` `EncodeIntraBlock8x8`) (2026-12-28)

- **Status:** GREEN. The project can encode one 8x8 intra block through Vulkan (DC 8x8 prediction -> residual -> FDCT8x8 -> quantization -> IDCT8x8 reconstruction) and match an AVM v1.0.0 CPU composition bit-exactly on all 6 golden cases.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `struct IntraBlock8x8Result { prediction, coeff, qcoeff, dqcoeff, eob, recon }` (each vector has 64 entries).
  - `bool EncodeIntraBlock8x8(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above, const std::vector<uint16_t> &left, const IntraBlock4x4Params &params, IntraBlock8x8Result *result)`.
  - Stages: `HighbdIntraPredictor` (8x8, `params.predictor_mode`, default `kDc`), residual `src - pred`, `HighbdFdct8x8`, `HighbdQuantizeB` with `n_coeffs = 64` and `params.adaptive_quant`, then `HighbdIdct8x8Add` starting from the prediction.
  - Requirements: `src.size() >= 64`, `above.size() >= 8`, `left.size() >= 8`, `params.scan.size() >= 64`, `params.lossless == false`. Returns false otherwise (no 8x8 lossless IWHT exists in the port; Smooth modes need extra edge samples and are not supported by this 8-sample-edge entry point).
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  1. `avm_highbd_dc_predictor_8x8_c` (`avm_dsp/intrapred.c`, square DC)
  2. residual `src - pred` as int16
  3. `avm_highbd_fdct8x8_c` (`avm_dsp/fwd_txfm.c:141`)
  4. `avm_highbd_quantize_b_c` or `avm_highbd_quantize_b_adaptive_c` (`avm_dsp/quantize.c`), `n_coeffs = 64`, scan = `default_scan_8x8` (`av2/common/scan.c:295`)
  5. `inv_txfm_c` (`av2/common/idct.c:643`) with `TX_8X8` `DCT_DCT`, `lossless = 0`, add+clip into the prediction
- **Default 8x8 scan:** `av2/common/scan.c:295` `default_scan_8x8[64]`, emitted as `kBlock8x8Scan` in the golden header.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_block8x8_golden.cpp`.
- Includes AVM's `avm_dsp/txfm_common.h`, links `build/avm_ref/Release/avm.lib` plus the reference link list, calls the real AVM functions above, and emits full input/intermediate/expected arrays.
- Output: `generated/avm_block8x8_golden.h` (19,004 bytes, 6 cases), committed.
- Cases:
  - `rand_bd8_log0` (bd 8, non-adaptive, eob 64, coeff[0] -1056)
  - `rand_bd10_log0` (bd 10, non-adaptive, eob 64, coeff[0] -4640)
  - `rand_bd12_log0` (bd 12, non-adaptive, eob 64, coeff[0] 17888)
  - `rand_bd10_log1` (bd 10, log_scale 1, eob 64, coeff[0] 4576)
  - `rand_bd10_adaptive` (bd 10, adaptive quantization, eob 64, coeff[0] -5664)
  - `zero_residual_bd10` (eob 0, coeff[0] 0)
- Commands and measured output:

```powershell
build\tools\golden_gen\Release\avm_block8x8_golden.exe --write generated\avm_block8x8_golden.h
# WROTE generated\avm_block8x8_golden.h bytes=19004 cases=6

build\tools\golden_gen\Release\avm_block8x8_golden.exe --verify generated\avm_block8x8_golden.h
# RESULT PASS: generated\avm_block8x8_golden.h matches AVM v1.0.0 8x8 block composition output (19004 bytes, 6 cases)

build\tools\golden_gen\Release\avm_block8x8_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 17331
```

## Test evidence (committed)

- Test: `tests/block8x8_gpu_test.cpp`, CTest name `block8x8_gpu`.
- RED evidence before the types existed:

```
block8x8_gpu_test.cpp(50,12): error C2039: 'IntraBlock8x8Result': is not a member of 'av2vk'
block8x8_gpu_test.cpp(50,12): error C2065: 'IntraBlock8x8Result': undeclared identifier
```

- GREEN evidence (2026-12-28):

```
case=rand_bd8_log0 bd=8 log_scale=0 adaptive=0 expected_eob=64 got_eob=64 pred[0]=141/141 recon[63]=247/247 mismatches=0 OK
case=rand_bd10_log0 bd=10 log_scale=0 adaptive=0 expected_eob=64 got_eob=64 pred[0]=524/524 recon[63]=566/566 mismatches=0 OK
case=rand_bd12_log0 bd=12 log_scale=0 adaptive=0 expected_eob=64 got_eob=64 pred[0]=1755/1755 recon[63]=4095/4095 mismatches=0 OK
case=rand_bd10_log1 bd=10 log_scale=1 adaptive=0 expected_eob=64 got_eob=64 pred[0]=426/426 recon[63]=1023/1023 mismatches=0 OK
case=rand_bd10_adaptive bd=10 log_scale=0 adaptive=1 expected_eob=64 got_eob=64 pred[0]=633/633 recon[63]=211/211 mismatches=0 OK
case=zero_residual_bd10 bd=10 log_scale=0 adaptive=0 expected_eob=0 got_eob=0 pred[0]=456/456 recon[63]=456/456 mismatches=0 OK
block8x8_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 8x8 composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 70`, `Total Test time (real) = 16.82 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- 8x8 block encode only; the frame-level loop (`EncodeIntraFrameDc4x4`) is still 4x4.
- Only `TX_8X8` `DCT_DCT` non-lossless inverse and forward are used; no 8x8 lossless IWHT and no other transform types.
- Each stage still creates/destroys Vulkan resources and waits synchronously (Phase 1).
- No bitstream emission from this path yet.
