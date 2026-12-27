# First AV2 transform on Vulkan: `avm_fdct4x4_c` parity (2026-12-27)

- **Status:** GREEN, first `l3_transforms` primitive is bit-exact against pinned AVM v1.0.0 on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/fwd_txfm.c`: `void avm_fdct4x4_c(const int16_t *input, tran_low_t *output, int stride)`.
  - `avm_dsp/avm_dsp_common.h:61-62`: `typedef int64_t tran_high_t;` and `typedef int32_t tran_low_t;`.
  - `avm_dsp/txfm_common.h`: `DCT_CONST_BITS = 14`, `cospi_8_64 = 15137`, `cospi_16_64 = 11585`, `cospi_24_64 = 6270`; `fdct_round_shift(input) = ROUND_POWER_OF_TWO(input, 14)`.
  - `avm_ports/mem.h:43`: `#define ROUND_POWER_OF_TWO(value, n) (((value) + (((1 << (n)) >> 1))) >> (n))`.
  - Algorithm: two transform/transpose passes over the 4x4 block (columns first, then rows), using 64-bit intermediates, followed by `output[j + i*4] = (output[j + i*4] + 1) >> 2` for all coefficients.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::Fdct4x4(const std::vector<int16_t> &input, int stride, std::vector<int32_t> *output)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/fdct4x4.comp`, GLSL compute, `local_size_x = local_size_y = local_size_z = 1`, `GL_EXT_shader_explicit_arithmetic_types_int64`, two storage-buffer bindings (`src` coefficients, `dst` 16 output coefficients), push constant `stride`.
  - `VulkanCompute::Initialize` now resolves `vkGetPhysicalDeviceFeatures` and enables `VkPhysicalDeviceFeatures::shaderInt64` when supported (`vulkaninfo` reports `shaderInt64 = true` on this RTX 3090). The shader uses `int64_t` for AVM's `tran_high_t` intermediates.
  - The host sign-extends the int16 residual plane to int32 storage-buffer words, dispatches one invocation, waits for `vkQueueWaitIdle`, and reads back 16 int32 coefficients.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_fdct4x4_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM `avm_fdct4x4_c` for every expected output.
- Output: `generated/avm_fdct4x4_golden.h` (3,157 bytes, 6 cases), committed.
- Cases include: all-zero; a single 1024 impulse; an 8-bit ramp with stride 6; a 10-bit checkerboard; deterministic 12-bit pseudo-random residuals with stride 5; and a flat `-1337` residual with stride 7.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_fdct4x4_golden.exe --write generated\avm_fdct4x4_golden.h
# WROTE generated\avm_fdct4x4_golden.h bytes=3157 cases=6

build\tools\golden_gen\Release\avm_fdct4x4_golden.exe --verify generated\avm_fdct4x4_golden.h
# RESULT PASS: generated\avm_fdct4x4_golden.h matches AVM v1.0.0 avm_fdct4x4_c output (3157 bytes, 6 cases)

build\tools\golden_gen\Release\avm_fdct4x4_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 2610
```

## Vulkan test (committed)

- Test: `tests/fdct4x4_gpu_test.cpp`, CTest name `fdct4x4_gpu`.
- RED evidence before `VulkanCompute::Fdct4x4` existed:

```
fdct4x4_gpu_test.cpp(37,18): error C2039: 'Fdct4x4': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=zero stride=8 expected[0]=0 got[0]=0 expected[15]=0 got[15]=0 mismatches=0 OK
case=dc_impulse_1024 stride=8 expected[0]=2048 got[0]=2048 expected[15]=600 got[15]=600 mismatches=0 OK
case=ramp_8bit stride=6 expected[0]=-992 got[0]=-992 expected[15]=0 got[15]=0 mismatches=0 OK
case=checker_10bit stride=8 expected[0]=0 got[0]=0 expected[15]=-13985 got[15]=-13985 mismatches=0 OK
case=lcg_12bit_stride5 stride=5 expected[0]=-10310 got[0]=-10310 expected[15]=-21042 got[15]=-21042 mismatches=0 OK
case=flat_minus_1337 stride=7 expected[0]=-42782 got[0]=-42782 expected[15]=0 got[15]=0 mismatches=0 OK
fdct4x4_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 avm_fdct4x4_c)
```

- Full suite: `100% tests passed, 0 tests failed out of 20`, `Total Test time (real) = 11.97 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only `avm_fdct4x4_c` is ported. Other transform sizes and inverse transforms, quantization, and the transform selection logic remain to be built.
- Each call creates and destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously. This is correctness-first Phase 1 code; batching/caching is Phase 2.
- No performance measurement yet.
