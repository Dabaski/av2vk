# Square/rectangular DCT_DCT up to 32x32 on Vulkan (`HighbdFdctRect`, `HighbdIdctRectAdd`, composed `EncodeIntraBlockDr`) (2026-12-28)

- **Status:** GREEN. The project implements forward and inverse DCT_DCT for all 16 square/rectangular sizes with width and height in `{4, 8, 16, 32}` (TX_4X4 through TX_32X32), including AVM's sqrt2 scaling for odd `log2(width)+log2(height)`. All 16 AVM primitive golden cases match bit-exactly on the RTX 3090, and `EncodeIntraBlockDr` composes rectangular DCT directional blocks for 6 tested shapes (4x8, 8x4, 8x16, 16x8, 16x32, 32x16), all bit-exact.
- **Project implementation:**
  - `shaders/dct_rect.comp`: one invocation, two SSBOs, 32-byte push constants `{width, height, in_stride, out_stride, bit_depth, inverse, shift1, shift2}`.
    - Embeds AVM kernel tables `tx_kernel_dct2_size4/8/16/32` (FWD and INV planes verified identical: 4x4 16/16 diff 0; 8x8 64/64 diff 0; 16x16 256/256 diff 0; 32x32 1024/1024 diff 0).
    - Forward: height kernel then width kernel using `fwd4/8/16/32`; applies `round_shift((int64_t)v * 5793, 12)` when `(log2(w)+log2(h)) & 1`.
    - Inverse: applies `round_shift((int64_t)v * 2896, 12)` when sqrt2, clamps to `bd+8` bits, width kernel then height kernel with `bd+8`-bit then bit-depth clamps, destination add and clip.
  - `src/l2_gpurt/include/av2vk/vk_compute.h`, `src/l2_gpurt/vk_compute.cpp`:
    - `bool HighbdFdctRect(const std::vector<int16_t> &input, int stride, int width, int height, std::vector<int32_t> *output)`
    - `bool HighbdIdctRectAdd(const std::vector<int32_t> &input, int width, int height, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)`
    - Private `DispatchDctRect`; `GetDctRectShifts(width, height, inverse, &shift1, &shift2)` holds the AVM shift table for all 16 sizes.
    - Width and height are each validated in `{4,8,16,32}`; 64 in either dimension is rejected by this API (square 64x64 DCT remains available through the separate `HighbdFdct64x64`/`HighbdIdct64x64Add` API).
  - `src/l6_pipeline/block_encode.cpp` `EncodeIntraBlockDr`: accepts rectangular blocks for both `transform_type == kIdtx` (all 4/8/16/32 combinations) and `transform_type == kDctDct` (all 4/8/16/32 combinations). DCT uses `HighbdFdctRect`/`HighbdIdctRectAdd`; IDTX uses `HighbdIdtxForward2D`/`HighbdIdtxInverseAdd2D`. Square paths remain unchanged.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - Forward: `av2/encoder/hybrid_fwd_txfm.c:948` `fwd_txfm_c`; `:36/:65/:112/:167` `fwd_txfm_dct2_size4/8/16/32_c`.
  - Inverse: `av2/common/idct.c:643` `inv_txfm_c`; `:30/:57/:95/:142` `inv_txfm_dct2_size4/8/16/32_c`.
  - `av2/common/common_data.h:821,849` forward/inverse shift tables.
  - `av2/common/av2_txfm.h:50-54,84` `NewSqrt2Bits=12`, `NewSqrt2=5793`, `NewInvSqrt2=2896`, `round_shift`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator 1: `tools/golden_gen/avm_dct_rect_golden.cpp`:**
  - Calls real AVM `fwd_txfm_c` / `inv_txfm_c` with `tx_type=DCT_DCT` for all 16 sizes.
  - Output: `generated/avm_dct_rect_golden.h` (117,598 bytes, 16 cases), committed.
  - Cases: 4x4 bd8, 8x8 bd10, 16x16 bd12, 32x32 bd8, 4x8 bd10, 8x4 bd12, 8x16 bd8, 16x8 bd10, 16x32 bd12, 32x16 bd8, 4x16 bd10, 16x4 bd12, 8x32 bd8, 32x8 bd10, 4x32 bd12, 32x4 bd8 (strides 5-36).
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_dct_rect_golden.h bytes=117598 cases=16`
    - `--verify`: `RESULT PASS: generated/avm_dct_rect_golden.h matches AVM v1.0.0 rectangular DCT output (117598 bytes, 16 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 115073`
- **Golden generator 2: `tools/golden_gen/avm_block_dr_rect_dct_golden.cpp`:**
  - Calls real AVM directional prediction, `fwd_txfm_c`/`inv_txfm_c` with `tx_type=DCT_DCT`, and quantizer for 6 rectangular shapes.
  - Output: `generated/avm_block_dr_rect_dct_golden.h` (53,868 bytes, 6 cases), committed.
  - Cases: 4x8 bd8 angle203 adaptive; 8x4 bd10 angle113 non-adaptive; 8x16 bd10 angle45 non-adaptive; 16x8 bd12 angle135 non-adaptive; 16x32 bd12 angle67 non-adaptive; 32x16 bd8 angle157 non-adaptive.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_block_dr_rect_dct_golden.h bytes=53868 cases=6`
    - `--verify`: `RESULT PASS: generated/avm_block_dr_rect_dct_golden.h matches AVM v1.0.0 directional block composition output (53868 bytes, 6 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 51534`

## Test evidence (committed)

### Primitive test: `tests/dct_rect_gpu_test.cpp` (CTest `dct_rect_gpu`)

- Initial RED evidence before `HighbdFdctRect`/`HighbdIdctRectAdd` existed:
  ```
  C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dct_rect_gpu_test.cpp(34,18): error C2039: 'HighbdFdctRect': is not a member of 'av2vk::VulkanCompute'
  C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dct_rect_gpu_test.cpp(52,18): error C2039: 'HighbdIdctRectAdd': is not a member of 'av2vk::VulkanCompute'
  ```
- Range-extension RED (16-size test against the previous 8x16/16x8-only host validation):
  ```
  FAIL: HighbdFdctRect(dct_4x4_bd8): rectangular DCT supports only 8x16 and 16x8
  ```
- GREEN evidence (2026-12-28):
  ```
  case=dct_4x4_bd8 4x4 stride=5 bd=8 fwd[0]=-154/-154 fwd[last]=-616/-616 inv[0]=255/255 inv[last]=168/168 mismatches=0 OK
  case=dct_8x8_bd10 8x8 stride=9 bd=10 fwd[0]=4174/4174 fwd[last]=-2021/-2021 inv[0]=190/190 inv[last]=48/48 mismatches=0 OK
  case=dct_16x16_bd12 16x16 stride=17 bd=12 fwd[0]=8307/8307 fwd[last]=10403/10403 inv[0]=3490/3490 inv[last]=976/976 mismatches=0 OK
  case=dct_32x32_bd8 32x32 stride=33 bd=8 fwd[0]=228/228 fwd[last]=-191/-191 inv[0]=207/207 inv[last]=128/128 mismatches=0 OK
  case=dct_8x16_bd8 8x16 stride=9 bd=8 fwd[0]=-266/-266 fwd[last]=501/501 inv[0]=124/124 inv[last]=112/112 mismatches=0 OK
  case=dct_16x8_bd10 16x8 stride=19 bd=10 fwd[0]=-1239/-1239 fwd[last]=-3870/-3870 inv[0]=703/703 inv[last]=208/208 mismatches=0 OK
  case=dct_4x8_bd10 4x8 stride=6 bd=10 fwd[0]=2946/2946 fwd[last]=-267/-267 inv[0]=424/424 inv[last]=752/752 mismatches=0 OK
  case=dct_8x4_bd12 8x4 stride=11 bd=12 fwd[0]=1583/1583 fwd[last]=3452/3452 inv[0]=1988/1988 inv[last]=2136/2136 mismatches=0 OK
  case=dct_16x32_bd12 16x32 stride=19 bd=12 fwd[0]=7294/7294 fwd[last]=-2738/-2738 inv[0]=1162/1162 inv[last]=2640/2640 mismatches=0 OK
  case=dct_32x16_bd8 32x16 stride=36 bd=8 fwd[0]=-184/-184 fwd[last]=37/37 inv[0]=183/183 inv[last]=32/32 mismatches=0 OK
  case=dct_4x16_bd10 4x16 stride=7 bd=10 fwd[0]=1368/1368 fwd[last]=1080/1080 inv[0]=428/428 inv[last]=592/592 mismatches=0 OK
  case=dct_16x4_bd12 16x4 stride=19 bd=12 fwd[0]=-11239/-11239 fwd[last]=4893/4893 inv[0]=2574/2574 inv[last]=2680/2680 mismatches=0 OK
  case=dct_8x32_bd8 8x32 stride=11 bd=8 fwd[0]=-1659/-1659 fwd[last]=860/860 inv[0]=92/92 inv[last]=144/144 mismatches=0 OK
  case=dct_32x8_bd10 32x8 stride=36 bd=10 fwd[0]=1062/1062 fwd[last]=-2412/-2412 inv[0]=329/329 inv[last]=288/288 mismatches=0 OK
  case=dct_4x32_bd12 4x32 stride=7 bd=12 fwd[0]=-8627/-8627 fwd[last]=1525/1525 inv[0]=1450/1450 inv[last]=1072/1072 mismatches=0 OK
  case=dct_32x4_bd8 32x4 stride=36 bd=8 fwd[0]=-714/-714 fwd[last]=88/88 inv[0]=255/255 inv[last]=175/175 mismatches=0 OK
  dct_rect_gpu_test PASS (16 cases, bit-exact with AVM v1.0.0 rectangular DCT transforms)
  ```

### Composed block test: `tests/block_dr_rect_dct_gpu_test.cpp` (CTest `block_dr_rect_dct_gpu`)

- RED evidence (previous `EncodeIntraBlockDr` rejected rectangular DCT):
  ```
  FAIL: EncodeIntraBlockDr(block4x8_bd8_angle203_luma_adaptive): rectangular DCT supports only 8x16 and 16x8
  ```
- GREEN evidence (6/6 cases):
  ```
  case=block4x8_bd8_angle203_luma_adaptive 4x8 angle=203 idif=1 bd=8 adaptive=1 ncoeff=32 expected_eob=32 got_eob=32 pred[0]=0/0 recon[last]=46/46 mismatches=0 OK
  case=block8x4_bd10_angle113_luma_nonadaptive 8x4 angle=113 idif=1 bd=10 adaptive=0 ncoeff=32 expected_eob=32 got_eob=31 pred[0]=236/236 recon[last]=343/343 mismatches=0 OK
  case=block8x16_bd10_angle45_luma_nonadaptive 8x16 angle=45 idif=1 bd=10 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=237/237 recon[last]=425/425 mismatches=0 OK
  case=block16x8_bd12_angle135_luma_nonadaptive 16x8 angle=135 idif=1 bd=12 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=238/238 recon[last]=530/530 mismatches=0 OK
  case=block16x32_bd12_angle67_luma_nonadaptive 16x32 angle=67 idif=1 bd=12 adaptive=0 ncoeff=512 expected_eob=512 got_eob=512 pred[0]=252/252 recon[last]=910/910 mismatches=0 OK
  case=block32x16_bd8_angle157_luma_nonadaptive 32x16 angle=157 idif=1 bd=8 adaptive=0 ncoeff=512 expected_eob=512 got_eob=512 pred[0]=123/123 recon[last]=161/161 mismatches=0 OK
  block_dr_rect_dct_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 rectangular directional DCT block composition)
  ```
  (Note: `block8x4_bd10_angle113_luma_nonadaptive` has eob 31 because the last coefficient quantizes to zero; the test reported `mismatches=0` for every field.)

- Full suite: `100% tests passed, 0 tests failed out of 158`, `Total Test time (real) = 24.25 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=174 unique_names=161`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,762.28 ms; report 463,145 bytes.

## Limits and next steps

- Sizes with a 64 dimension are excluded from this 2D API (TX_64X64/TX_64X32/TX_32X64 etc.
use the separate 64x64 square API or remain unimplemented).
- Only DCT_DCT and IDTX are implemented; ADST/FDST/DDTX/FDDT and other hybrid transform types remain.
- Tile-group bitstream coding is still missing.
