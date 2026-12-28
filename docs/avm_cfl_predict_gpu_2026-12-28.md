# CFL prediction core on Vulkan (`HighbdCflPredict`) (2026-12-28)

- **Status:** GREEN. The project has a Vulkan implementation of AVM's chroma-from-luma prediction core for 16-bit pixels. All 5 AVM golden cases (4x4 through 32x32, bit depths 8/10/12, positive, negative and zero alpha) match bit-exactly on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/cfl.c:184` `av2_cfl_predict_hbd_c`
  - `av2/common/cfl.h:185` `get_scaled_luma_q0`: `scaled_luma_q6 = alpha_q3 * pred_buf_q3`; `delta = ROUND_POWER_OF_TWO_SIGNED(scaled_luma_q6, 6 + CFL_ADD_BITS_ALPHA)`
  - `av2/common/cfl.h:19` `CFL_ADD_BITS_ALPHA = 5` (shift 11)
  - `av2/common/blockd.h:1736` `CFL_BUF_LINE = 128`
  - `avm_ports/mem.h:43-46` `ROUND_POWER_OF_TWO` / `ROUND_POWER_OF_TWO_SIGNED`
  - `avm_dsp/avm_dsp_common.h:84` `clip_pixel_highbd`
  - Formula per pixel: `dst = clip_pixel_highbd(dst + ROUND_POWER_OF_TWO_SIGNED(alpha_q3 * ac_q3, 11), bit_depth)`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`:
    `bool VulkanCompute::HighbdCflPredict(const std::vector<int16_t> &ac_q3, int ac_stride, int width, int height, int alpha_q3, int dst_stride, std::vector<uint16_t> *dst)`.
  - Validation: `width > 0`, `height > 0`, `ac_stride >= width`, `ac_q3.size() >= (height - 1) * ac_stride + width`, `bit_depth` in `{8, 10, 12}`, `dst_stride >= width`, `dst` non-null. `dst` is grown to `height * dst_stride` if smaller; active pixels are updated, padding preserved.
  - Shader `shaders/cfl_predict.comp`: one invocation, two SSBOs (`ac`, `dst`), 24-byte push constants `{width, height, ac_stride, dst_stride, alpha_q3, bit_depth}`. Implements `ROUND_POWER_OF_TWO_SIGNED` exactly: `value < 0 ? -(((-value) + 1024) >> 11) : (value + 1024) >> 11`, then `clamp(dst + delta, 0, (1<<bit_depth)-1)`.
- **Golden generator (`tools/golden_gen/avm_cfl_golden.cpp`):**
  - Declares `av2_cfl_predict_hbd_c`, links `avm.lib` plus the reference link list, and calls the real AVM function with `CFL_BUF_LINE = 128` AC stride.
  - Output: `generated/avm_cfl_golden.h` (71,064 bytes, 5 cases), committed.
  - Cases: `cfl_4x4_bd8_alpha3`, `cfl_8x8_bd10_alpha_m7`, `cfl_16x8_bd12_alpha11`, `cfl_32x32_bd8_alpha0`, `cfl_32x16_bd10_alpha_m15`.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_cfl_golden.h bytes=71064 cases=5`
    - `--verify`: `RESULT PASS: generated\avm_cfl_golden.h matches AVM v1.0.0 CFL prediction output (71064 bytes, 5 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 70444`

## Test evidence (committed)

- Test: `tests/cfl_predict_gpu_test.cpp`, CTest name `cfl_predict_gpu`.
- RED evidence before `HighbdCflPredict` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\cfl_predict_gpu_test.cpp(35,18): error C2039: 'HighbdCflPredict': is not a member of 'av2vk::VulkanCompute' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\cfl_predict_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=cfl_4x4_bd8_alpha3 4x4 bd=8 alpha_q3=3 stride=5 before[0]=60 after[0]=60/60 after[19]=101/101 mismatches=0 OK
case=cfl_8x8_bd10_alpha_m7 8x8 bd=10 alpha_q3=-7 stride=10 before[0]=793 after[0]=795/795 after[79]=562/562 mismatches=0 OK
case=cfl_16x8_bd12_alpha11 16x8 bd=12 alpha_q3=11 stride=19 before[0]=758 after[0]=750/750 after[151]=1227/1227 mismatches=0 OK
case=cfl_32x32_bd8_alpha0 32x32 bd=8 alpha_q3=0 stride=35 before[0]=211 after[0]=211/211 after[1119]=36/36 mismatches=0 OK
case=cfl_32x16_bd10_alpha_m15 32x16 bd=10 alpha_q3=-15 stride=34 before[0]=688 after[0]=686/686 after[543]=629/629 mismatches=0 OK
cfl_predict_gpu_test PASS (5 cases, bit-exact with AVM v1.0.0 CFL prediction)
```

- Full suite: `100% tests passed, 0 tests failed out of 131`, `Total Test time (real) = 23.89 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=152 unique_names=140`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,042.75 ms; report 462,559 bytes.

## Limits and next steps

- Only the prediction core (`av2_cfl_predict_hbd_c`) is implemented. Luma downsampling (`cfl_luma_subsampling_420_hbd_*`), average subtraction (`subtract_average_c`), alpha derivation and CFL vs DC mode decision in the YUV420 frame path are not yet ported.
- The function lives in the Vulkan compute layer as a standalone primitive; the YUV420 frame encoder still uses the DC family for U/V.
