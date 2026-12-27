# High-bit-depth DC intra prediction on Vulkan: 25 AVM sizes x 3 bit depths (2026-12-27)

- **Status:** GREEN, all 75 DC predictor cases bit-exact against pinned AVM v1.0.0 on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/intrapred.c:431` `static INLINE void highbd_dc_predictor(...)` (square sizes): sums `above[0..bw-1]` and `left[0..bh-1]`, returns `(sum + (count >> 1)) / count`. It ignores `bd` and does not clip.
  - `avm_dsp/intrapred.c:652` `static INLINE void highbd_dc_predictor_rect(...)` (rectangular sizes): sums the same neighbors, computes `scale = resolve_divisor_32(bw + bh, &shift)`, `rounding = 1 << shift >> 1`, `expected_dc = clip_pixel_highbd((sum * scale + rounding) >> shift, bd)`.
  - `avm_dsp/intrapred.c:802-860` macros generate `void avm_highbd_dc_predictor_<W>x<H>_c(uint16_t *dst, ptrdiff_t stride, const uint16_t *above, const uint16_t *left, int bd)` for 25 sizes: square 4x4, 8x8, 16x16, 32x32, 64x64 plus 20 rectangular sizes.
  - `av2/common/warped_motion.h:86` `resolve_divisor_32` and `div_lut[129]` (`DIV_LUT_BITS=7` at `av2/common/enums.h:1161`, `DIV_LUT_PREC_BITS=9` at `av2/common/enums.h:1160`).
  - `avm_dsp/avm_dsp_common.h:84` `clip_pixel_highbd` (8-bit -> 255, 10-bit -> 1023, 12-bit -> 4095).
- **Project implementation:**
  - Host API: `bool av2vk::VulkanCompute::HighbdDcPredictor(const std::vector<uint16_t> &above, const std::vector<uint16_t> &left, int width, int height, int bit_depth, int dst_stride, std::vector<uint16_t> *dst)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/dc_pred.comp`, GLSL compute, one invocation, three storage buffers (`above`, `left`, `dst`), push constants `{width, height, bit_depth, dst_stride}`. It contains the 129-entry `div_lut` and implements both AVM paths (square unclipped division; rectangular reciprocal-LUT + clip).
  - Storage buffers hold zero-extended 32-bit words for 16-bit samples. The host preserves existing `dst` contents (padding columns are not touched by the shader).

## Golden generator (committed)

- Source: `tools/golden_gen/avm_dc_pred_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls all 25 real AVM functions via `AV2VK_AVM_DC_LIST`.
- Output: `generated/avm_dc_pred_golden.h` (294,144 bytes, 75 cases = 25 sizes x bit depths 8, 10, 12), committed.
- Inputs are deterministic 12-bit values (0..4095) for both `above` and `left` at every bit depth. This deliberately exercises the rectangular clip path at 8/10-bit and the fact that AVM's square path ignores `bd`. `dst_stride = width + 3` and the oracle is also checked to leave padding sentinel `0xBEEF` untouched.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_dc_pred_golden.exe --write generated\avm_dc_pred_golden.h
# WROTE generated\avm_dc_pred_golden.h bytes=294144 cases=75

build\tools\golden_gen\Release\avm_dc_pred_golden.exe --verify generated\avm_dc_pred_golden.h
# RESULT PASS: generated\avm_dc_pred_golden.h matches AVM v1.0.0 highbd DC predictor output (294144 bytes, 75 cases)

build\tools\golden_gen\Release\avm_dc_pred_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 287934
```

## Vulkan test (committed)

- Test: `tests/dc_pred_gpu_test.cpp`, CTest name `dc_pred_gpu`.
- RED evidence before `VulkanCompute::HighbdDcPredictor` existed:

```
dc_pred_gpu_test.cpp(44,18): error C2039: 'HighbdDcPredictor': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27), final lines:

```
case=dc_64x4_bd8 width=64 height=4 bd=8 expected[0]=255 got[0]=255 mismatches=0 OK
case=dc_64x4_bd10 width=64 height=4 bd=10 expected[0]=1023 got[0]=1023 mismatches=0 OK
case=dc_64x4_bd12 width=64 height=4 bd=12 expected[0]=2040 got[0]=2040 mismatches=0 OK
dc_pred_gpu_test PASS (75 cases, bit-exact with AVM v1.0.0 highbd DC predictor)
```

- Full suite: `100% tests passed, 0 tests failed out of 23`, `Total Test time (real) = 12.23 sec`.

## Limits and next steps

- Only the DC intra predictor is ported; the other AV2 intra modes (directional, smooth, Paeth, CFL, DIP, IBP, etc.) and the mode search are future slices.
- Each call creates and destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously. This is correctness-first Phase 1 code; batching/caching is Phase 2.
- No performance measurement yet.
