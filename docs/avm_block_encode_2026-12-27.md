# First composed Vulkan encoder path (`l6_pipeline`): 4x4 intra predict -> FDCT -> quantize -> reconstruct (2026-12-27)

- **Status:** GREEN. First composed encoder path in project code runs on the RTX 3090 through Vulkan and is bit-exact with an AVM v1.0.0 CPU composition across all 6 golden cases (covering eob 16, eob 0 and eob 1).
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`. Per 4x4 intra block the CPU oracle performs:
  1. `avm_highbd_dc_predictor_4x4_c` (`avm_dsp/intrapred.c`) -> prediction
  2. `residual[i] = src[i] - prediction[i]` (int16)
  3. `avm_fdct4x4_c` (`avm_dsp/fwd_txfm.c`) -> 16 transform coefficients
  4. `avm_highbd_quantize_b_c` (`avm_dsp/quantize.c:204`) -> qcoeff, dqcoeff, eob
  5. `av2_highbd_iwht4x4_16_add_c` if `eob > 1`, else `av2_highbd_iwht4x4_1_add_c` (`av2/common/av2_inv_txfm2d.c`) -> reconstructed pixels added to prediction
- **Project implementation (`src/l6_pipeline/`):**
  - `src/l6_pipeline/include/av2vk/block_encode.h`
  - `src/l6_pipeline/block_encode.cpp`
  - Library `av2vk_pipeline` (links `av2vk_gpurt`).
  - `struct IntraBlock4x4Params { bit_depth, log_scale, zbin[2], rnd[2], quant[2], quant_shift[2], dequant[2], scan }`
  - `struct IntraBlock4x4Result { prediction[16], coeff[16], qcoeff[16], dqcoeff[16], eob, recon[16] }`
  - `bool av2vk::EncodeIntraBlock4x4(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above, const std::vector<uint16_t> &left, const IntraBlock4x4Params &params, IntraBlock4x4Result *result)`
  - It calls the Vulkan project kernels in order: `HighbdDcPredictor` -> host residual subtraction -> `Fdct4x4` -> `HighbdQuantizeB` -> `HighbdIwht4x4`. Every GPU stage is one of the previously verified `l2_gpurt` shaders.
- **Scan order:** the AV2 4x4 default zigzag `{0,4,1,8,5,2,12,9,6,3,13,10,7,14,11,15}`, emitted as `kBlock4x4Scan` in the golden header.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_block_encode_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls the real AVM functions listed above.
- Output: `generated/avm_block_encode_golden.h` (8,725 bytes, 6 cases), committed.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_block_encode_golden.exe --write generated\avm_block_encode_golden.h
# WROTE generated\avm_block_encode_golden.h bytes=8725 cases=6

build\tools\golden_gen\Release\avm_block_encode_golden.exe --verify generated\avm_block_encode_golden.h
# RESULT PASS: generated\avm_block_encode_golden.h matches AVM v1.0.0 composed block encode output (8725 bytes, 6 cases)

build\tools\golden_gen\Release\avm_block_encode_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 7143
```

Golden cases (from the generated header comments):

| Case | Bit depth | log_scale | AVM eob | AVM coeff[0] |
|---|---:|---:|---:|---:|
| `rand_bd8_log0` | 8 | 0 | 16 | -912 |
| `rand_bd10_log0` | 10 | 0 | 16 | 1136 |
| `rand_bd12_log0` | 12 | 0 | 16 | 5744 |
| `rand_bd10_log1` | 10 | 1 | 16 | -1936 |
| `zero_residual_bd10` | 10 | 0 | 0 | 0 |
| `dc_only_residual_bd10` | 10 | 0 | 1 | 6400 |

## Test evidence (committed)

- Test: `tests/block_encode_gpu_test.cpp`, CTest name `block_encode_gpu`.
- RED evidence before `av2vk/block_encode.h` existed:

```
block_encode_gpu_test.cpp(5,10): error C1083: Cannot open include file: 'av2vk/block_encode.h': No such file or directory
```

- GREEN evidence (2026-12-27); every intermediate (`prediction`, `coeff`, `qcoeff`, `dqcoeff`, `eob`) and final `recon` is compared against the AVM composition:

```
case=rand_bd8_log0 bd=8 log_scale=0 expected_eob=16 got_eob=16 pred[0]=161/161 recon[15]=109/109 mismatches=0 OK
case=rand_bd10_log0 bd=10 log_scale=0 expected_eob=16 got_eob=16 pred[0]=512/512 recon[15]=340/340 mismatches=0 OK
case=rand_bd12_log0 bd=12 log_scale=0 expected_eob=16 got_eob=16 pred[0]=1823/1823 recon[15]=169/169 mismatches=0 OK
case=rand_bd10_log1 bd=10 log_scale=1 expected_eob=16 got_eob=16 pred[0]=574/574 recon[15]=1023/1023 mismatches=0 OK
case=zero_residual_bd10 bd=10 log_scale=0 expected_eob=0 got_eob=0 pred[0]=733/733 recon[15]=733/733 mismatches=0 OK
case=dc_only_residual_bd10 bd=10 log_scale=0 expected_eob=1 got_eob=1 pred[0]=508/508 recon[15]=758/758 mismatches=0 OK
block_encode_gpu_test PASS (6 cases, bit-exact with AVM v1.0.0 CPU composition)
```

- Full suite: `100% tests passed, 0 tests failed out of 36`, `Total Test time (real) = 12.95 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- One 4x4 luma block only; intra DC prediction only; non-adaptive quantization (`qm_ptr = iqm_ptr = NULL`); lossless inverse transform (IWHT4x4) only. Not yet a general transform/quantization/RDO/mode-decision path.
- Each stage creates and destroys its own Vulkan resources and waits synchronously; no encoder-level batching yet.
- No bitstream emission from this path yet. Sequence/frame header writers, tile coding, rate control and the full encode loop remain.
- No performance measurement yet.
