# Rectangular and square IDTX forward/inverse on Vulkan (`HighbdIdtxForward2D`, `HighbdIdtxInverseAdd2D`) (2026-12-28)

- **Status:** GREEN. The project now implements IDTX for all 16 square/rectangular transform sizes with width and height in `{4, 8, 16, 32}` (TX_4X4 through TX_32X32), including the AVM sqrt2 scaling for odd `log2(width)+log2(height)`. All 16 AVM golden cases match bit-exactly on the RTX 3090 for both forward and inverse+add.
- **Project implementation:**
  - `shaders/idtx_rect.comp`: one invocation, two SSBOs (`src`, `dst`), 40-byte push constants `{width, height, in_stride, out_stride, bit_depth, inverse, scale_w, scale_h, shift1, shift2}`.
    - Forward: height kernel (`scale_h`, `shift1`) then width kernel (`scale_w`, `shift2`), per element: `t = (v*scale_h + off1)>>shift1`, `o = (t*scale_w + off2)>>shift2`.
    - If `(log2(width)+log2(height)) & 1`, forward applies `round_shift((int64_t)o * 5793, 12)`.
    - Inverse: if sqrt2, pre-scales `in_v = round_shift((int64_t)v * 2896, 12)`; clamps to `bd+8` bits; width kernel with `shift1` and clamp to `bd+8` bits; height kernel with `shift2` and clamp to bit depth; then destination add and clip to bit depth.
  - `src/l2_gpurt/include/av2vk/vk_compute.h`, `src/l2_gpurt/vk_compute.cpp`:
    - `bool HighbdIdtxForward2D(const std::vector<int16_t> &input, int stride, int width, int height, std::vector<int32_t> *output)`: validates width/height in `{4,8,16,32}`, `stride >= width`, `input.size() >= (height-1)*stride + width`; output is `width*height` int32 coefficients.
    - `bool HighbdIdtxInverseAdd2D(const std::vector<int32_t> &input, int width, int height, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)`: validates dimensions, bit depth `{8,10,12}`, `dst_stride >= width`, `input.size() >= width*height`; modifies only the active region and preserves padding.
    - Private `DispatchIdtxRect(...)` and `GetIdtxRectParams(width, height, inverse, &scale_w, &scale_h, &shift1, &shift2)`.
  - The previous square-only `HighbdIdtxForward`/`HighbdIdtxInverseAdd` APIs and their 8-case golden remain unchanged and passing.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - Forward: `av2/encoder/hybrid_fwd_txfm.c:363/386/409/432` `fwd_txfm_idtx_size4/8/16/32_c` (scales 128/181/256/362); `av2/encoder/hybrid_fwd_txfm.c:948` `fwd_txfm_c`; `av2/common/common_data.h:821` `fwd_tx_shift[TX_SIZES_ALL][2]`.
  - Inverse: `av2/common/idct.c:207/225/243/261` `inv_txfm_idtx_size4/8/16/32_c`; `av2/common/idct.c:643` `inv_txfm_c`; `av2/common/common_data.h:849` `inv_tx_shift[TX_SIZES_ALL][2]`.
  - sqrt2: `av2/common/av2_txfm.h:50-54` `NewSqrt2Bits=12`, `NewSqrt2=5793`, `NewInvSqrt2=2896`; `:84` `round_shift`.
  - Shift values used (width x height: forward shift1/shift2, inverse shift1/shift2): 4x4 1/10, 7/10; 8x8 2/10, 7/11; 16x16 2/11, 6/13; 32x32 3/12, 6/13; 4x8 and 8x4 1/11, 7/10; 8x16 and 16x8 1/12 or 2/11 respectively, 7/11; 16x32 and 32x16 2/13 or 3/12, 6/12; 4x16 and 16x4 1/11, 6/12; 8x32 and 32x8 1/12 or 3/10, 6/13; 4x32 and 32x4 1/12, 7/11.
  - AVM has no IDTX kernel for size 64 in either dimension (`fwd_transform_1d_c` case 4 handles only DCT2), so width/height 64 are rejected.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_idtx_rect_golden.cpp`):**
  - Links the pinned AVM and calls real `fwd_txfm_c` and `inv_txfm_c` with `tx_type=IDTX` and the matching TX_SIZE.
  - Output: `generated/avm_idtx_rect_golden.h` (118,442 bytes, 16 cases), committed.
  - Cases cover all 16 combinations of width,height in `{4,8,16,32}` with varying strides and bit depths 8/10/12.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_idtx_rect_golden.h bytes=118442 cases=16`
    - `--verify`: `RESULT PASS: generated/avm_idtx_rect_golden.h matches AVM v1.0.0 IDTX output (118442 bytes, 16 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 115819`

## Test evidence (committed)

- Test: `tests/idtx_rect_gpu_test.cpp`, CTest name `idtx_rect_gpu`.
- RED evidence before `HighbdIdtxForward2D` / `HighbdIdtxInverseAdd2D` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\idtx_rect_gpu_test.cpp(34,18): error C2039: 'HighbdIdtxForward2D': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\idtx_rect_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\idtx_rect_gpu_test.cpp(52,18): error C2039: 'HighbdIdtxInverseAdd2D': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\idtx_rect_gpu_test.vcxproj]
```

- First GPU run (shader initially omitted sqrt2 scaling): all 8 even-log2-sum cases passed, all 8 odd-sum cases failed with ratio ~sqrt(2), e.g. `idtx_4x8_bd10 fwd[0]: expected=-1584 got=-1120`, `idtx_32x16_bd8 fwd[0]: expected=284 got=201`. Adding forward `*5793 >> 12` and inverse `*2896 >> 12` made all cases pass.
- GREEN evidence (2026-12-28):

```
case=idtx_4x4_bd8 4x4 stride=5 bd=8 fwd[0]=-544/-544 fwd[last]=-312/-312 inv[0]=227/227 inv[last]=168/168 mismatches=0 OK
case=idtx_8x8_bd10 8x8 stride=9 bd=10 fwd[0]=1080/1080 fwd[last]=1456/1456 inv[0]=230/230 inv[last]=48/48 mismatches=0 OK
case=idtx_16x16_bd12 16x16 stride=17 bd=12 fwd[0]=4336/4336 fwd[last]=672/672 inv[0]=3213/3213 inv[last]=976/976 mismatches=0 OK
case=idtx_32x32_bd8 32x32 stride=33 bd=8 fwd[0]=-428/-428 fwd[last]=-24/-24 inv[0]=230/230 inv[last]=128/128 mismatches=0 OK
case=idtx_4x8_bd10 4x8 stride=6 bd=10 fwd[0]=-1584/-1584 fwd[last]=3496/3496 inv[0]=954/954 inv[last]=720/720 mismatches=0 OK
case=idtx_8x4_bd12 8x4 stride=11 bd=12 fwd[0]=-904/-904 fwd[last]=7647/7647 inv[0]=1889/1889 inv[last]=3128/3128 mismatches=0 OK
case=idtx_8x16_bd8 8x16 stride=11 bd=8 fwd[0]=888/888 fwd[last]=208/208 inv[0]=58/58 inv[last]=208/208 mismatches=0 OK
case=idtx_16x8_bd10 16x8 stride=19 bd=10 fwd[0]=3920/3920 fwd[last]=2168/2168 inv[0]=193/193 inv[last]=240/240 mismatches=0 OK
case=idtx_16x32_bd12 16x32 stride=19 bd=12 fwd[0]=-4096/-4096 fwd[last]=6476/6476 inv[0]=1961/1961 inv[last]=2640/2640 mismatches=0 OK
case=idtx_32x16_bd8 32x16 stride=36 bd=8 fwd[0]=284/284 fwd[last]=400/400 inv[0]=233/233 inv[last]=32/32 mismatches=0 OK
case=idtx_4x16_bd10 4x16 stride=7 bd=10 fwd[0]=1224/1224 fwd[last]=2592/2592 inv[0]=278/278 inv[last]=592/592 mismatches=0 OK
case=idtx_16x4_bd12 16x4 stride=19 bd=12 fwd[0]=-13432/-13432 fwd[last]=-11200/-11200 inv[0]=2837/2837 inv[last]=2680/2680 mismatches=0 OK
case=idtx_8x32_bd8 8x32 stride=11 bd=8 fwd[0]=256/256 fwd[last]=-608/-608 inv[0]=80/80 inv[last]=144/144 mismatches=0 OK
case=idtx_32x8_bd10 32x8 stride=36 bd=10 fwd[0]=-1440/-1440 fwd[last]=2760/2760 inv[0]=278/278 inv[last]=288/288 mismatches=0 OK
case=idtx_4x32_bd12 4x32 stride=7 bd=12 fwd[0]=12056/12056 fwd[last]=-10607/-10607 inv[0]=935/935 inv[last]=1072/1072 mismatches=0 OK
case=idtx_32x4_bd8 32x4 stride=36 bd=8 fwd[0]=280/280 fwd[last]=808/808 inv[0]=255/255 inv[last]=175/175 mismatches=0 OK
idtx_rect_gpu_test PASS (16 cases, bit-exact with AVM v1.0.0 rectangular IDTX transforms)
```

- Full suite: `100% tests passed, 0 tests failed out of 148`, `Total Test time (real) = 23.39 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=168 unique_names=155`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,817.57 ms; report 462,982 bytes.

## Limits and next steps

- Width/height 64 are rejected (AVM has no size-64 IDTX kernel).
- Composed block encode paths still accept only square blocks; rectangular IDTX is available through the standalone 2D Vulkan API.
