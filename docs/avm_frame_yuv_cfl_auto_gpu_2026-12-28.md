# Automatic per-block CFL alpha in the YUV420 frame encoder (2026-12-28)

- **Status:** GREEN. `EncodeIntraFrameDcYuv420` can now derive a CFL alpha per chroma block from the reconstructed luma q3 and the source chroma block instead of requiring a caller-supplied constant alpha. All 2 AVM-composed auto-alpha cases / 6 planes match bit-exactly on the RTX 3090.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `IntraCflParams` gained `bool auto_alpha_u = false; bool auto_alpha_v = false;` and documentation that when set, `alpha_u_q3` / `alpha_v_q3` are ignored.
  - `l6_pipeline/CMakeLists.txt` now links `av2vk_transforms` so the pipeline can call `av2vk::DeriveCflAlpha` (`src/l3_transforms/include/av2vk/cfl_alpha.h`).
  - New helper `ComputeCflLumaQ3(luma_crop, luma_bs, filter_type, q3)` computes raw q3 luma for the selected 4:2:0 filter into a 128-stride buffer, matching the shader's `luma_q3` for filter types 0 (2x2 average), 1 (1-2-1) and 2 (colocated).
  - `EncodeIntraChromaPlane` gained an `auto_alpha` argument: when CFL is enabled for a block and `auto_alpha` is true, it computes raw luma q3 from the collocated luma crop, calls `DeriveCflAlpha(luma_q3, block_src, block_size, block_size, 128, block_size)`, and passes the derived alpha to `HighbdCflPredictLuma`. The chroma source block is the same input AVM uses in `encoder.c:2324-2326`.
  - `aux` flags: `auto_alpha_u/v` are used only when `use_cfl_u/v` is true.
  - All prior fixed-alpha and no-CFL paths remain unchanged and pass their tests.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/encoder/encoder.c:2308-2326`: subsample luma to `recon_buf_q3`, then call `cfl_derive_block_implicit_scaling_factor(recon_buf_q3, this_src_chroma, blk_w >> subsampling_x, blk_h >> subsampling_y, CFL_BUF_LINE, chroma_stride, &alpha)` before `subtract_average_c`.
  - `av2/common/cfl.c:584` `cfl_derive_block_implicit_scaling_factor`; `av2/common/cfl.h:36` `derive_linear_parameters_alpha`; `av2/common/warped_motion.h:50` `div_lut[129]`, `:97` `resolve_divisor_32_CfL`; `av2/common/cfl.h:19` `CFL_ADD_BITS_ALPHA=5` (shift 8).
  - Subsampling and prediction: `av2/common/cfl.c:646/677/661`, `:152`, `:184`; `av2/common/cfl.h:185`; `av2/common/blockd.h:1736` `CFL_BUF_LINE=128`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_frame_yuv_cfl_auto_golden.cpp`):**
  - A copy of the fixed-alpha YUV CFL generator whose CFL planes call real AVM `cfl_derive_block_implicit_scaling_factor` per block (after AVM luma subsampling and before `av2_cfl_get_subtract_average_fn_c`), then `av2_cfl_predict_hbd_c`. It links the pinned AVM library.
  - Output: `generated/avm_frame_yuv_cfl_auto_golden.h` (113,319 bytes, 2 cases), committed.
  - Cases:
    - `yuv32x32_bd8_bs8_cfl_uv`: 32x32 Y, 16x16 U/V, 8x8 blocks, bd8, non-adaptive; automatic alpha on both U and V with filter type 0. Y recon[1023]=172; U recon[0]=32 recon[255]=134 eob[0]=64; V recon[0]=85 recon[255]=202 eob[0]=64.
    - `yuv64x64_bd10_bs16_cfl_u_dc_v`: 64x64 Y, 32x32 U/V, 16x16 blocks, bd10, adaptive; automatic alpha on U only with filter type 1, V stays DC. Y recon[4095]=979; U recon[1023]=985 eob[0]=256; V recon[1023]=1020 eob[0]=121.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame_yuv_cfl_auto_golden.h bytes=113319 cases=2`
    - `--verify`: `RESULT PASS: generated\avm_frame_yuv_cfl_auto_golden.h matches AVM v1.0.0 YUV420 CFL frame composition output (113319 bytes, 2 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 112334`

## Test evidence (committed)

- Test: `tests/frame_yuv_cfl_auto_gpu_test.cpp`, CTest name `frame_yuv_cfl_auto_gpu`.
- RED evidence before the `IntraCflParams` auto-alpha fields existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_cfl_auto_gpu_test.cpp(74,9): error C2039: 'auto_alpha_u': is not a member of 'av2vk::IntraCflParams' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_cfl_auto_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_yuv_cfl_auto_gpu_test.cpp(75,9): error C2039: 'auto_alpha_v': is not a member of 'av2vk::IntraCflParams' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_yuv_cfl_auto_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=yuv32x32_bd8_bs8_cfl_uv plane=Y 32x32 bs=8 blocks=16 eob[0]=21/21 recon[0]=0/0 recon[1023]=172/172 mismatches=0 OK
case=yuv32x32_bd8_bs8_cfl_uv plane=U 16x16 bs=8 blocks=4 eob[0]=64/64 recon[0]=32/32 recon[255]=134/134 mismatches=0 OK
case=yuv32x32_bd8_bs8_cfl_uv plane=V 16x16 bs=8 blocks=4 eob[0]=64/64 recon[0]=85/85 recon[255]=202/202 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=Y 64x64 bs=16 blocks=16 eob[0]=121/121 recon[0]=0/0 recon[4095]=979/979 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=U 32x32 bs=16 blocks=4 eob[0]=256/256 recon[0]=0/0 recon[1023]=985/985 mismatches=0 OK
case=yuv64x64_bd10_bs16_cfl_u_dc_v plane=V 32x32 bs=16 blocks=4 eob[0]=121/121 recon[0]=0/0 recon[1023]=1020/1020 mismatches=0 OK
frame_yuv_cfl_auto_gpu_test PASS (2 cases, 6 planes, bit-exact with AVM v1.0.0 auto-alpha YUV420 CFL frame composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 145`, `Total Test time (real) = 23.10 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=164 unique_names=151`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,793.52 ms; report 462,872 bytes.

## Limits and next steps

- The automatic alpha uses AVM's least-squares `cfl_derive_block_implicit_scaling_factor`; AVM's explicit CFL alpha sign/index rate-distortion search and CFL-vs-DC mode decision are not ported.
- CFL chroma remains non-lossless `DCT_DCT`; luma remains the DC-family raster loop with the same block size.
- Tile-group bitstream emission is still missing.
