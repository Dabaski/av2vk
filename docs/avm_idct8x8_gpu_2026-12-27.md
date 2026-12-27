# General 8x8 inverse DCT_DCT + add on Vulkan: `inv_txfm_c` parity (2026-12-27)

- **Status:** GREEN, 6 AVM golden cases matched bit-exactly on the RTX 3090 (full strided destination buffer), including bit depths 8/10/12, an all-zero coefficient block, and high/low clipping.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/idct.c:643` `inv_txfm_c(const tran_low_t *input, uint16_t *dest, int stride, const TxfmParam *txfm_param)`
  - `av2/common/idct.c:57` `inv_txfm_dct2_size8_c` using `tx_kernel_dct2_size8` (`av2/common/txb_common.c:411`)
  - `av2/common/common_data.h` `inv_tx_shift[TX_8X8] = { 7, 11 }`
  - `av2/common/av2_txfm.h:89` `highbd_clip_pixel_add` -> `clip_pixel_highbd`
  - Kernel matrix `tx_kernel_dct2_size8[INV_TXFM][0]`: rows `{64,64,64,64,64,64,64,64}`, `{89,75,50,18,-18,-50,-75,-89}`, `{83,35,-35,-83,-83,-35,35,83}`, `{75,-18,-89,-50,50,89,18,-75}`, `{64,-64,-64,64,64,-64,-64,64}`, `{50,-89,18,75,-75,-18,89,-50}`, `{35,-83,83,-35,-35,83,-83,35}`, `{18,-50,75,-89,89,-75,50,-18}`.
  - Algorithm: clamp input to `bd + 8` bits; first 1D inverse pass with shift 7; second pass with shift 11 and coefficient clamp to `[-2^bd, 2^bd - 1]`; add to destination and clip to bit depth. For `TX_8X8` the `sqrt2` scaling is not applied (log2 width + log2 height = 6, even).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdIdct8x8Add(const std::vector<int32_t> &input, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/idct8x8.comp`, GLSL compute, one invocation, two storage buffers (`coeff`, `dest`), 8-byte push constants `{bit_depth, stride}`.
  - Validation: `input.size() >= 64`, `bit_depth` in `{8,10,12}`, `dst_stride >= 8`; `dest` resized to `8 * dst_stride` if smaller. Only the active 8x8 region is overwritten; padding is preserved.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_idct8x8_golden.cpp`.
- It includes AVM's `avm_dsp/txfm_common.h`, links `build/avm_ref/Release/avm.lib` plus the reference `avmenc` link list, sets `TxfmParam` with `tx_type=DCT_DCT`, `tx_size=TX_8X8`, `lossless=0`, `use_ddt=0`, `bd` 8/10/12, and calls the real `inv_txfm_c`.
- Output: `generated/avm_idct8x8_golden.h` (9,137 bytes, 6 cases), committed.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_idct8x8_golden.exe --write generated\avm_idct8x8_golden.h
# WROTE generated\avm_idct8x8_golden.h bytes=9137 cases=6

build\tools\golden_gen\Release\avm_idct8x8_golden.exe --verify generated\avm_idct8x8_golden.h
# RESULT PASS: generated\avm_idct8x8_golden.h matches AVM v1.0.0 IDCT8x8 output (9137 bytes, 6 cases)

build\tools\golden_gen\Release\avm_idct8x8_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 8409
```

Golden cases: `idct8x8_dctdct_bd8` (stride 9), `idct8x8_dctdct_bd10` (stride 10), `idct8x8_dctdct_bd12` (stride 11), `idct8x8_zero_bd10` (stride 10), `idct8x8_dc_clip_hi_bd10` (stride 11), `idct8x8_dc_clip_lo_bd10` (stride 9).

## Test evidence (committed)

- Test: `tests/idct8x8_gpu_test.cpp`, CTest name `idct8x8_gpu`.
- RED evidence before `HighbdIdct8x8Add` existed:

```
idct8x8_gpu_test.cpp(35,18): error C2039: 'HighbdIdct8x8Add': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=idct8x8_dctdct_bd8 bd=8 stride=9 expected[0]=5 got[0]=5 expected[71]=95 got[71]=95 mismatches=0 OK
case=idct8x8_dctdct_bd10 bd=10 stride=10 expected[0]=969 got[0]=969 expected[79]=751 got[79]=751 mismatches=0 OK
case=idct8x8_dctdct_bd12 bd=12 stride=11 expected[0]=76 got[0]=76 expected[87]=775 got[87]=775 mismatches=0 OK
case=idct8x8_zero_bd10 bd=10 stride=10 expected[0]=186 got[0]=186 expected[79]=343 got[79]=343 mismatches=0 OK
case=idct8x8_dc_clip_hi_bd10 bd=10 stride=11 expected[0]=1023 got[0]=1023 expected[87]=1000 got[87]=1000 mismatches=0 OK
case=idct8x8_dc_clip_lo_bd10 bd=10 stride=9 expected[0]=0 got[0]=0 expected[71]=24 got[71]=24 mismatches=0 OK
idct8x8_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 inv_txfm_c TX_8X8 DCT_DCT)
```

- Full suite: `100% tests passed, 0 tests failed out of 51`, `Total Test time (real) = 14.84 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only `TX_8X8` `DCT_DCT` non-lossless inverse with `use_ddt = 0` and no secondary transforms. Other transform sizes/types remain.
- The `l6_pipeline` composed path is still 4x4-only.
- No performance measurement yet.
