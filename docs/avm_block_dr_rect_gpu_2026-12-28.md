# Rectangular directional IDTX composed block encode (`l6_pipeline` `EncodeIntraBlockDr`) (2026-12-28)

- **Status:** GREEN. `EncodeIntraBlockDr` now supports rectangular blocks when `params.transform_type == IntraTransformType::kIdtx`, with both dimensions in `{4, 8, 16, 32}`. All 4 AVM-composed rectangular cases match bit-exactly on the RTX 3090 (8x16, 16x8, 4x16, 16x4), including luma IDIF, chroma plain, edge filtering, adaptive/non-adaptive quantization and filter type 0.
- **Project implementation:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `EncodeIntraBlockDr` validation now accepts square sizes 4/8/16/32/64 as before, and additionally accepts rectangular `width != height` when both dimensions are in `{4,8,16,32}`, `params.transform_type == kIdtx`, and `params.lossless == false`.
  - Prediction uses `HighbdDrIntraPredictor` with the existing edge layout (width + height + 3 samples per edge, shared top-left, luma IDIF / chroma plain, edge/corner filtering disabled or enabled by arguments).
  - Forward/inverse transforms for rectangular blocks use `HighbdIdtxForward2D` / `HighbdIdtxInverseAdd2D` with `ncoeff = width * height`. Square blocks retain the existing square paths.
  - Quantization uses `HighbdQuantizeB` with the caller-provided scan of `ncoeff` entries; reconstruction uses `HighbdIdtxInverseAdd2D` on the prediction.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` (rectangular directional prediction, luma IDIF/chroma plain, edge/corner filtering).
  - `av2/encoder/hybrid_fwd_txfm.c:948` `fwd_txfm_c` with `tx_type=IDTX`, `tx_size=TX_8X16/TX_16X8/TX_4X16/TX_16X4`.
  - `av2/common/idct.c:643` `inv_txfm_c` with `tx_type=IDTX` and the same TX_SIZE.
  - AVM default rectangular scans: `default_scan_8x16`, `default_scan_16x8`, `default_scan_4x16`, `default_scan_16x4` (`av2/common/scan.c`).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_block_dr_rect_golden.cpp`):**
  - Calls real AVM `av2_init_intra_predictors()`, `av2_build_intra_predictors_high_default`, `fwd_txfm_c`, `avm_highbd_quantize_b_c`/`_adaptive_c` and `inv_txfm_c` with `tx_type=IDTX`.
  - Output: `generated/avm_block_dr_rect_golden.h` (20,436 bytes, 4 cases), committed. It exports `kBlockDrRectScan4x16`, `kBlockDrRectScan16x4`, `kBlockDrRectScan8x16` and `kBlockDrRectScan16x8`.
  - Cases:
    - `block8x16_bd10_angle45_luma_nonadaptive`: 8x16, angle 45, luma IDIF, bd10, non-adaptive; eob 128, pred[0]=237, recon[last]=427.
    - `block16x8_bd12_angle135_luma_nonadaptive`: 16x8, angle 135, luma IDIF, bd12, non-adaptive; eob 128, pred[0]=238, recon[last]=530.
    - `block4x16_bd8_angle203_luma_adaptive`: 4x16, angle 203, luma IDIF, bd8, adaptive; eob 64, pred[0]=52, recon[last]=114.
    - `block16x4_bd10_angle113_chroma_nonadaptive`: 16x4, angle 113, chroma plain, bd10, non-adaptive; eob 64, pred[0]=237, recon[last]=442.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_block_dr_rect_golden.h bytes=20436 cases=4`
    - `--verify`: `RESULT PASS: generated\avm_block_dr_rect_golden.h matches AVM v1.0.0 directional block composition output (20436 bytes, 4 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 18929`

## Test evidence (committed)

- Test: `tests/block_dr_rect_gpu_test.cpp`, CTest name `block_dr_rect_gpu`.
- RED evidence: the test compiled against the existing API and failed at runtime because `EncodeIntraBlockDr` rejected `width != height`:

```
FAIL: EncodeIntraBlockDr(block8x16_bd10_angle45_luma_nonadaptive):
```

- GREEN evidence (2026-12-28):

```
case=block8x16_bd10_angle45_luma_nonadaptive 8x16 angle=45 idif=1 bd=10 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=237/237 recon[last]=427/427 mismatches=0 OK
case=block16x8_bd12_angle135_luma_nonadaptive 16x8 angle=135 idif=1 bd=12 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=238/238 recon[last]=530/530 mismatches=0 OK
case=block4x16_bd8_angle203_luma_adaptive 4x16 angle=203 idif=1 bd=8 adaptive=1 ncoeff=64 expected_eob=64 got_eob=64 pred[0]=52/52 recon[last]=114/114 mismatches=0 OK
case=block16x4_bd10_angle113_chroma_nonadaptive 16x4 angle=113 idif=0 bd=10 adaptive=0 ncoeff=64 expected_eob=64 got_eob=64 pred[0]=237/237 recon[last]=442/442 mismatches=0 OK
block_dr_rect_gpu_test PASS (4 cases, bit-exact with AVM v1.0.0 rectangular directional IDTX block composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 152`, `Total Test time (real) = 23.52 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=170 unique_names=157`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,820.00 ms; report 463,047 bytes.

## Limits and next steps

- Rectangular composed blocks support IDTX only; rectangular DCT_DCT (and other transform types) is not implemented.
- Square 64x64 composed blocks still support DCT_DCT only (no 64x64 IDTX kernel in AVM).
- No tile-group bitstream emission yet.
