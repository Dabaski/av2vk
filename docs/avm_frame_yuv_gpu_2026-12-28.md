# 4:2:0 Y/U/V frame-level intra encode (`l6_pipeline` `EncodeIntraFrameDcYuv420`) (2026-12-28)

- **Status:** GREEN. The frame-level encoder now processes all three 4:2:0 planes (Y, U, V) through the DC-family raster loop with per-plane reconstruction feedback. Both AVM-composed golden cases / 6 planes match bit-exactly on the RTX 3090.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `struct IntraYuv420FrameResult { IntraFrameMultiBlockResult y; IntraFrameMultiBlockResult u; IntraFrameMultiBlockResult v; };`
  - `bool EncodeIntraFrameDcYuv420(VulkanCompute *compute, const std::vector<uint16_t> &y, const std::vector<uint16_t> &u, const std::vector<uint16_t> &v, int width, int height, int block_size, const IntraBlock4x4Params &params, IntraYuv420FrameResult *result)`.
  - Validation: positive even `width`/`height`, both multiples of `block_size`; chroma dimensions `cw = width/2`, `ch = height/2` must be >= `block_size` and multiples of `block_size`; `y.size() >= width*height`, `u.size() >= cw*ch`, `v.size() >= cw*ch`.
  - Calls `EncodeIntraFrameDc` independently on Y (`width x height`), U (`cw x ch`) and V (`cw x ch`) with the same `block_size`, `params.scan` and quantization parameters. Each plane's `recon`, `qcoeff`, `eob`, `blocks_x`, `blocks_y` and `coeffs_per_block` are stored in the corresponding result struct.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  - Per plane, raster blocks with the DC family selected by availability (`avm_dsp/intrapred.c`; mapping `av2/common/reconintra.c:340-343`): `avm_highbd_dc_128_predictor_<N>x<N>_c` for the top-left block, `avm_highbd_dc_top_predictor_<N>x<N>_c` on the top row, `avm_highbd_dc_left_predictor_<N>x<N>_c` on the left column, `avm_highbd_dc_predictor_<N>x<N>_c` otherwise.
  - Residual `src - pred`; forward transform (`avm_highbd_fdct8x8_c` for 8x8, `fwd_txfm_c` TX_16X16 DCT_DCT for 16x16); `avm_highbd_quantize_b_c`/`_adaptive_c` with AVM default scan; `inv_txfm_c` TX_8X8/16X16 DCT_DCT add; reconstructed pixels feed later blocks.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_yuv_golden.cpp`):**
  - Links the pinned AVM library and composes each plane with AVM DC predictors, transforms, quantizer and inverse transform.
  - Output: `generated/avm_frame_yuv_golden.h` (111,795 bytes, 2 cases), committed.
  - Cases:
    - `yuv32x32_bd8_bs8_nonadaptive`: 32x32 Y / 16x16 U,V with 8x8 blocks (Y 16 blocks, chroma 4 blocks each), bd8, non-adaptive. Y eob[0]=21 recon[1023]=172; U eob[0]=36 recon[255]=133; V eob[0]=29 recon[255]=201.
    - `yuv64x64_bd10_bs16_adaptive`: 64x64 Y / 32x32 U,V with 16x16 blocks (Y 16 blocks, chroma 4 blocks each), bd10, adaptive. Y eob[0]=121 recon[4095]=979; U eob[0]=136 recon[1023]=979; V eob[0]=121 recon[1023]=1020.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_yuv_golden.h bytes=111795 cases=2`
    - `--verify`: `RESULT PASS: generated\avm_frame_yuv_golden.h matches AVM v1.0.0 YUV420 frame composition output (111795 bytes, 2 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 111023`

## Test evidence (committed)

- Test: `tests/frame_yuv_gpu_test.cpp`, CTest name `frame_yuv_gpu`.
- RED evidence before `IntraYuv420FrameResult` / `EncodeIntraFrameDcYuv420` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_gpu_test.cpp(72,12): error C2039: 'IntraYuv420FrameResult': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_gpu_test.cpp(72,12): error C2065: 'IntraYuv420FrameResult': undeclared identifier [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_gpu_test.cpp(72,35): error C2146: syntax error: missing ';' before identifier 'r' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=yuv32x32_bd8_bs8_nonadaptive plane=Y 32x32 bs=8 blocks=16 eob[0]=21/21 recon[0]=0/0 recon[1023]=172/172 mismatches=0 OK
case=yuv32x32_bd8_bs8_nonadaptive plane=U 16x16 bs=8 blocks=4 eob[0]=36/36 recon[0]=18/18 recon[255]=133/133 mismatches=0 OK
case=yuv32x32_bd8_bs8_nonadaptive plane=V 16x16 bs=8 blocks=4 eob[0]=29/29 recon[0]=68/68 recon[255]=201/201 mismatches=0 OK
case=yuv64x64_bd10_bs16_adaptive plane=Y 64x64 bs=16 blocks=16 eob[0]=121/121 recon[0]=0/0 recon[4095]=979/979 mismatches=0 OK
case=yuv64x64_bd10_bs16_adaptive plane=U 32x32 bs=16 blocks=4 eob[0]=136/136 recon[0]=0/0 recon[1023]=979/979 mismatches=0 OK
case=yuv64x64_bd10_bs16_adaptive plane=V 32x32 bs=16 blocks=4 eob[0]=121/121 recon[0]=0/0 recon[1023]=1020/1020 mismatches=0 OK
frame_yuv_gpu_test PASS (2 cases, 6 planes, bit-exact with AVM v1.0.0 YUV420 frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 128`, `Total Test time (real) = 25.66 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=151 unique_names=139`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,109.25 ms; report 462,534 bytes.

## Limits and next steps

- Chroma uses the DC family only; CFL, chroma-from-luma alpha derivation and chroma-specific edge handling are not implemented.
- The same square block size and scan table are used for all three planes; chroma block-size relationships (for example luma block size 2x larger than chroma) are not modeled yet.
- No bitstream/tile emission yet; the function returns reconstructed Y/U/V planes, qcoeff and eob per plane.
