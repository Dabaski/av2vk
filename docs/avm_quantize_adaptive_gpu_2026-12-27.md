# Adaptive quantization on Vulkan: AVM adaptive variants + rounded-zbin fix (2026-12-27)

- **Status:** GREEN, 7 AVM golden cases matched bit-exactly on the RTX 3090 (qcoeff, dqcoeff, eob), including adaptive log_scale 0/1/2, odd `zbin` rounding, an all-zero block, a non-adaptive odd-zbin cross-check, and a crafted `SKIP_EOB_FACTOR_ADJUST` case.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/quantize.c:17` `avm_highbd_quantize_b_adaptive_helper_c`
  - `avm_dsp/quantize.c:168` `avm_highbd_quantize_b_adaptive_c` (`log_scale=0`)
  - `avm_dsp/quantize.c:180` `avm_highbd_quantize_b_32x32_adaptive_c` (`log_scale=1`)
  - `avm_dsp/quantize.c:192` `avm_highbd_quantize_b_64x64_adaptive_c` (`log_scale=2`)
  - `avm_dsp/quantize.c:204` `avm_highbd_quantize_b_c` (non-adaptive, used for the odd-zbin cross-check)
  - `av2/encoder/av2_quantize.h:26-27` `EOB_FACTOR = 325`, `SKIP_EOB_FACTOR_ADJUST = 200`
  - `avm_dsp/avm_dsp_common.h:53` `AVM_QM_BITS = 5`; `:55` `QUANT_TABLE_BITS = 3`; `avm_dsp/avm_dsp_common.h:27` `AVMSIGN(x)`; `avm_ports/mem.h:51` `ROUND_POWER_OF_TWO_64`.
  - Both adaptive and non-adaptive helpers compute `zbins[i] = ROUND_POWER_OF_TWO(zbin_ptr[i], log_scale)` before use. The earlier non-adaptive test used zbin values divisible by `1 << log_scale`, so this rounding was not discriminated; the new odd-zbin cases cover both paths.
- **Project implementation:**
  - Same shader `shaders/quantize.comp` and host API `VulkanCompute::HighbdQuantizeB(...)` in `src/l2_gpurt/include/av2vk/vk_compute.h` / `src/l2_gpurt/vk_compute.cpp`; the method now takes a final `bool adaptive = false` parameter (default preserves all existing callers).
  - Push constants grew from 48 to 52 bytes with `adaptive`.
  - Adaptive path: pre-scan from the end of scan order using `prescan_add[i] = ROUND_POWER_OF_TWO(dequant_ptr[i] * EOB_FACTOR, 7 + QUANT_TABLE_BITS)` (factor 325, shift 10), quantize only positions before the first outside-window coefficient, track `first` and `eob`, then if `eob == first` and `|qcoeff[rc]| == 1` and the coefficient is inside the adjusted window using `EOB_FACTOR + SKIP_EOB_FACTOR_ADJUST` (525), zero `qcoeff[rc]`/`dqcoeff[rc]` and set `eob = -1`.
  - `qm_ptr = iqm_ptr = NULL` in both paths (wt = iwt = 32).

## Golden generator (committed)

- Source: `tools/golden_gen/avm_quantize_adaptive_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM adaptive/non-adaptive functions listed above.
- Output: `generated/avm_quantize_adaptive_golden.h` (166,158 bytes, 7 cases), committed.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_quantize_adaptive_golden.exe --write generated\avm_quantize_adaptive_golden.h
# WROTE generated\avm_quantize_adaptive_golden.h bytes=166158 cases=7

build\tools\golden_gen\Release\avm_quantize_adaptive_golden.exe --verify generated\avm_quantize_adaptive_golden.h
# RESULT PASS: generated\avm_quantize_adaptive_golden.h matches AVM v1.0.0 adaptive quantize output (166158 bytes, 7 cases)

build\tools\golden_gen\Release\avm_quantize_adaptive_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 164811
```

Golden cases:

| Case | adaptive | n_coeffs | log_scale | Expected eob | AVM coeff[0] |
|---|---:|---:|---:|---:|---:|
| `adaptive_n16_log0` | 1 | 16 | 0 | 16 | -14547 |
| `adaptive_n64_log0` | 1 | 64 | 0 | 64 | 39351 |
| `adaptive_n1024_log1_odd_zbin` | 1 | 1024 | 1 | 1024 | 96185 |
| `adaptive_n4096_log2_odd_zbin` | 1 | 4096 | 2 | 4096 | -197049 |
| `nonadaptive_n16_log1_odd_zbin` | 0 | 16 | 1 | 16 | 6517 |
| `adaptive_n16_zeros` | 1 | 16 | 0 | 0 | 0 |
| `adaptive_n16_eob_adjust` | 1 | 16 | 0 | 0 | 0 |

The `adaptive_n16_eob_adjust` case has one nonzero coefficient at scan position 15 (`rc = 15`, value 19), which is outside the `EOB_FACTOR=325` pre-scan window (`512 + 79 = 591 < 19 * 32 = 608`) but inside the adjusted factor `325 + 200 = 525` window (`512 + 131 = 643`), and quantizes to `|q| = 1`. The AVM result is `eob = 0` with zero `qcoeff`/`dqcoeff`; an implementation without the adjustment would emit `qcoeff[15] = 1`, `eob = 16`.

## Test evidence (committed)

- Test: `tests/quantize_adaptive_gpu_test.cpp`, CTest name `quantize_adaptive_gpu`.
- RED evidence before the 13th parameter existed:

```
quantize_adaptive_gpu_test.cpp(44,18): error C2660: 'av2vk::VulkanCompute::HighbdQuantizeB': function does not take 13 arguments
```

- GREEN evidence (2026-12-27):

```
case=adaptive_n16_log0 adaptive=1 n=16 log_scale=0 expected_eob=16 got_eob=16 q[0]=-4548/-4548 dq[0]=-18192/-18192 mismatches=0 OK
case=adaptive_n64_log0 adaptive=1 n=64 log_scale=0 expected_eob=64 got_eob=64 q[0]=11807/11807 dq[0]=94456/94456 mismatches=0 OK
case=adaptive_n1024_log1_odd_zbin adaptive=1 n=1024 log_scale=1 expected_eob=1024 got_eob=1024 q[0]=55500/55500 dq[0]=444000/444000 mismatches=0 OK
case=adaptive_n4096_log2_odd_zbin adaptive=1 n=4096 log_scale=2 expected_eob=4096 got_eob=4096 q[0]=-221698/-221698 dq[0]=-1773584/-1773584 mismatches=0 OK
case=nonadaptive_n16_log1_odd_zbin adaptive=0 n=16 log_scale=1 expected_eob=16 got_eob=16 q[0]=4078/4078 dq[0]=8156/8156 mismatches=0 OK
case=adaptive_n16_zeros adaptive=1 n=16 log_scale=0 expected_eob=0 got_eob=0 q[0]=0/0 dq[0]=0/0 mismatches=0 OK
case=adaptive_n16_eob_adjust adaptive=1 n=16 log_scale=0 expected_eob=0 got_eob=0 q[0]=0/0 dq[0]=0/0 mismatches=0 OK
quantize_adaptive_gpu_test PASS (7 cases, bit-exact with AVM v1.0.0)
```

- Full suite: `100% tests passed, 0 tests failed out of 42`, `Total Test time (real) = 13.88 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- The original non-adaptive test (`quantize_gpu`) still passes all 5 of its cases after the rounded-zbin change.

## Limits and next steps

- QM (`qm_ptr`/`iqm_ptr`) weighting is still not implemented (NULL in both paths). Only `log_scale` 0/1/2 as used by AVM's wrappers is allowed.
- One invocation processes one block sequentially; correctness-first Phase 1 only. No performance measurement yet.
- The `l6_pipeline` block path still uses the non-adaptive path (`adaptive=false` default); wiring adaptive quantization into the pipeline is a future slice.
