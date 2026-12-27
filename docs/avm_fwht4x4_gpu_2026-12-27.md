# Forward 4x4 Walsh-Hadamard transform on Vulkan: `av2_highbd_fwht4x4_c` parity (2026-12-27)

- **Status:** GREEN, all 6 AVM golden cases matched bit-exactly on the RTX 3090. This is the forward transform AVM actually uses on the lossless path, and it is now used by `l6_pipeline` when `lossless == true`.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/encoder/hybrid_fwd_txfm.c:847` `void av2_highbd_fwht4x4_c(const int16_t *input, tran_low_t *output, int stride)`, which calls `av2_fwht4x4_c` at `:793`.
  - `av2/encoder/hybrid_fwd_txfm.c:948-964` `fwd_txfm_c` lossless branch: asserts `tx_type == DCT_DCT` and calls `av2_highbd_fwht4x4(resi, coeff, diff_stride)`.
  - `avm_dsp/txfm_common.h:23-24` `UNIT_QUANT_SHIFT = 3`, `UNIT_QUANT_FACTOR = (1 << UNIT_QUANT_SHIFT) = 8`.
  - `avm_dsp/avm_dsp_common.h:61-62` `tran_high_t = int64_t`, `tran_low_t = int32_t`.
  - Algorithm: reversible orthonormal 4x4 Walsh-Hadamard. Pass 1 reads columns of the strided input and writes `{a1, c1, d1, b1}` per column into the intermediate; pass 2 reads rows of the intermediate, applies the same butterfly, and writes `{a*8, c*8, d*8, b*8}`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdFwht4x4(const std::vector<int16_t> &input, int stride, std::vector<int32_t> *output)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/fwht4x4.comp`, GLSL compute, one invocation, two storage buffers (`src`, `dst`), 4-byte push constant `stride`, int64 intermediates.
  - Validation: `stride >= 4`, `input.size() >= 3 * stride + 4`, `output` non-null; output resized to 16 int32 coefficients.
  - Pipeline use: `EncodeIntraBlock4x4` in `src/l6_pipeline/block_encode.cpp` now calls `HighbdFwht4x4` when `params.lossless` and `Fdct4x4` otherwise.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_fwht4x4_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real `av2_highbd_fwht4x4_c`.
- Output: `generated/avm_fwht4x4_golden.h` (3,189 bytes, 6 cases), committed.
- Cases: `zero`, `dc_impulse_1024`, `ramp_8bit` (stride 6), `checker_10bit`, `lcg_12bit_stride5`, `flat_minus_1337`.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_fwht4x4_golden.exe --write generated\avm_fwht4x4_golden.h
# WROTE generated\avm_fwht4x4_golden.h bytes=3189 cases=6

build\tools\golden_gen\Release\avm_fwht4x4_golden.exe --verify generated\avm_fwht4x4_golden.h
# RESULT PASS: generated\avm_fwht4x4_golden.h matches AVM v1.0.0 av2_highbd_fwht4x4_c output (3189 bytes, 6 cases)

build\tools\golden_gen\Release\avm_fwht4x4_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 2642
```

## Test evidence (committed)

- Test: `tests/fwht4x4_gpu_test.cpp`, CTest name `fwht4x4_gpu`.
- RED evidence before `HighbdFwht4x4` existed:

```
fwht4x4_gpu_test.cpp(35,18): error C2039: 'HighbdFwht4x4': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=zero stride=8 expected[0]=0 got[0]=0 expected[15]=0 got[15]=0 mismatches=0 OK
case=dc_impulse_1024 stride=8 expected[0]=2048 got[0]=2048 expected[15]=2048 got[15]=2048 mismatches=0 OK
case=ramp_8bit stride=6 expected[0]=-992 got[0]=-992 expected[15]=0 got[15]=0 mismatches=0 OK
case=checker_10bit stride=8 expected[0]=0 got[0]=0 expected[15]=-16384 got[15]=-16384 mismatches=0 OK
case=lcg_12bit_stride5 stride=5 expected[0]=-10304 got[0]=-10304 expected[15]=-17808 got[15]=-17808 mismatches=0 OK
case=flat_minus_1337 stride=7 expected[0]=-42784 got[0]=-42784 expected[15]=0 got[15]=0 mismatches=0 OK
fwht4x4_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 av2_highbd_fwht4x4_c)
```

- Full suite: `100% tests passed, 0 tests failed out of 60`, `Total Test time (real) = 16.87 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Effect on the composed golden chain

Because AVM's lossless path uses FWHT4x4 (not FDCT4x4), the composed block and frame golden generators were updated to call `av2_highbd_fwht4x4_c` when `lossless == 1`, and the goldens were regenerated:

- `generated/avm_block_encode_golden.h`: 14,105 bytes, 10 cases (`--verify` PASS; `--selftest` tampered byte detected at 11484). The adaptive lossless case now reports eob 16 instead of 15, and lossless reconstruction values changed to match the FWHT path.
- `generated/avm_frame_encode_golden.h`: 9,524 bytes, 2 cases (`--verify` PASS; `--selftest` tampered byte detected at 8984). The lossless 16x16 frame now reconstructs `recon[255] = 8`.
- Both GPU tests still pass bit-exactly against the regenerated AVM compositions.

## Limits and next steps

- Only 4x4 FWHT is ported, and it covers only the lossless forward path.
- No performance measurement yet.
