# Rectangular DCT_DCT for 8x16 and 16x8 on Vulkan (`HighbdFdctRect`, `HighbdIdctRectAdd`, composed `EncodeIntraBlockDr`) (2026-12-28)

- **Status:** GREEN. The project now implements forward and inverse DCT_DCT for rectangular TX_8X16 and TX_16X8, and `EncodeIntraBlockDr` can compose rectangular 8x16 / 16x8 directional-predicted blocks with DCT_DCT (in addition to IDTX for all 4/8/16/32 combinations). Both transform golden cases and both composed golden cases match AVM v1.0.0 bit-exactly on the RTX 3090.
- **Project implementation:**
  - `shaders/dct_rect.comp`: one invocation, two SSBOs, 24-byte push constants `{width, height, in_stride, out_stride, bit_depth, inverse}`.
    - Forward: height kernel then width kernel. First pass shifts `{1,12}` for TX_8X16 or `{2,11}` for TX_16X8; second pass writes `dst[j*out_stride+k]`. Both sizes have odd `log2(width)+log2(height)` and apply `round_shift((int64)v * 5793, 12)` after the two passes.
    - Inverse: applies `round_shift((int64)v * 2896, 12)` before clamping to `bd+8` bits; width kernel first (shift 7, clamp to `bd+8` bits), then height kernel (shift 11, clamp to bit depth), then destination add and clip.
  - `src/l2_gpurt/include/av2vk/vk_compute.h`, `src/l2_gpurt/vk_compute.cpp`:
    - `bool HighbdFdctRect(const std::vector<int16_t> &input, int stride, int width, int height, std::vector<int32_t> *output)`
    - `bool HighbdIdctRectAdd(const std::vector<int32_t> &input, int width, int height, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)`
    - Private `DispatchDctRect`; `shaders/dct_rect.comp` registered in `src/l2_gpurt/CMakeLists.txt`.
  - `src/l6_pipeline/block_encode.cpp` `EncodeIntraBlockDr`:
    - Non-square blocks with `transform_type == kIdtx` continue to use `HighbdIdtxForward2D`/`HighbdIdtxInverseAdd2D` for all width/height combinations in `{4,8,16,32}`.
    - Non-square blocks with `transform_type == kDctDct` are now accepted for `(width,height)` = `(8,16)` or `(16,8)` and use `HighbdFdctRect`/`HighbdIdctRectAdd`.
    - Other rectangular sizes and transform types are still rejected.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/encoder/hybrid_fwd_txfm.c:948` `fwd_txfm_c`; `:65` `fwd_txfm_dct2_size8_c`; `:112` `fwd_txfm_dct2_size16_c`.
  - `av2/common/idct.c:643` `inv_txfm_c`; `:57` `inv_txfm_dct2_size8_c`; `:95` `inv_txfm_dct2_size16_c`.
  - `av2/common/common_data.h:821,849` shifts: TX_8X16 forward `{1,12}` inverse `{7,11}`; TX_16X8 forward `{2,11}` inverse `{7,11}`.
  - `av2/common/av2_txfm.h:50-54,84` `NewSqrt2Bits=12`, `NewSqrt2=5793`, `NewInvSqrt2=2896`, `round_shift`.
  - Kernel tables `tx_kernel_dct2_size8` / `_size16` (`av2/common/txb_common.c:419,442`); FWD and INV planes compared: identical, 64/64 and 256/256 ints, diff count 0.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator 1: `tools/golden_gen/avm_dct_rect_golden.cpp`:**
  - Calls real AVM `fwd_txfm_c` and `inv_txfm_c` with `tx_type=DCT_DCT` for TX_8X16 and TX_16X8.
  - Output: `generated/avm_dct_rect_golden.h` (18,727 bytes, 4 cases), committed.
  - Cases: `dct_8x16_bd8` (stride 9), `dct_16x8_bd10` (stride 19), `dct_8x16_bd12` (stride 11), `dct_16x8_bd8` (stride 17).
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_dct_rect_golden.h bytes=18727 cases=4`
    - `--verify`: `RESULT PASS: generated\avm_dct_rect_golden.h matches AVM v1.0.0 rectangular DCT output (18727 bytes, 4 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 17996`
- **Golden generator 2: `tools/golden_gen/avm_block_dr_rect_dct_golden.cpp`:**
  - Calls real AVM `av2_build_intra_predictors_high_default` then `fwd_txfm_c`/`inv_txfm_c` with `tx_type=DCT_DCT`, plus AVM quantizer, for rectangular 8x16 and 16x8 blocks.
  - Output: `generated/avm_block_dr_rect_dct_golden.h` (12,789 bytes, 2 cases), committed.
  - Cases: `block8x16_bd10_angle45_luma_nonadaptive` (eob 128, pred[0]=237, recon[last]=425), `block16x8_bd12_angle135_luma_nonadaptive` (eob 128, pred[0]=238, recon[last]=530).
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_block_dr_rect_dct_golden.h bytes=12789 cases=2`
    - `--verify`: `RESULT PASS: generated\avm_block_dr_rect_dct_golden.h matches AVM v1.0.0 directional block composition output (12789 bytes, 2 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 11902`

## Test evidence (committed)

### Primitive test: `tests/dct_rect_gpu_test.cpp` (CTest `dct_rect_gpu`)

- RED evidence before `HighbdFdctRect`/`HighbdIdctRectAdd` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dct_rect_gpu_test.cpp(34,18): error C2039: 'HighbdFdctRect': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\dct_rect_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\dct_rect_gpu_test.cpp(52,18): error C2039: 'HighbdIdctRectAdd': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\dct_rect_gpu_test.vcxproj]
```

- GREEN evidence:

```
case=dct_8x16_bd8 8x16 stride=9 bd=8 fwd[0]=-470/-470 fwd[last]=-430/-430 inv[0]=53/53 inv[last]=48/48 mismatches=0 OK
case=dct_16x8_bd10 16x8 stride=19 bd=10 fwd[0]=-410/-410 fwd[last]=802/802 inv[0]=1023/1023 inv[last]=144/144 mismatches=0 OK
case=dct_8x16_bd12 8x16 stride=11 bd=12 fwd[0]=13826/13826 fwd[last]=5961/5961 inv[0]=3695/3695 inv[last]=1424/1424 mismatches=0 OK
case=dct_16x8_bd8 16x8 stride=17 bd=8 fwd[0]=253/253 fwd[last]=-54/-54 inv[0]=37/37 inv[last]=16/16 mismatches=0 OK
dct_rect_gpu_test PASS (4 cases, bit-exact with AVM v1.0.0 rectangular DCT transforms)
```

### Composed block test: `tests/block_dr_rect_dct_gpu_test.cpp` (CTest `block_dr_rect_dct_gpu`)

- RED evidence: test compiled against the previous `EncodeIntraBlockDr` and failed at runtime because rectangular DCT was rejected:

```
FAIL: EncodeIntraBlockDr(block8x16_bd10_angle45_luma_nonadaptive):
```

- GREEN evidence:

```
case=block8x16_bd10_angle45_luma_nonadaptive 8x16 angle=45 idif=1 bd=10 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=237/237 recon[last]=425/425 mismatches=0 OK
case=block16x8_bd12_angle135_luma_nonadaptive 16x8 angle=135 idif=1 bd=12 adaptive=0 ncoeff=128 expected_eob=128 got_eob=128 pred[0]=238/238 recon[last]=530/530 mismatches=0 OK
block_dr_rect_dct_gpu_test PASS (2 cases, bit-exact with AVM v1.0.0 rectangular directional DCT block composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 158`, `Total Test time (real) = 24.31 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=173 unique_names=160`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,815.66 ms; report 463,120 bytes.

## Limits and next steps

- Rectangular DCT is implemented only for 8x16 and 16x8; other rectangular sizes (4x8, 8x4, 4x16, 16x4, 4x32, 32x4, 8x32, 32x8, 16x32, 32x16) remain unavailable.
- Only DCT_DCT and IDTX are implemented; ADST/FDST/DDTX/FDDT and other hybrid transform types remain.
- Tile-group bitstream coding is still missing.
