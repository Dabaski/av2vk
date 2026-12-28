# Directional frame-level intra encode core on Vulkan (`l6_pipeline` `EncodeIntraFrameDr`) (2026-12-28)

- **Status:** GREEN. The frame-level loop can now use AVM-parity filtered directional intra prediction for every block, with raster-order reconstructed-pixel feedback and edge availability rules. All 3 AVM-composed directional frame golden cases match bit-exactly on the RTX 3090, covering prediction zones 1, 2 and 3, luma IDIF and chroma plain prediction, 32x32 and 16x16 blocks, adaptive and non-adaptive quantization, and filter types 0/1.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `bool EncodeIntraFrameDr(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, int block_size, int angle, bool use_idif, bool disable_edge_filter, int filter_type, const IntraBlock4x4Params &params, IntraFrameMultiBlockResult *result)`.
  - Uses the same `IntraFrameMultiBlockResult` layout as `EncodeIntraFrameDc`: `block_size`, `blocks_x`, `blocks_y`, `coeffs_per_block` (area, or 1024 for block size 64), `recon` (width*height), `qcoeff` (num_blocks * coeffs_per_block) and `eob` (num_blocks).
  - Supports square block sizes 4, 8, 16, 32, 64; width/height must be multiples of `block_size`. `angle` is 1..269; `use_idif` selects luma IDIF vs chroma plain prediction; `filter_type` is 0 or 1; `disable_edge_filter` disables AVM intra edge filtering. `params.transform_type = kIdtx` is supported for block sizes 4..32; lossless is 4x4 only and incompatible with `kIdtx`. `params.predictor_mode` is ignored (the angle selects prediction).
  - Edges are read from the reconstructed frame in raster order:
    - Above pixels come from the reconstructed row above. If the block has no top row, the first reconstructed left pixel is repeated (AVM behavior); if neither top nor left exists, AVM's `base - 1` default is used.
    - Top-right pixels come from the already-reconstructed row above when a block exists to the right; otherwise the last available above pixel is repeated.
    - Left pixels come from the reconstructed column to the left. Bottom-left pixels lie in a future block row in raster order and are therefore not available; the last available left pixel (row `block_size - 1`) is repeated, matching AVM `n_bottomleft_px = 0`.
    - The top-left sample is shared between the above and left edges; with neither top nor left, `base = 128 << (bit_depth - 8)` is used and above/left default to `base - 1` / `base + 1`.
  - Each block is processed by `EncodeIntraBlockDr`, so reconstructed pixels feed all later blocks.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  1. `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` per block with `p_angle = angle`, `disable_edge_filter`, `n_top_px = have_top ? block_size : 0`, `n_topright_px = (have_top && block_to_right_exists) ? block_size : 0`, `n_left_px = have_left ? block_size : 0`, `n_bottomleft_px = 0`, `plane = use_idif ? 0 : 1` (luma IDIF / chroma plain), `apply_ibp = 0`, `mrl_index = 0`.
  2. residual `src - pred` as int16.
  3. `fwd_txfm_c` TX_16X16 / TX_32X32 DCT_DCT (and IDTX when `transform_type = kIdtx`).
  4. `avm_highbd_quantize_b_c` or `_adaptive_c` with AVM default scans.
  5. `inv_txfm_c` TX_16X16 / TX_32X32 DCT_DCT non-lossless add (`av2/common/idct.c:643`) on the prediction.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_dr_golden.cpp`):**
  - Includes `av2/common/reconintra.h`, links `avm.lib` plus the reference link list, calls real `av2_build_intra_predictors_high_default` per block with a deterministic reference buffer and reconstructs the frame with real AVM `fwd_txfm_c`, quantizers and `inv_txfm_c`.
  - Output: `generated/avm_frame_dr_golden.h` (192,427 bytes, 3 cases), committed. It also exports `kFrameDrScan16x16` and `kFrameDrScan32x32`.
  - Cases:
    - `frame64x64_bs32_angle45_luma_nonadaptive`: 64x64, 32x32 blocks (4 blocks), angle 45 (zone 1), luma IDIF, filter on, bd8, non-adaptive. `eob[0]=1024`, `pred/recon` matched, `recon[0]=0`, `recon[4095]=93`.
    - `frame64x64_bs32_angle135_luma_adaptive`: 64x64, 32x32 blocks (4 blocks), angle 135 (zone 2), luma IDIF, filter on, bd10, adaptive. `eob[0]=1024`, `recon[0]=1`, `recon[4095]=0`.
    - `frame64x64_bs16_angle225_chroma_adaptive`: 64x64, 16x16 blocks (16 blocks), angle 225 (zone 3), chroma plain, filter type 1, bd10, adaptive. `eob[0]=136`, `recon[0]=0`, `recon[4095]=37`.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_dr_golden.h bytes=192427 cases=3`
    - `--verify`: `RESULT PASS: generated\avm_frame_dr_golden.h matches AVM v1.0.0 directional frame composition output (192427 bytes, 3 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 191595`

## Test evidence (committed)

- Test: `tests/frame_dr_gpu_test.cpp`, CTest name `frame_dr_gpu`.
- RED evidence before `EncodeIntraFrameDr` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_dr_gpu_test.cpp(52,17): error C2039: 'EncodeIntraFrameDr': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_dr_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_dr_gpu_test.cpp(52,17): error C3861: 'EncodeIntraFrameDr': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_dr_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=frame64x64_bs32_angle45_luma_nonadaptive 64x64 bs=32 angle=45 idif=1 disable_edge_filter=0 filter_type=0 bd=8 adaptive=0 blocks=4 eob[0]=1024/1024 recon[0]=0/0 recon[4095]=93/93 mismatches=0 OK
case=frame64x64_bs32_angle135_luma_adaptive 64x64 bs=32 angle=135 idif=1 disable_edge_filter=0 filter_type=0 bd=10 adaptive=1 blocks=4 eob[0]=1024/1024 recon[0]=1/1 recon[4095]=0/0 mismatches=0 OK
case=frame64x64_bs16_angle225_chroma_adaptive 64x64 bs=16 angle=225 idif=0 disable_edge_filter=0 filter_type=1 bd=10 adaptive=1 blocks=16 eob[0]=136/136 recon[0]=0/0 recon[4095]=37/37 mismatches=0 OK
frame_dr_gpu_test PASS (3 cases, bit-exact with AVM v1.0.0 directional frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 122`, `Total Test time (real) = 22.40 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=150 unique_names=138`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,933.72 ms; report 462,501 bytes.

## Limits and next steps

- A single prediction angle is used for every block; there is no per-block mode or angle decision yet.
- Bottom-left samples are always unavailable in raster order and repeated; non-raster coding orders or partition-dependent availability are not modeled.
- No bitstream/tile emission yet; the frame result is reconstructed pixels, qcoeff and eob per block.
