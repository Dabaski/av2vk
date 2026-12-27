# First AV2 primitive on Vulkan: `avm_satd_c` bit-exact parity (2026-12-27)

- **Status:** GREEN, first real AV2 codec primitive executed on the GPU with bit-exact AVM parity.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`.
  - Function: `int avm_satd_c(const tran_low_t *coeff, int length)` at `avm_dsp/avg.c:210`.
  - `tran_low_t` is `int32_t` (`avm_dsp/avm_dsp_common.h:62`).
  - AVM uses `avm_satd` at `av2/encoder/tpl_model.c:156` and `av2/encoder/tx_search.c:1985` (grep-verified in the pinned tree).
  - Semantics: sum of `abs(coeff[i])` for `i = 0 .. length-1`. AVM comment: length range `{16, 64, 256, 1024}`; coefficient dynamic range `[-32640, 32640]`.
- **Project implementation:**
  - Host API: `av2vk::VulkanCompute::Satd(const std::vector<int32_t> &coeff, int32_t *result)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/satd.comp`, GLSL compute, `local_size_x = 256`, two storage-buffer bindings (read-only coefficients, read-write result), shared-memory tree reduction, `atomicAdd` of each workgroup's partial sum.
  - Build: `glslc --target-env=vulkan1.1 -O` compiles it to `build/shaders/satd.comp.spv` as part of the `av2vk_shaders` target.
  - Memory: first synchronous slice uses host-visible, host-coherent storage buffers; output is zeroed by the host before dispatch and read back after `vkQueueWaitIdle`.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_satd_golden.cpp`.
- Build: `tools/golden_gen/CMakeLists.txt` creates target `avm_satd_golden` only when the pinned AVM static library `build/avm_ref/Release/avm.lib` exists, and links it. It calls the real AVM `avm_satd_c` for every expected value.
- Output: `generated/avm_satd_golden.h` (12,010 bytes, 6 cases), committed. It contains the full input arrays and the AVM-computed expected values.
- Commands and results (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_satd_golden.exe --write generated\avm_satd_golden.h
# WROTE generated\avm_satd_golden.h bytes=12010 cases=6

build\tools\golden_gen\Release\avm_satd_golden.exe --verify generated\avm_satd_golden.h
# RESULT PASS: generated\avm_satd_golden.h matches AVM v1.0.0 avm_satd_c output (12010 bytes, 6 cases)

build\tools\golden_gen\Release\avm_satd_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 11576
```

Golden cases (inputs are in `generated/avm_satd_golden.h`; expected values are AVM's output):

| Case | Length | Expected |
|---|---:|---:|
| `len16_ramp` | 16 | 64 |
| `len64_lcg` | 64 | 990311 |
| `len256_lcg` | 256 | 4293562 |
| `len1024_lcg` | 1024 | 16361516 |
| `len64_extreme` | 64 | 2088960 |
| `len16_zeros` | 16 | 0 |

## Vulkan test (committed)

- Test: `tests/satd_gpu_test.cpp`, CTest name `satd_gpu`. It includes `generated/avm_satd_golden.h`, runs `VulkanCompute::Satd` for every case, and compares bit-exactly.
- RED (before `VulkanCompute::Satd` existed):

```
satd_gpu_test.cpp(36,18): error C2039: 'Satd': is not a member of 'av2vk::VulkanCompute'
```

- GREEN (measured 2026-12-27):

```
case=len16_ramp length=16 expected=64 got=64 OK
case=len64_lcg length=64 expected=990311 got=990311 OK
case=len256_lcg length=256 expected=4293562 got=4293562 OK
case=len1024_lcg length=1024 expected=16361516 got=16361516 OK
case=len64_extreme length=64 expected=2088960 got=2088960 OK
case=len16_zeros length=16 expected=0 got=0 OK
satd_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 avm_satd_c)
```

- The same build also runs the golden generator as CTest tests `avm_satd_golden_verify` and `avm_satd_golden_selftest`; both passed.
- Full suite: `100% tests passed, 0 tests failed out of 11`, `Total Test time (real) = 11.40 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- No performance measurement yet: this is a correctness-first synchronous slice. Each `Satd` call creates and destroys its pipeline, descriptor pool, buffers and memory, and waits for the queue. That is expected to be slow and is Phase 2 work.
- The reduction covers arbitrary non-empty lengths; AVM's documented lengths 16, 64, 256 and 1024 are all covered by golden cases.
- This is a single primitive, not an encoder pipeline. The end-to-end AV2 encode path, bitstream writing, and decode conformance remain to be built.
