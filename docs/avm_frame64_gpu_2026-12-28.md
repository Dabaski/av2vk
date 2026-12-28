# 64x64-block frame-level intra encode on Vulkan (`l6_pipeline` `EncodeIntraFrameDc`, block_size 64) (2026-12-28)

- **Status:** GREEN. `EncodeIntraFrameDc` now accepts block size 64 in addition to 4/8/16/32. On a 128x128 luma frame made of a 2x2 grid of 64x64 blocks, both AVM v1.0.0 composed golden frames match bit-exactly for the reconstructed plane, every block's packed qcoeff and every eob. Existing 4x4 and multi-size frame tests still pass.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `struct IntraFrameMultiBlockResult` gained `int coeffs_per_block = 0;` (the number of stored coefficients per block). `qcoeff.size() == num_blocks * coeffs_per_block`.
  - `EncodeIntraFrameDc(...)` accepts `block_size` in `{4, 8, 16, 32, 64}`.
    - For block sizes 4/8/16/32, `coeffs_per_block = block_size * block_size` and `params.scan.size()` must be at least that.
    - For block size 64, `coeffs_per_block = 1024` (TX_64X64 keeps only the packed 32x32 low-frequency coefficients; AVM `av2_get_max_eob(TX_64X64) == 1024`), and `params.scan.size()` must be at least 1024.
    - Lossless remains accepted only for block size 4.
  - Block dispatch now includes `EncodeIntraBlock64x64`; `recon` is the full `width * height` plane, `eob` has one entry per block, and `qcoeff` is stored block-major with `coeffs_per_block` entries per block.
- **AVM reference composition (pinned v1.0.0, commit `966a7d7c`):**
  - Raster 2x2 grid of 64x64 blocks in a 128x128 plane.
  - DC-family predictor by availability (`avm_dsp/intrapred.c`; mapping from `av2/common/reconintra.c:340-343`): `avm_highbd_dc_128_predictor_64x64_c` for the top-left block, `avm_highbd_dc_top_predictor_64x64_c` on the top row, `avm_highbd_dc_left_predictor_64x64_c` on the left column, `avm_highbd_dc_predictor_64x64_c` otherwise.
  - `fwd_txfm_c` TX_64X64 DCT_DCT (`av2/encoder/hybrid_fwd_txfm.c:948`), first 1,024 packed coefficients.
  - `avm_highbd_quantize_b_c` or `avm_highbd_quantize_b_adaptive_c` with `n_coeffs = 1024` and AVM `default_scan_32x32` (TX_64X64 uses the TX_32X32 scan, `av2/common/scan.c`).
  - `inv_txfm_c` TX_64X64 DCT_DCT non-lossless add (`av2/common/idct.c:643`) on the prediction; reconstructed pixels feed subsequent blocks.
- **Golden generator (`tools/golden_gen/avm_frame64_golden.cpp`):**
  - Links the pinned AVM library and calls the real AVM predictors, `fwd_txfm_c`, quantizers, and `inv_txfm_c`. Verifies that AVM forward coefficients `[1024..4095]` are zero. Embeds AVM `default_scan_32x32[1024]` as `kFrame64Scan32x32`.
  - Output: `generated/avm_frame64_golden.h` (370,924 bytes, 2 cases), committed.
  - Cases:
    - `frame128x128_bd8_bs64_nonadaptive`: 128x128, 64x64 blocks (4 blocks), 8-bit, non-adaptive, 1,024 coeffs/block.
    - `frame128x128_bd10_bs64_adaptive`: 128x128, 64x64 blocks (4 blocks), 10-bit, adaptive quantization, 1,024 coeffs/block.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_frame64_golden.h bytes=370924 cases=2`
    - `--verify`: `RESULT PASS: generated\avm_frame64_golden.h matches AVM v1.0.0 64x64-block frame composition output (370924 bytes, 2 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 370338`

## Test evidence (committed)

- Test: `tests/frame64_encode_gpu_test.cpp`, CTest name `frame64_encode_gpu`.
- RED evidence before the `coeffs_per_block` field and 64x64 frame branch were applied (build against the pre-round implementation):

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame64_encode_gpu_test.cpp(57,42): error C2039: 'coeffs_per_block': is not a member of 'av2vk::IntraFrameMultiBlockResult' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame64_encode_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=frame128x128_bd8_bs64_nonadaptive 128x128 bs=64 bd=8 lossless=0 adaptive=0 blocks=4 coeffs_per_block=1024 eob[0]=1024/1024 recon[0]=0/0 recon[16383]=153/153 mismatches=0 OK
case=frame128x128_bd10_bs64_adaptive 128x128 bs=64 bd=10 lossless=0 adaptive=1 blocks=4 coeffs_per_block=1024 eob[0]=1024/1024 recon[0]=22/22 recon[16383]=0/0 mismatches=0 OK
frame64_gpu_test PASS (2 cases, bit-exact with AVM v1.0.0 64x64-block frame composition)
```

- Regression-checked at the same time: existing `frame_encode_gpu_test` (2 cases) and `frame_encode_multiblock_gpu_test` (3 cases) still pass, as part of the full suite below.
- Full suite: `100% tests passed, 0 tests failed out of 103`, `Total Test time (real) = 20.76 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=18 functions=136 unique_names=126`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,936.19 ms; report 462,173 bytes.

## Limits and next steps

- Only DC-family prediction in the frame loop; directional intra modes, CFL, DIP and IBP are not implemented.
- Only non-lossless `DCT_DCT` for block sizes above 4; lossless remains 4x4 only.
- No bitstream/tile emission yet; the frame loop produces reconstructed planes, qcoeff and eob only.
