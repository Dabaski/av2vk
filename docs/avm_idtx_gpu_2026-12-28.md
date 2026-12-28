# IDTX (identity transform) forward and inverse + add on Vulkan (2026-12-28)

- **Status:** GREEN. The project now implements the AVM IDTX transform family for square TX_4X4, TX_8X8, TX_16X16 and TX_32X32. All 8 AVM golden cases (forward and inverse+add, bit depths 8/10/12, strides with preserved padding) match bit-exactly on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/encoder/hybrid_fwd_txfm.c:363` `fwd_txfm_idtx_size4_c` (scale 128)
  - `av2/encoder/hybrid_fwd_txfm.c:386` `fwd_txfm_idtx_size8_c` (scale 181)
  - `av2/encoder/hybrid_fwd_txfm.c:409` `fwd_txfm_idtx_size16_c` (scale 256)
  - `av2/encoder/hybrid_fwd_txfm.c:432` `fwd_txfm_idtx_size32_c` (scale 362)
  - `av2/common/idct.c:207/225/243/261` `inv_txfm_idtx_size4/8/16/32_c`
  - `av2/common/common_data.h` shift tables: forward TX_4X4 `{1, 10}`, TX_8X8 `{2, 10}`, TX_16X16 `{2, 11}`, TX_32X32 `{3, 12}`; inverse TX_4X4 `{7, 10}`, TX_8X8 `{7, 11}`, TX_16X16 `{6, 13}`, TX_32X32 `{6, 13}`.
  - Inverse semantics from `inv_txfm_c`: clamp input to `bd+8` bits, first IDTX pass with clamp to `bd+8` bits, second pass with clamp to `[-2^bd, 2^bd - 1]`, then destination add and clip to bit depth (`highbd_clip_pixel_add`, `av2/common/av2_txfm.h:89`).
  - AVM has no IDTX kernel for TX_64X64 (`fwd_transform_1d_c` case 4 handles only DCT2), so size 64 is not part of this API.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l2_gpurt/include/av2vk/vk_compute.h`, `src/l2_gpurt/vk_compute.cpp`:
    - `bool VulkanCompute::HighbdIdtxForward(const std::vector<int16_t> &input, int stride, int size, std::vector<int32_t> *output)`: validates `size` in `{4, 8, 16, 32}`, `stride >= size`, `input.size() >= (size - 1) * stride + size`; output is resized to `size * size` int32 coefficients.
    - `bool VulkanCompute::HighbdIdtxInverseAdd(const std::vector<int32_t> &input, int size, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)`: validates `size`, `bit_depth` in `{8, 10, 12}`, `dst_stride >= size`, `input.size() >= size * size`; modifies only the active `size x size` region over `dest` (padding preserved, destination grown if smaller).
    - Private `DispatchIdtx(input, in_stride, size, bit_depth, inverse, out_stride, output)` builds and dispatches the shared pipeline.
  - Shader: `shaders/idtx.comp`, GLSL compute, one invocation, two SSBOs (`src`, `dst`), 20-byte push constants `{size, in_stride, out_stride, bit_depth, inverse}`. For square IDTX blocks the two separable passes reduce to per-coefficient scaling with the same scale; the shader implements both passes with the AVM rounding offsets, shifts and intermediate clamps.
- **Golden generator (`tools/golden_gen/avm_idtx_golden.cpp`):**
  - Includes AVM `avm_dsp/txfm_common.h`, links `avm.lib` plus the reference link list, sets `TxfmParam{tx_type=IDTX, tx_size=TX_4X4/8X8/16X16/32X32, lossless=0, use_ddt=0, eob=size*size}`, calls real `fwd_txfm_c` for expected coefficients and real `inv_txfm_c` for the expected reconstructed/add result.
  - Output: `generated/avm_idtx_golden.h` (81,672 bytes, 8 cases), committed.
  - Cases: `idtx_4x4_bd8`, `idtx_4x4_bd12`, `idtx_8x8_bd10`, `idtx_8x8_bd8`, `idtx_16x16_bd12`, `idtx_16x16_bd8`, `idtx_32x32_bd10`, `idtx_32x32_bd8`; each has a strided input, expected forward coefficients, separate inverse coefficients, and a before/after destination plane.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_idtx_golden.h bytes=81672 cases=8`
    - `--verify`: `RESULT PASS: generated\avm_idtx_golden.h matches AVM v1.0.0 IDTX output (81672 bytes, 8 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 80503`

## Test evidence (committed)

- Test: `tests/idtx_gpu_test.cpp`, CTest name `idtx_gpu`.
- RED evidence before `HighbdIdtxForward` / `HighbdIdtxInverseAdd` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\idtx_gpu_test.cpp(36,18): error C2039: 'HighbdIdtxForward': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\idtx_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\idtx_gpu_test.cpp(57,18): error C2039: 'HighbdIdtxInverseAdd': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\idtx_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=idtx_4x4_bd8 size=4 stride=5 bd=8 fwd[0]=-544/-544 fwd[last]=-312/-312 inv[0]=227/227 inv[last]=168/168 mismatches=0 OK
case=idtx_4x4_bd12 size=4 stride=7 bd=12 fwd[0]=-4160/-4160 fwd[last]=-13712/-13712 inv[0]=3904/3904 inv[last]=1288/1288 mismatches=0 OK
case=idtx_8x8_bd10 size=8 stride=9 bd=10 fwd[0]=192/192 fwd[last]=-1048/-1048 inv[0]=1001/1001 inv[last]=64/64 mismatches=0 OK
case=idtx_8x8_bd8 size=8 stride=11 bd=8 fwd[0]=-856/-856 fwd[last]=-544/-544 inv[0]=158/158 inv[last]=240/240 mismatches=0 OK
case=idtx_16x16_bd12 size=16 stride=17 bd=12 fwd[0]=-11448/-11448 fwd[last]=-3384/-3384 inv[0]=1935/1935 inv[last]=1008/1008 mismatches=0 OK
case=idtx_16x16_bd8 size=16 stride=18 bd=8 fwd[0]=-376/-376 fwd[last]=520/520 inv[0]=63/63 inv[last]=160/160 mismatches=0 OK
case=idtx_32x32_bd10 size=32 stride=33 bd=10 fwd[0]=-1696/-1696 fwd[last]=1524/1524 inv[0]=261/261 inv[last]=432/432 mismatches=0 OK
case=idtx_32x32_bd8 size=32 stride=35 bd=8 fwd[0]=48/48 fwd[last]=-12/-12 inv[0]=19/19 inv[last]=64/64 mismatches=0 OK
idtx_gpu_test PASS (8 cases, bit-exact with AVM v1.0.0 IDTX transforms)
```

- Full suite: `100% tests passed, 0 tests failed out of 116`, `Total Test time (real) = 21.79 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=149 unique_names=137`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,969.43 ms; report 462,474 bytes.

## Limits and next steps

- Square TX_4X4/8X8/16X16/32X32 only; rectangular IDTX sizes and TX_64X64 IDTX are not exposed (AVM has no TX_64X64 IDTX kernel).
- The IDTX primitives are not yet selectable through `IntraBlock4x4Params` or the frame loop; the composed block paths currently use DCT_DCT (or FWHT for 4x4 lossless).
