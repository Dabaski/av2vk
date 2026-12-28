# Fixed-mode frame-level intra encode core on Vulkan (`l6_pipeline` `EncodeIntraFrameMode`) (2026-12-28)

- **Status:** GREEN. The frame-level loop now supports every fixed non-directional predictor implemented by `HighbdIntraPredictor`: Paeth, Smooth, Smooth-V, Smooth-H, Vertical and Horizontal, with AVM-compatible edge filling by availability. All 6 AVM-composed 32x32 frame cases match bit-exactly on the RTX 3090.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `bool EncodeIntraFrameMode(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, int block_size, IntraPredictorMode predictor_mode, const IntraBlock4x4Params &params, IntraFrameMultiBlockResult *result)`
  - Supported modes: `kPaeth`, `kSmooth`, `kSmoothV`, `kSmoothH`, `kVertical`, `kHorizontal`. Square block sizes 4/8/16/32/64; width and height multiples of `block_size`; non-lossless only.
  - Uses `IntraBlock4x4Params::transform_type` (`kDctDct` default, `kIdtx` for sizes up to 32); `params.scan` must hold `ncoeff` entries (area, or 1024 for 64x64).
  - Output uses the existing `IntraFrameMultiBlockResult` layout (`block_size`, `blocks_x`, `blocks_y`, `coeffs_per_block`, `recon`, `qcoeff`, `eob`).
  - Edge fill mirrors AVM's `av2_build_intra_predictors_high_default` for these modes:
    - `base = 128 << (bit_depth - 8)`; top-left is the reconstructed top-left when both edges exist, otherwise the first available edge sample, or `base` when neither exists.
    - When only the top edge exists, the missing left edge repeats the first above sample; when only the left edge exists, the missing above edge repeats the first left sample; when neither exists, above=`base-1`, left=`base+1`.
    - Top-right uses the reconstructed row above when the block has a right neighbour, otherwise the last above sample is repeated.
    - Bottom-left lies in a future row in raster order (AVM `n_bottomleft_px = 0`) and repeats the last left sample.
    - For Smooth/Smooth-H, `above[block_size]` is the top-right sample; for Smooth/Smooth-V, `left[block_size]` is the bottom-left sample.
  - The prediction is then passed through the shared `EncodeIntraBlockFromPrediction` helper (residual -> transform -> quantization -> inverse reconstruction) and reconstructed pixels feed later blocks.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` (edge preparation at `:1447-1563`, prediction dispatch at `:1657-1664`).
  - `avm_dsp/intrapred.c:262-380` Paeth/Smooth/Smooth-V/Smooth-H; `:238` `highbd_v_predictor`; `:250` `highbd_h_predictor`.
  - `av2/common/reconintra.c` `extend_modes` table (`NEED_LEFT`, `NEED_ABOVE`, `NEED_ABOVELEFT`, `NEED_ABOVERIGHT`, `NEED_BOTTOMLEFT`).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_modes_golden.cpp`):**
  - Calls real AVM `av2_init_intra_predictors()` and `av2_build_intra_predictors_high_default` per block with the matching availability counts, then real AVM `fwd_txfm_c` TX_16X16 DCT_DCT, `avm_highbd_quantize_b_c`/`_adaptive_c` with `default_scan_16x16`, and `inv_txfm_c` TX_16X16 DCT_DCT add.
  - Output: `generated/avm_frame_modes_golden.h` (105,379 bytes, 6 cases), committed.
  - Cases (all 32x32 frames, 16x16 blocks, 2x2 = 4 blocks):
    - `frame32x32_paeth_bd8_nonadaptive`: mode 0 (kPaeth), bd8, non-adaptive, eob[0]=256, recon[1023]=100.
    - `frame32x32_smooth_bd10_adaptive`: mode 1 (kSmooth), bd10, adaptive, eob[0]=256, recon[1023]=763.
    - `frame32x32_smooth_v_bd8_log1`: mode 2 (kSmoothV), bd8, log_scale=1, non-adaptive, eob[0]=256, recon[1023]=147.
    - `frame32x32_smooth_h_bd10_adaptive`: mode 3 (kSmoothH), bd10, adaptive, eob[0]=256, recon[1023]=778.
    - `frame32x32_vertical_bd8_nonadaptive`: mode 8 (kVertical), bd8, non-adaptive, eob[0]=256, recon[1023]=75.
    - `frame32x32_horizontal_bd10_adaptive`: mode 9 (kHorizontal), bd10, adaptive, eob[0]=256, recon[1023]=720.
  - Generator fix during bring-up: V_PRED/H_PRED are directional in AVM (`av2_is_directional_mode` true) and require `p_angle=90`/`180`; the first version passed `p_angle=0`, so AVM wrote no prediction for those modes (4 PC modes passed, V/H mismatched). Passing 90/180 made all 6 cases match.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_modes_golden.h bytes=105379 cases=6`
    - `--verify`: `RESULT PASS: generated/avm_frame_modes_golden.h matches AVM v1.0.0 directional frame composition output (105379 bytes, 6 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 103864`

## Test evidence (committed)

- Test: `tests/frame_modes_gpu_test.cpp`, CTest name `frame_modes_gpu`.
- RED evidence before `EncodeIntraFrameMode` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_modes_gpu_test.cpp(52,17): error C2039: 'EncodeIntraFrameMode': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_modes_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_modes_gpu_test.cpp(52,17): error C3861: 'EncodeIntraFrameMode': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_modes_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=frame32x32_paeth_bd8_nonadaptive 32x32 bs=16 mode=0 bd=8 adaptive=0 blocks=4 eob[0]=256/256 recon[0]=149/149 recon[1023]=100/100 mismatches=0 OK
case=frame32x32_smooth_bd10_adaptive 32x32 bs=16 mode=1 bd=10 adaptive=1 blocks=4 eob[0]=256/256 recon[0]=162/162 recon[1023]=763/763 mismatches=0 OK
case=frame32x32_smooth_v_bd8_log1 32x32 bs=16 mode=2 bd=8 adaptive=0 blocks=4 eob[0]=256/256 recon[0]=43/43 recon[1023]=147/147 mismatches=0 OK
case=frame32x32_smooth_h_bd10_adaptive 32x32 bs=16 mode=3 bd=10 adaptive=1 blocks=4 eob[0]=256/256 recon[0]=53/53 recon[1023]=778/778 mismatches=0 OK
case=frame32x32_vertical_bd8_nonadaptive 32x32 bs=16 mode=8 bd=8 adaptive=0 blocks=4 eob[0]=256/256 recon[0]=255/255 recon[1023]=75/75 mismatches=0 OK
case=frame32x32_horizontal_bd10_adaptive 32x32 bs=16 mode=9 bd=10 adaptive=1 blocks=4 eob[0]=256/256 recon[0]=0/0 recon[1023]=720/720 mismatches=0 OK
frame_modes_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 fixed-mode frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 161`, `Total Test time (real) = 24.85 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=175 unique_names=162`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,859.74 ms; report 463,174 bytes.

## Limits and next steps

- Fixed non-directional modes only; DC-family frames are in `EncodeIntraFrameDc`, directional frames in `EncodeIntraFrameDr`.
- No per-block mode decision yet; the caller selects one mode for the whole frame.
- Non-lossless only; tile-group bitstream emission is still missing.
