# General 4x4 inverse DCT_DCT + add on Vulkan: `inv_txfm_c` parity (2026-12-27)

- **Status:** GREEN, 6 AVM golden cases matched bit-exactly on the RTX 3090 (full strided destination buffer), including bit depths 8/10/12, an all-zero coefficient block, and high/low clipping.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/idct.c:643` `void inv_txfm_c(const tran_low_t *input, uint16_t *dest, int stride, const TxfmParam *txfm_param)`
  - `av2/common/idct.c:30` `inv_txfm_dct2_size4_c` using `tx_kernel_dct2_size4` (`av2/common/txb_common.c:404`)
  - `av2/common/common_data.h:849` `inv_tx_shift[TX_4X4] = { 7, 10 }`
  - `av2/common/av2_txfm.h:89` `highbd_clip_pixel_add` -> `clip_pixel_highbd`
  - `avm_dsp/txfm_common.h` `TxfmParam`, `DCT_CONST_BITS`, enums
  - Kernel matrix: `{64,64,64,64; 83,35,-35,-83; 64,-64,-64,64; 35,-83,83,-35}`.
  - For `TX_4X4` the `sqrt2` scaling is not applied (`(log2width + log2height)` is even). Intermediate coefficients are clamped to `bd + 8` bits. First 1D pass uses shift 7, second uses shift 10, then result is added to destination and clipped to bit depth.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdIdct4x4Add(const std::vector<int32_t> &input, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/idct4x4.comp`, GLSL compute, one invocation, two storage buffers (`coeff`, `dest`), 8-byte push constants `{bit_depth, stride}`.
  - Validation: `input.size() >= 16`, `bit_depth` in `{8,10,12}`, `dst_stride >= 4`; `dest` is resized to `4 * dst_stride` if smaller. Only the active 4x4 region is overwritten; padding is preserved.
  - Non-lossless `TX_4X4` `DCT_DCT` path only (no secondary transforms, no DDT, no other transform types).

## Golden generator (committed)

- Source: `tools/golden_gen/avm_idct4x4_golden.cpp`.
- It includes AVM's `avm_dsp/txfm_common.h`, links `build/avm_ref/Release/avm.lib` plus the reference `avmenc` link list, sets `TxfmParam` with `tx_type=DCT_DCT`, `tx_size=TX_4X4`, `lossless=0`, `use_ddt=0`, `bd` 8/10/12, and calls the real `inv_txfm_c`.
- Output: `generated/avm_idct4x4_golden.h` (4,495 bytes, 6 cases), committed.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_idct4x4_golden.exe --write generated\avm_idct4x4_golden.h
# WROTE generated\avm_idct4x4_golden.h bytes=4495 cases=6

build\tools\golden_gen\Release\avm_idct4x4_golden.exe --verify generated\avm_idct4x4_golden.h
# RESULT PASS: generated\avm_idct4x4_golden.h matches AVM v1.0.0 IDCT4x4 output (4495 bytes, 6 cases)

build\tools\golden_gen\Release\avm_idct4x4_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 3789
```

Golden cases: `idct4x4_dctdct_bd8` (stride 5), `idct4x4_dctdct_bd10` (stride 6), `idct4x4_dctdct_bd12` (stride 7), `idct4x4_zero_bd10` (stride 6), `idct4x4_dc_clip_hi_bd10` (stride 7), `idct4x4_dc_clip_lo_bd10` (stride 5).

## Test evidence (committed)

- Test: `tests/idct4x4_gpu_test.cpp`, CTest name `idct4x4_gpu`.
- RED evidence before `HighbdIdct4x4Add` existed:

```
idct4x4_gpu_test.cpp(35,18): error C2039: 'HighbdIdct4x4Add': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=idct4x4_dctdct_bd8 bd=8 stride=5 expected[0]=204 got[0]=204 expected[19]=188 got[19]=188 mismatches=0 OK
case=idct4x4_dctdct_bd10 bd=10 stride=6 expected[0]=980 got[0]=980 expected[23]=644 got[23]=644 mismatches=0 OK
case=idct4x4_dctdct_bd12 bd=12 stride=7 expected[0]=2514 got[0]=2514 expected[27]=3904 got[27]=3904 mismatches=0 OK
case=idct4x4_zero_bd10 bd=10 stride=6 expected[0]=415 got[0]=415 expected[23]=312 got[23]=312 mismatches=0 OK
case=idct4x4_dc_clip_hi_bd10 bd=10 stride=7 expected[0]=1023 got[0]=1023 expected[27]=1000 got[27]=1000 mismatches=0 OK
case=idct4x4_dc_clip_lo_bd10 bd=10 stride=5 expected[0]=0 got[0]=0 expected[19]=24 got[19]=24 mismatches=0 OK
idct4x4_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 inv_txfm_c TX_4X4 DCT_DCT)
```

- Full suite: `100% tests passed, 0 tests failed out of 45`, `Total Test time (real) = 15.92 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only `TX_4X4` `DCT_DCT` non-lossless inverse with `use_ddt = 0` and no secondary transforms. Other transform sizes and types (ADST/FDST/DDTX/FDDT/IDTX, hybrid 2D dispatch, IST) remain.
- The `l6_pipeline` composed path still uses IWHT4x4 for reconstruction; wiring general IDCT into the pipeline is a future slice.
- No performance measurement yet.
