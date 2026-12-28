# CFL least-squares alpha derivation (`l3_transforms` `DeriveCflAlpha`) (2026-12-28)

- **Status:** GREEN. The project implements AVM's implicit CFL scaling-factor derivation (least-squares slope with AVM's reciprocal divisor LUT). All 13 AVM golden cases, from 4x4 through 64x64, rectangular and square, match exactly.
- **Project implementation:**
  - New `src/l3_transforms/include/av2vk/cfl_alpha.h` and `src/l3_transforms/cfl_alpha.cpp`; added to `av2vk_transforms` in `src/l3_transforms/CMakeLists.txt`.
  - API: `int DeriveCflAlpha(const uint16_t *luma_q3, const uint16_t *chroma, int width, int height, int luma_stride, int chroma_stride)`.
  - Inputs: `luma_q3` holds `height` rows of `luma_stride` uint16 samples; `chroma` holds `height` rows of `chroma_stride` uint16 samples. Returns 0 for null inputs, non-positive dimensions, invalid strides, `count == 0`, `der == 0` or `nor == 0`.
  - Computation mirrors AVM exactly:
    - `sum_x = sum(luma_q3 >> 3)`, `sum_y = sum(chroma)`, `sum_xx = sum((luma_q3 >> 3)^2)`, `sum_xy = sum((luma_q3 >> 3) * chroma)`.
    - `der = sum_xx - sum_x^2 / count`, `nor = sum_xy - sum_x*sum_y / count` (int64 products with int32 truncation, same as AVM).
    - `alpha = resolve_divisor_32_CfL(nor, der, 3 + 5)` using AVM's `div_lut[129]` (`DIV_LUT_BITS=7`, `DIV_LUT_PREC_BITS=9`).
  - The 129-entry `div_lut` was mechanically extracted from the pinned `third_party/avm/av2/common/warped_motion.h:50`.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/common/cfl.c:584` `cfl_derive_block_implicit_scaling_factor`
  - `av2/common/cfl.h:36` `derive_linear_parameters_alpha`
  - `av2/common/warped_motion.h:50` `div_lut[DIV_LUT_NUM + 1]`; `:97` `resolve_divisor_32_CfL`
  - `av2/common/enums.h:1160-1161` `DIV_LUT_PREC_BITS=9`, `DIV_LUT_BITS=7`
  - `av2/common/cfl.h:19` `CFL_ADD_BITS_ALPHA=5` (total shift 8)
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Golden generator (`tools/golden_gen/avm_cfl_alpha_golden.cpp`):**
  - Declares `cfl_derive_block_implicit_scaling_factor` with `extern "C"`, links `avm.lib` plus the reference link list, and calls the real AVM function with deterministic luma q3 and chroma buffers (`CFL_BUF_LINE=128` luma stride).
  - Output: `generated/avm_cfl_alpha_golden.h` (286,310 bytes, 13 cases), committed.
  - Cases: 4x4, 8x4, 4x8, 8x8, 16x8, 8x16, 16x16, 32x16, 16x32, 32x32, 64x32, 32x64 and 64x64. Expected alphas: `19, -389, -266, -86, -121, 36, 43, 5, 6, 47, -37, 11, -10`.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_cfl_alpha_golden.h bytes=286310 cases=13`
    - `--verify`: `RESULT PASS: generated\avm_cfl_alpha_golden.h matches AVM v1.0.0 CFL alpha output (286310 bytes, 13 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 285225`

## Test evidence (committed)

- Test: `tests/cfl_alpha_test.cpp`, CTest name `cfl_alpha`.
- RED evidence before `av2vk/cfl_alpha.h` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\cfl_alpha_test.cpp(3,10): error C1083: Cannot open include file: 'av2vk/cfl_alpha.h': No such file or directory [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\cfl_alpha_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=alpha_4x4 4x4 chroma_stride=5 expected_alpha=19 got_alpha=19 OK
case=alpha_8x4 8x4 chroma_stride=11 expected_alpha=-389 got_alpha=-389 OK
case=alpha_4x8 4x8 chroma_stride=7 expected_alpha=-266 got_alpha=-266 OK
case=alpha_8x8 8x8 chroma_stride=10 expected_alpha=-86 got_alpha=-86 OK
case=alpha_16x8 16x8 chroma_stride=19 expected_alpha=-121 got_alpha=-121 OK
case=alpha_8x16 8x16 chroma_stride=11 expected_alpha=36 got_alpha=36 OK
case=alpha_16x16 16x16 chroma_stride=18 expected_alpha=43 got_alpha=43 OK
case=alpha_32x16 32x16 chroma_stride=34 expected_alpha=5 got_alpha=5 OK
case=alpha_16x32 16x32 chroma_stride=19 expected_alpha=6 got_alpha=6 OK
case=alpha_32x32 32x32 chroma_stride=35 expected_alpha=47 got_alpha=47 OK
case=alpha_64x32 64x32 chroma_stride=67 expected_alpha=-37 got_alpha=-37 OK
case=alpha_32x64 32x64 chroma_stride=35 expected_alpha=11 got_alpha=11 OK
case=alpha_64x64 64x64 chroma_stride=66 expected_alpha=-10 got_alpha=-10 OK
cfl_alpha_test PASS (13 cases, bit-exact with AVM v1.0.0 CFL alpha derivation)
```

- Full suite: `100% tests passed, 0 tests failed out of 142`, `Total Test time (real) = 22.64 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=163 unique_names=150`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,833.70 ms; report 462,847 bytes.

## Limits and next steps

- This is a host-side helper; `EncodeIntraFrameDcYuv420` still takes a caller-supplied constant `alpha_u_q3`/`alpha_v_q3` per plane and does not yet call `DeriveCflAlpha`.
- AVM's explicit CFL alpha sign/index rate-distortion search and CFL-vs-DC mode decision are not ported.
