# Quantization on Vulkan: `avm_highbd_quantize_b_c` parity (2026-12-27)

- **Status:** GREEN, 5 AVM golden cases bit-exact on the RTX 3090 (qcoeff, dqcoeff and eob).
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/quantize.c:204` `void avm_highbd_quantize_b_c(const tran_low_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr, const int32_t *round_ptr, const int32_t *quant_ptr, const int32_t *quant_shift_ptr, tran_low_t *qcoeff_ptr, tran_low_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr, const int16_t *scan, const int16_t *iscan, const int log_scale)`, which calls `avm_highbd_quantize_b_helper_c` at `avm_dsp/quantize.c:108` with `qm_ptr = iqm_ptr = NULL`.
  - `avm_dsp/avm_dsp_common.h:53` `AVM_QM_BITS = 5`; `avm_dsp/avm_dsp_common.h:55` `QUANT_TABLE_BITS = 3`; `avm_dsp/avm_dsp_common.h:27` `AVMSIGN(x)`; `avm_ports/mem.h:51` `ROUND_POWER_OF_TWO_64`.
  - The helper clears both outputs, pre-scans for coefficients outside the zbin range, then for each selected scan position computes `abs_qcoeff`, writes signed `qcoeff`, computes `dequant` and signed `dqcoeff`, and tracks the last nonzero scan index as `eob` (stored as `eob + 1`). `iscan` is unused.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdQuantizeB(const std::vector<int32_t> &coeff, const std::vector<int32_t> &scan, int n_coeffs, const std::array<int32_t,2> &zbin, const std::array<int32_t,2> &rnd, const std::array<int32_t,2> &quant, const std::array<int32_t,2> &quant_shift, const std::array<int32_t,2> &dequant, int log_scale, std::vector<int32_t> *qcoeff, std::vector<int32_t> *dqcoeff, uint16_t *eob)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/quantize.comp`, GLSL compute, one invocation per block, 5 storage buffers (`coeff`, `scan`, `qcoeff`, `dqcoeff`, `eob`), 48-byte push constants (n_coeffs, log_scale, and the two-element zbin/rnd/quant/quant_shift/dequant sets).
  - Uses `GL_EXT_shader_explicit_arithmetic_types_int64` for the AVM `int64_t` intermediates (`tmp1`, `tmpw`, `tmp2`, `abs_qcoeff`, dequant rounding). `VulkanCompute::Initialize` enables Vulkan `shaderInt64` when supported (RTX 3090 reports true).
  - Host validation: `n_coeffs` in `[1, 4096]`, `log_scale` in `[0, 2]`, `coeff`/`scan` length at least `n_coeffs`, and `scan` is a permutation of `[0, n_coeffs)`.
  - Algorithm: direct scan-order loop over all `n_coeffs` (the AVM pre-scan `idx_arr` is an optimization; with outputs cleared, computing all positions gives identical `qcoeff`, `dqcoeff`, `eob`, verified by golden). `wt = iwt = 1 << AVM_QM_BITS = 32`, so `dequant = dequant_ptr`. Coefficients with `abs(coeff) < zbin[rc != 0]` write zero.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_quantize_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real `avm_highbd_quantize_b_c` for every case.
- Output: `generated/avm_quantize_golden.h` (44,176 bytes, 5 cases), committed. Each case carries the coefficient array, scan permutation, all quantizer parameters, and AVM's expected `qcoeff`, `dqcoeff`, `eob`.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_quantize_golden.exe --write generated\avm_quantize_golden.h
# WROTE generated\avm_quantize_golden.h bytes=44176 cases=5

build\tools\golden_gen\Release\avm_quantize_golden.exe --verify generated\avm_quantize_golden.h
# RESULT PASS: generated\avm_quantize_golden.h matches AVM v1.0.0 quantize output (44176 bytes, 5 cases)

build\tools\golden_gen\Release\avm_quantize_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 43173
```

Golden cases:

| Case | n_coeffs | log_scale | scan | Expected eob | q[0] | dq[0] |
|---|---:|---:|---|---:|---:|---:|
| `n16_log0_rand` | 16 | 0 | AVM 4x4 zigzag | 16 | -4780 | -19120 |
| `n16_log0_zeros` | 16 | 0 | AVM 4x4 zigzag | 0 | 0 | 0 |
| `n64_log0_perm` | 64 | 0 | `(i*13)%64` | 64 | 8643 | 69144 |
| `n256_log1_perm` | 256 | 1 | `(i*97)%256` | 256 | 52382 | 419056 |
| `n1024_log2_perm` | 1024 | 2 | `(i*373)%1024` | 1024 | 204642 | 1637136 |

## Test evidence (committed)

- Test: `tests/quantize_gpu_test.cpp`, CTest name `quantize_gpu`.
- RED evidence before `HighbdQuantizeB` existed:

```
quantize_gpu_test.cpp(45,18): error C2039: 'HighbdQuantizeB': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27):

```
case=n16_log0_rand n=16 log_scale=0 expected_eob=16 got_eob=16 q[0]=-4780/-4780 dq[0]=-19120/-19120 mismatches=0 OK
case=n16_log0_zeros n=16 log_scale=0 expected_eob=0 got_eob=0 q[0]=0/0 dq[0]=0/0 mismatches=0 OK
case=n64_log0_perm n=64 log_scale=0 expected_eob=64 got_eob=64 q[0]=8643/8643 dq[0]=69144/69144 mismatches=0 OK
case=n256_log1_perm n=256 log_scale=1 expected_eob=256 got_eob=256 q[0]=52382/52382 dq[0]=419056/419056 mismatches=0 OK
case=n1024_log2_perm n=1024 log_scale=2 expected_eob=1024 got_eob=1024 q[0]=204642/204642 dq[0]=1637136/1637136 mismatches=0 OK
quantize_gpu_test PASS (5 cases, bit-exact with AVM v1.0.0 avm_highbd_quantize_b_c)
```

- Full suite: `100% tests passed, 0 tests failed out of 29`, `Total Test time (real) = 12.85 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only the non-adaptive `avm_highbd_quantize_b_c` path is ported. The adaptive variants (`avm_highbd_quantize_b_adaptive_c`, `_32x32_adaptive`, `_64x64_adaptive`, used by `av2_quantize.c`) add QM weighting and EOB-factor adjustment; those are future slices.
- One invocation processes one block sequentially; each call creates/destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously. Correctness-first Phase 1 only.
- No performance measurement yet.
