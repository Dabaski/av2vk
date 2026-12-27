# First frame-level intra encode core on Vulkan (`l6_pipeline`) (2026-12-27)

- **Status:** GREEN. The project can now encode a complete small luma frame block by block on the RTX 3090 and reproduce an AVM v1.0.0 CPU composition bit-exactly, including the feed-back of reconstructed pixels into later blocks' predictions.
- **Project API (`src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`):**
  - `struct IntraFrameEncodeResult { std::vector<uint16_t> recon; std::vector<int32_t> qcoeff; std::vector<uint16_t> eob; }`
  - `bool av2vk::EncodeIntraFrameDc4x4(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, const IntraBlock4x4Params &params, IntraFrameEncodeResult *result)`
  - Requirements: `width` and `height` positive multiples of 4; `src` holds `width * height` luma samples; `params.scan` holds at least 16 entries.
  - Raster order over 4x4 blocks. Per block:
    1. Availability-based prediction: no top and no left -> `dc_128`; top only -> `dc_top`; left only -> `dc_left`; both -> `dc` (all through `HighbdIntraPredictor`; `kDc = 7` was added to `IntraPredictorMode` and `shaders/intra_modes.comp`).
    2. Residual `src - prediction`.
    3. `Fdct4x4`.
    4. `HighbdQuantizeB` using `params.adaptive_quant` and `params.log_scale`.
    5. Reconstruction: `HighbdIwht4x4` when `params.lossless`, otherwise `HighbdIdct4x4Add` (non-lossless TX_4X4 DCT_DCT).
  - Reconstructed blocks are written into `result->recon` and are read back as `above`/`left` edges for later blocks, exactly like a real encoder's reconstruction loop.
  - `IntraBlock4x4Params` gained `IntraPredictorMode predictor_mode = IntraPredictorMode::kDc`; `EncodeIntraBlock4x4` now predicts through `HighbdIntraPredictor` with an extended edge layout (`above_ext[1..4]`, `left_ext[1..4]`). The existing 10 block-level golden cases still pass.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):** per block choose the real AVM `avm_highbd_dc_128_predictor_4x4_c`, `avm_highbd_dc_left_predictor_4x4_c`, `avm_highbd_dc_top_predictor_4x4_c` or `avm_highbd_dc_predictor_4x4_c` from `avm_dsp/intrapred.c` by availability (`av2/common/reconintra.c:340-343`), then `av2_highbd_fwht4x4_c` (lossless) or `avm_fdct4x4_c` (non-lossless), `avm_highbd_quantize_b_c` or `avm_highbd_quantize_b_adaptive_c`, and `av2_highbd_iwht4x4_16_add_c`/`_1_add_c` or `inv_txfm_c` TX_4X4 DCT_DCT add.
- **Golden generator (`tools/golden_gen/avm_frame_encode_golden.cpp`):**
  - Output: `generated/avm_frame_encode_golden.h` (9,524 bytes, 2 cases), committed.
  - Case 1 `frame16x16_bd8_lossless_nonadaptive`: 16x16, bd 8, lossless, non-adaptive.
  - Case 2 `frame16x16_bd10_idct_adaptive`: 16x16, bd 10, non-lossless (IDCT), adaptive quantization.
  - `--write`: `WROTE generated\avm_frame_encode_golden.h bytes=9524 cases=2`
  - `--verify`: `RESULT PASS: generated\avm_frame_encode_golden.h matches AVM v1.0.0 frame composition output (9524 bytes, 2 cases)`
  - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 8984`

## Test evidence (committed)

- Test: `tests/frame_encode_gpu_test.cpp`, CTest name `frame_encode_gpu`.
- RED evidence (temporarily built against the pre-slice `block_encode.h/.cpp`, then the implementation was restored):

```
frame_encode_gpu_test.cpp(50,12): error C2039: 'IntraFrameEncodeResult': is not a member of 'av2vk'
frame_encode_gpu_test.cpp(50,12): error C2065: 'IntraFrameEncodeResult': undeclared identifier
```

- GREEN evidence (2026-12-27):

```
case=frame16x16_bd8_lossless_nonadaptive 16x16 bd=8 lossless=1 adaptive=0 blocks=16 eob[0]=10/10 recon[0]=0/0 recon[255]=8/8 mismatches=0 OK
case=frame16x16_bd10_idct_adaptive 16x16 bd=10 lossless=0 adaptive=1 blocks=16 eob[0]=10/10 recon[0]=0/0 recon[255]=848/848 mismatches=0 OK
frame_encode_gpu_test PASS (2 cases, bit-exact with AVM v1.0.0 frame composition)
```

- The pre-existing `block_encode_gpu` test (10 cases) still passes after the `EncodeIntraBlock4x4` predictor refactor.
- Full suite: `100% tests passed, 0 tests failed out of 57`, `Total Test time (real) = 17.06 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- The frame loop uses only the DC-family predictors and a fixed 4x4 transform/quantization configuration. There is no mode decision, partition search, rate control or entropy coding of syntax yet.
- Output is a reconstructed frame plus per-block `qcoeff`/`eob`; no compressed bitstream is emitted yet.
- Frame dimensions must be multiples of 4; chroma planes, filters and threading are not implemented.
- No performance measurement yet.
