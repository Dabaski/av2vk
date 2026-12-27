# Forward 8x8 DCT on Vulkan: `avm_highbd_fdct8x8_c` parity (2026-12-27)

- **Status:** GREEN, all 6 AVM golden cases matched bit-exactly on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/fwd_txfm.c:141` `void avm_highbd_fdct8x8_c(const int16_t *input, tran_low_t *final_output, int stride)`
  - `avm_dsp/txfm_common.h`: `cospi_4_64 = 16069`, `cospi_8_64 = 15137`, `cospi_12_64 = 13623`, `cospi_16_64 = 11585`, `cospi_20_64 = 9102`, `cospi_24_64 = 6270`, `cospi_28_64 = 3196`; `fdct_round_shift(input) = ROUND_POWER_OF_TWO(input, 14)`
  - `avm_dsp/avm_dsp_common.h:61-62`: `tran_high_t = int64_t`, `tran_low_t = int32_t`
  - Algorithm: two passes (columns then rows); each pass runs the 8-point DCT stages 1-4 with 64-bit intermediates; final `final_output[j + i * 8] /= 2` using C signed division (truncation toward zero).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdFdct8x8(const std::vector<int16_t> &input, int stride, std::vector<int32_t> *output)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/fdct8x8.comp`, GLSL compute, one invocation, `GL_EXT_shader_explicit_arithmetic_types_int64`, two storage buffers (`src`, `dst`), 4-byte push constant `stride`.
  - Validation: `stride >= 8`, `input.size() >= 7 * stride + 8`, `output` non-null; output resized to 64 int32 coefficients.
  - The shader uses int64 `tran_high_t` arithmetic and GLSL signed `/ 2` for the final scaling (not a logical shift).

## Golden generator (committed)

- Source: `tools/golden_gen/avm_fdct8x8_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real `avm_highbd_fdct8x8_c`.
- Output: `generated/avm_fdct8x8_golden.h` (6,287 bytes, 6 cases), committed.
- Cases: `zero`, `dc_impulse_1024`, `ramp_8bit` (stride 9), `checker_10bit` (stride 12), `lcg_12bit_stride11`, `flat_minus_1337`.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_fdct8x8_golden.exe --write generated\avm_fdct8x8_golden.h
# WROTE generated\avm_fdct8x8_golden.h bytes=6287 cases=6

build\tools\golden_gen\Release\avm_fdct8x8_golden.exe --verify generated\avm_fdct8x8_golden.h
# RESULT PASS: generated\avm_fdct8x8_golden.h matches AVM v1.0.0 avm_highbd_fdct8x8_c output (6287 bytes, 6 cases)

build\tools\golden_gen\Release\avm_fdct8x8_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 5722
```

## Test evidence (committed)

- Test: `tests/fdct8x8_gpu_test.cpp`, CTest name `fdct8x8_gpu`.
- RED evidence before `HighbdFdct8x8` existed:

```
fdct8x8_gpu_test.cpp(35,18): error C2039: 'HighbdFdct8x8': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=zero stride=10 expected[0]=0 got[0]=0 expected[63]=0 got[63]=0 mismatches=0 OK
case=dc_impulse_1024 stride=10 expected[0]=1024 got[0]=1024 expected[63]=78 got[63]=78 mismatches=0 OK
case=ramp_8bit stride=9 expected[0]=1216 got[0]=1216 expected[63]=0 got[63]=0 mismatches=0 OK
case=checker_10bit stride=12 expected[0]=0 got[0]=0 expected[63]=-26903 got[63]=-26903 mismatches=0 OK
case=lcg_12bit_stride11 stride=11 expected[0]=-685 got[0]=-685 expected[63]=15940 got[63]=15940 mismatches=0 OK
case=flat_minus_1337 stride=10 expected[0]=-85564 got[0]=-85564 expected[63]=0 got[63]=0 mismatches=0 OK
fdct8x8_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 avm_highbd_fdct8x8_c)
```

- Full suite: `100% tests passed, 0 tests failed out of 48`, `Total Test time (real) = 14.63 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- 8x8 inverse DCT and the other transform sizes/types remain.
- The `l6_pipeline` composed path is still 4x4-only.
- No performance measurement yet.
