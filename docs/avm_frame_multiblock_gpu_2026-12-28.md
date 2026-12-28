# Multi-size frame-level intra encode core on Vulkan (`l6_pipeline` `EncodeIntraFrameDc`) (2026-12-28)

- **Status:** GREEN. The frame-level intra loop now handles 4x4, 8x8, 16x16 and 32x32 blocks, feeds reconstructed pixels into later blocks' predictions, and matches AVM v1.0.0 CPU compositions bit-exactly on all 3 new multi-size golden frames. The original 4x4 frame tests still pass through the same core.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `struct IntraFrameMultiBlockResult { int block_size; int blocks_x; int blocks_y; std::vector<uint16_t> recon; std::vector<int32_t> qcoeff; std::vector<uint16_t> eob; }`.
  - `bool EncodeIntraFrameDc(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, int block_size, const IntraBlock4x4Params &params, IntraFrameMultiBlockResult *result)`.
  - `EncodeIntraFrameDc4x4` is now a thin wrapper over `EncodeIntraFrameDc(..., block_size=4, ...)`; its output layout is unchanged.
  - Validation: `block_size` in `{4, 8, 16, 32}`, positive `width`/`height` multiples of `block_size`, `src.size() >= width * height`, `params.scan.size() >= block_size * block_size`; `params.lossless` is accepted only for `block_size == 4`.
  - Per-block flow: raster order; `above`/`left` read from the reconstructed frame plane; predictor is `kDc128` for the top-left block, `kDcTop` on the top row, `kDcLeft` on the left column, `kDc` otherwise; then the block path (`EncodeIntraBlock4x4`, `EncodeIntraBlock8x8`, `EncodeIntraBlock16x16` or `EncodeIntraBlock32x32`); reconstructed block is written back before moving to the next block.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  1. DC-family predictor by availability: `avm_highbd_dc_128_predictor_<N>x<N>_c`, `avm_highbd_dc_left_predictor_<N>x<N>_c`, `avm_highbd_dc_top_predictor_<N>x<N>_c`, `avm_highbd_dc_predictor_<N>x<N>_c` (`avm_dsp/intrapred.c`; mapping from `av2/common/reconintra.c:340-343`).
  2. residual `src - pred` as int16.
  3. Forward transform: `avm_highbd_fdct8x8_c` for 8x8; `fwd_txfm_c` TX_16X16 / TX_32X32 DCT_DCT for 16x16 / 32x32.
  4. `avm_highbd_quantize_b_c` or `avm_highbd_quantize_b_adaptive_c` with the AVM default scan (`default_scan_8x8`, `default_scan_16x16`, `default_scan_32x32` from `av2/common/scan.c`).
  5. `inv_txfm_c` TX_8X8 / TX_16X16 / TX_32X32 DCT_DCT non-lossless add (`av2/common/idct.c:643`) on the prediction.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_multiblock_golden.cpp`):**
  - Includes AVM `avm_dsp/txfm_common.h`, links `avm.lib` plus the reference link list, and calls the real AVM predictors, forward transforms, quantizers and inverse transforms listed above. It also embeds the AVM default scan tables as `kFrameMultiScan8x8`, `kFrameMultiScan16x16`, `kFrameMultiScan32x32`.
  - Output: `generated/avm_frame_multiblock_golden.h` (144,221 bytes, 3 cases), committed.
  - Cases:
    - `frame64x64_bd8_bs32`: 64x64, 32x32 blocks (4 blocks), 8-bit, non-adaptive, 1 gradient pattern.
    - `frame64x64_bd10_bs16_adaptive`: 64x64, 16x16 blocks (16 blocks), 10-bit, adaptive quantization.
    - `frame32x32_bd10_bs8_log1`: 32x32, 8x8 blocks (16 blocks), 10-bit, non-adaptive, `log_scale=1`.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_multiblock_golden.h bytes=144221 cases=3`
    - `--verify`: `RESULT PASS: generated\avm_frame_multiblock_golden.h matches AVM v1.0.0 multi-block frame composition output (144221 bytes, 3 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 143439`

## Test evidence (committed)

- New test: `tests/frame_encode_multiblock_gpu_test.cpp`, CTest name `frame_encode_multiblock_gpu`.
- RED evidence before `IntraFrameMultiBlockResult` / `EncodeIntraFrameDc` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_encode_multiblock_gpu_test.cpp(52,12): error C2039: 'IntraFrameMultiBlockResult': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_encode_multiblock_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_encode_multiblock_gpu_test.cpp(52,12): error C2065: 'IntraFrameMultiBlockResult': undeclared identifier [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_encode_multiblock_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_encode_multiblock_gpu_test.cpp(52,39): error C2146: syntax error: missing ';' before identifier 'r' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_encode_multiblock_gpu_test.vcxproj]
```

- GREEN evidence for the new multi-size frames (2026-12-28):

```
case=frame64x64_bd8_bs32 64x64 bs=32 bd=8 lossless=0 adaptive=0 blocks=4 eob[0]=1024/1024 recon[0]=0/0 recon[4095]=68/68 mismatches=0 OK
case=frame64x64_bd10_bs16_adaptive 64x64 bs=16 bd=10 lossless=0 adaptive=1 blocks=16 eob[0]=136/136 recon[0]=0/0 recon[4095]=0/0 mismatches=0 OK
case=frame32x32_bd10_bs8_log1 32x32 bs=8 bd=10 lossless=0 adaptive=0 blocks=16 eob[0]=36/36 recon[0]=0/0 recon[1023]=612/612 mismatches=0 OK
frame_multiblock_gpu_test PASS (3 cases, bit-exact with AVM v1.0.0 multi-size frame composition)
```

- Existing 4x4 frame test still passes through the wrapper:

```
case=frame16x16_bd8_lossless_nonadaptive 16x16 bd=8 lossless=1 adaptive=0 blocks=16 eob[0]=10/10 recon[0]=0/0 recon[255]=8/8 mismatches=0 OK
case=frame16x16_bd10_idct_adaptive 16x16 bd=10 lossless=0 adaptive=1 blocks=16 eob[0]=10/10 recon[0]=0/0 recon[255]=848/848 mismatches=0 OK
frame_encode_gpu_test PASS (2 cases, bit-exact with AVM v1.0.0 frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 91`, `Total Test time (real) = 23.96 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=18 functions=133 unique_names=123`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,136.63 ms; report 462,092 bytes.

## Limits and next steps

- Only DC-family prediction (`dc_128`, `dc_left`, `dc_top`, `dc`) is selected by the frame loop; directional intra modes, CFL, DIP and IBP are not implemented.
- Block sizes are square 4/8/16/32; 64x64 blocks and rectangular transform sizes are not implemented.
- No tile/bitstream emission yet; the frame loop produces reconstructed planes, qcoeff and eob only.
- Each block stage still creates/destroys Vulkan resources and waits synchronously (Phase 1).
