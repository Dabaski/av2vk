# 4:2:0 Y/U/V frame encode with CFL chroma (`l6_pipeline` `EncodeIntraFrameDcYuv420`) (2026-12-28)

- **Status:** GREEN. `EncodeIntraFrameDcYuv420` can now apply the luma-input CFL predictor to U and/or V chroma planes using the collocated reconstructed luma region, with a caller-supplied alpha per plane. Both AVM-composed golden cases / 6 planes match bit-exactly on the RTX 3090.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - New `struct IntraCflParams { bool use_cfl_u; bool use_cfl_v; int alpha_u_q3; int alpha_v_q3; int filter_type; };`
  - `EncodeIntraFrameDcYuv420(..., IntraYuv420FrameResult *result, const IntraCflParams *cfl = nullptr)`.
  - If `cfl` is non-null and `use_cfl_u` or `use_cfl_v` is true, the Y plane is encoded first with the DC family, then each chroma block:
    1. gets the availability DC prediction (`kDc128`/`kDcLeft`/`kDcTop`/`kDc`) using reconstructed chroma neighbours;
    2. if CFL is enabled for that plane, a `2*block_size` square luma crop at `(2*x0, 2*y0)` is taken from `result->y.recon` and `HighbdCflPredictLuma` applies the 4:2:0 downsampling filter (`filter_type` 0/1/2), average subtraction, alpha scaling and add/clip using the constant `alpha_u_q3` or `alpha_v_q3`;
    3. the residual is transformed, quantized, and reconstructed, and reconstructed chroma feeds later blocks.
  - When any CFL plane is enabled, the chroma block path currently requires non-lossless `DCT_DCT` (`params.lossless == false`, `params.transform_type == kDctDct`); it uses the same `block_size` and scan table as the luma plane.
  - If neither `use_cfl_u` nor `use_cfl_v` is set (or `cfl == nullptr`), behavior is byte-for-byte the previous DC YUV path.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/common/cfl.c:646` 2x2 average (`filter_type=0`), `:677` 1-2-1 (`filter_type=1`), `:661` colocated (`filter_type=2`), with `CFL_BUF_LINE = 128` (`av2/common/blockd.h:1736`).
  - `av2/common/cfl.c:152` `subtract_average_c` (round offset `1 << (num_pel_log2 - 1)`).
  - `av2/common/cfl.c:184` `av2_cfl_predict_hbd_c`, `av2/common/cfl.h:185` `get_scaled_luma_q0` (shift 11).
  - The AVM golden calls the real public getters `av2_cfl_get_luma_subsampling_420_hbd_c` / `_121_c` / `_colocated_c`, `av2_cfl_get_subtract_average_fn_c` and `av2_cfl_predict_hbd_c` on the collocated luma crop before transforming the chroma residual.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_yuv_cfl_golden.cpp`):**
  - Links the pinned AVM library and composes Y, U, V planes; U/V use the availability DC predictors plus the AVM CFL functions above when enabled, then the AVM FDCT/quantizer/inverse transform.
  - Output: `generated/avm_frame_yuv_cfl_golden.h` (112,534 bytes, 2 cases), committed.
  - Cases:
    - `yuv32x32_bd8_bs8_cfl_uv`: 32x32 Y / 16x16 U,V, 8x8 blocks, bd8, non-adaptive, CFL on both U and V (`alpha_u_q3=3`, `alpha_v_q3=-7`, `filter_type=0`). Y eob[0]=21 recon[1023]=172; U eob[0]=36 recon[255]=133; V eob[0]=42 recon[255]=202.
    - `yuv64x64_bd10_bs16_cfl_u_dc_v`: 64x64 Y / 32x32 U,V, 16x16 blocks, bd10, adaptive, CFL on U only (`alpha_u_q3=11`, `filter_type=1`), V stays DC. Y eob[0]=121 recon[4095]=979; U eob[0]=221 recon[1023]=973; V eob[0]=121 recon[1023]=1020.
  - Generator fix during bring-up: `TxFor(32)` initially returned `TX_16X16`; because AVM's subsampling getters take the **luma** TX size, the 16x16 chroma filter-1 case only sampled half the 32x32 luma crop and mismatched U (`recon[5] expected=3 got=6`). Adding `TX_32X32` to `TxFor` made all 6 planes match.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_yuv_cfl_golden.h bytes=112534 cases=2`
    - `--verify`: `RESULT PASS: generated\avm_frame_yuv_cfl_golden.h matches AVM v1.0.0 YUV420 CFL frame composition output (112534 bytes, 2 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 111654`

## Test evidence (committed)

- Test: `tests/frame_yuv_cfl_gpu_test.cpp`, CTest name `frame_yuv_cfl_gpu`.
- RED evidence before `IntraCflParams` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_cfl_gpu_test.cpp(71,12): error C2039: 'IntraCflParams': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_cfl_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_cfl_gpu_test.cpp(71,12): error C2065: 'IntraCflParams': undeclared identifier [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_cfl_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_cfl_gpu_test.cpp(71,27): error C2146: syntax error: missing ';' before identifier 'cfl' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_cfl_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=yuv32x32_bd8_bs8_cfl_uv plane=Y 32x32 bs=8 blocks=16 eob[0]=21/21 recon[0]=0/0 recon[1023]=172/172 mismatches=0 OK
case=yuv32x32_bd8_bs8_cfl_uv plane=U 16x16 bs=8 blocks=4 eob[0]=36/36 recon[0]=18/18 recon[255]=133/133 mismatches=0 OK
case=yuv32x32_bd8_bs8_cfl_uv plane=V 16x16 bs=8 blocks=4 eob[0]=42/42 recon[0]=68/68 recon[255]=202/202 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=Y 64x64 bs=16 blocks=16 eob[0]=121/121 recon[0]=0/0 recon[4095]=979/979 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=U 32x32 bs=16 blocks=4 eob[0]=221/221 recon[0]=0/0 recon[1023]=973/973 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=V 32x32 bs=16 blocks=4 eob[0]=121/121 recon[0]=0/0 recon[1023]=1020/1020 mismatches=0 OK
frame_yuv_cfl_gpu_test PASS (2 cases, 6 planes, bit-exact with AVM v1.0.0 YUV420 CFL frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 138`, `Total Test time (real) = 22.73 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=158 unique_names=146`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,798.15 ms; report 462,746 bytes.

## Limits and next steps

- Alpha is a constant supplied by the caller per chroma plane; AVM alpha derivation and CFL-vs-DC mode decision are not implemented.
- The CFL chroma path supports non-lossless DCT_DCT only; the luma plane keeps the DC-family raster loop and the same block size as chroma.
- No tile-group bitstream emission yet.
