# First inverse transform on Vulkan: lossless 4x4 inverse Walsh-Hadamard (2026-12-27)

- **Status:** GREEN, all 12 AVM golden cases matched bit-exactly on the RTX 3090, including full strided destination buffers.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/av2_inv_txfm2d.c:19` `void av2_highbd_iwht4x4_16_add_c(const tran_low_t *input, uint16_t *dest, int stride, int bd)`
  - `av2/common/av2_inv_txfm2d.c:230` `void av2_highbd_iwht4x4_1_add_c(const tran_low_t *in, uint16_t *dest, int dest_stride, int bd)`
  - `av2/common/idct.c:817` `av2_highbd_iwht4x4_add`: if `eob > 1` call `av2_highbd_iwht4x4_16_add`, else `av2_highbd_iwht4x4_1_add`.
  - `avm_dsp/txfm_common.h:23` `UNIT_QUANT_SHIFT = 3`.
  - `av2/common/av2_txfm.h:89` `highbd_clip_pixel_add(dest, trans, bd)` -> `clip_pixel_highbd(dest + (int)trans, bd)`. `CONFIG_COEFFICIENT_RANGE_CHECKING = 0` and `DO_RANGE_CHECK_CLAMP = 0` in this build, so `range_check_value` is a no-op.
  - Algorithm: 4-point reversible orthonormal inverse Walsh-Hadamard: rows (`ip[0..3] >> 3`, butterfly with `e1 = (a1 - d1) >> 1`), then columns, then add to destination and clip to 8/10/12-bit.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdIwht4x4(const std::vector<int32_t> &input, int eob, int bit_depth, int dst_stride, std::vector<uint16_t> *dest)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/iwht4x4.comp`, GLSL compute, one invocation, two storage buffers (`coeff`, `dest`), push constants `{use16, bit_depth, stride}`. `use16 = eob > 1`.
  - The shader writes only the active 4x4 region; destination padding columns are preserved. It uses a local `tmp[16]` array (renamed from `output`, which is reserved in GLSL).
  - Host validation: `input.size() >= 16`, `bit_depth` in `{8,10,12}`, `dst_stride >= 4`; `dest` is resized to `4 * dst_stride` if smaller.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_iwht4x4_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM `_16_add_c` or `_1_add_c` according to eob (matching `av2_highbd_iwht4x4_add`).
- Output: `generated/avm_iwht4x4_golden.h` (8,299 bytes, 12 cases), committed. Each case stores the 16 input coefficients, the full pre-existing destination plane (4 x stride with stride in 5..7), and AVM's expected post-add destination plane.
- Cases cover `eob` in `{0, 1, 2, 16}` at bit depths `8, 10, 12`.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_iwht4x4_golden.exe --write generated\avm_iwht4x4_golden.h
# WROTE generated\avm_iwht4x4_golden.h bytes=8299 cases=12

build\tools\golden_gen\Release\avm_iwht4x4_golden.exe --verify generated\avm_iwht4x4_golden.h
# RESULT PASS: generated\avm_iwht4x4_golden.h matches AVM v1.0.0 IWHT4x4 output (8299 bytes, 12 cases)

build\tools\golden_gen\Release\avm_iwht4x4_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 7088
```

## Test evidence (committed)

- Test: `tests/iwht4x4_gpu_test.cpp`, CTest name `iwht4x4_gpu`.
- RED evidence before `HighbdIwht4x4` existed:

```
iwht4x4_gpu_test.cpp(36,18): error C2039: 'HighbdIwht4x4': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27), final lines:

```
case=iwht_eob0_bd10 eob=0 bd=10 stride=6 expected[0]=375 got[0]=375 mismatches=0 OK
case=iwht_eob1_bd10 eob=1 bd=10 stride=7 expected[0]=739 got[0]=739 mismatches=0 OK
case=iwht_eob2_bd10 eob=2 bd=10 stride=5 expected[0]=300 got[0]=300 mismatches=0 OK
case=iwht_eob16_bd10 eob=16 bd=10 stride=6 expected[0]=133 got[0]=133 mismatches=0 OK
case=iwht_eob0_bd12 eob=0 bd=12 stride=7 expected[0]=2207 got[0]=2207 mismatches=0 OK
case=iwht_eob1_bd12 eob=1 bd=12 stride=5 expected[0]=3086 got[0]=3086 mismatches=0 OK
case=iwht_eob2_bd12 eob=2 bd=12 stride=6 expected[0]=2466 got[0]=2466 mismatches=0 OK
case=iwht_eob16_bd12 eob=16 bd=12 stride=7 expected[0]=3393 got[0]=3393 mismatches=0 OK
iwht4x4_gpu_test PASS (12 cases, bit-exact with AVM v1.0.0 highbd IWHT4x4)
```

- Full suite: `100% tests passed, 0 tests failed out of 32`, `Total Test time (real) = 12.67 sec` (final run; 12.64 s earlier).
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only the lossless 4x4 IWHT inverse path is ported. The general inverse 2D transforms (`inv_txfm_c` and the DCT/ADST/FDST/DDTX/FDDT/IDTX kernels) remain to be ported.
- One invocation processes one block; each call creates and destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously. Correctness-first Phase 1 only.
- No performance measurement yet.
