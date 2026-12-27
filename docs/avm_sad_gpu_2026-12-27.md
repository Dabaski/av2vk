# Second AV2 primitive family on Vulkan: AVM high-bit-depth SAD (2026-12-27)

- **Status:** GREEN, all 35 AVM high-bit-depth SAD sizes are bit-exact against pinned AVM v1.0.0 on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`.
  - `avm_dsp/sad.c`: `static INLINE unsigned int highbd_sad(const uint16_t *a, int a_stride, const uint16_t *b, int b_stride, int width, int height)` and macro `highbd_sadMxN(m, n)` generating `avm_highbd_sad<W>x<H>_c(const uint16_t *src, int src_stride, const uint16_t *ref, int ref_stride)`.
  - 35 non-downsampled sizes are exported: 4x4 through 256x256, including the rectangular and non-power-of-two shapes generated in `avm_dsp/sad.c`.
  - The separate `_ds` (downsampled) variants are a different function family and are not part of this slice.
- **Project implementation:**
  - Host API: `av2vk::VulkanCompute::Sad(const std::vector<uint16_t> &src, int src_stride, const std::vector<uint16_t> &ref, int ref_stride, int width, int height, uint32_t *result)` in `src/l2_gpurt/include/av2vk/vk_compute.h` and `src/l2_gpurt/vk_compute.cpp`.
  - Shader: `shaders/sad.comp`, GLSL compute, `local_size_x = 64`, three storage buffers (source, reference, result), push constants `{width, height, src_stride, ref_stride}`, shared-memory reduction, per-workgroup `atomicAdd`.
  - Samples are 16-bit unsigned; the host zero-extends them into 32-bit storage-buffer words and uploads them. The shader indexes `src[y * src_stride + x]` and `ref[y * ref_stride + x]` and sums `abs(a - b)`.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_sad_golden.cpp`.
- It links `build/avm_ref/Release/avm.lib` and calls all 35 real AVM functions via the macro list `AV2VK_AVM_SAD_LIST`.
- Generated output: `generated/avm_sad_golden.h` (3,554 bytes, 35 cases). Each case records width, height, source stride, reference stride, two seeds and the AVM-computed expected `uint32_t`. The generated `AvmSadInput(seed, index)` function reconstructs identical 12-bit input planes in the GPU test.
- Input strides deliberately exceed width (`src_stride = width + 3`, `ref_stride = width + 5`) to exercise stride handling.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_sad_golden.exe --write generated\avm_sad_golden.h
# WROTE generated\avm_sad_golden.h bytes=3554 cases=35

build\tools\golden_gen\Release\avm_sad_golden.exe --verify generated\avm_sad_golden.h
# RESULT PASS: generated\avm_sad_golden.h matches AVM v1.0.0 highbd SAD output (3554 bytes, 35 cases)

build\tools\golden_gen\Release\avm_sad_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 994
```

## Vulkan test (committed)

- Test: `tests/sad_gpu_test.cpp`, CTest name `sad_gpu`.
- RED evidence before `VulkanCompute::Sad` existed:

```
sad_gpu_test.cpp(47,18): error C2039: 'Sad': is not a member of 'av2vk::VulkanCompute'
```

- GREEN evidence (2026-12-27): all 35 cases printed `OK`, including the largest and smallest:

```
case=sad_256x256 width=256 height=256 expected=89792203 got=89792203 OK
case=sad_4x4 width=4 height=4 expected=19809 got=19809 OK
case=sad_64x4 width=64 height=4 expected=365340 got=365340 OK
sad_gpu_test PASS (35 sizes, bit-exact with AVM v1.0.0 highbd SAD)
```

- Full suite: `100% tests passed, 0 tests failed out of 14`, `Total Test time (real) = 11.35 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- No performance measurement yet. Each `Sad` call creates/destroys its Vulkan pipeline, descriptor pool, buffers and memory and waits synchronously; inputs are zero-extended to 32-bit words. This is correctness-first Phase 1 behavior.
- The `_ds` downsampled SAD family is not implemented yet.
- This is still a primitive, not the encoder pipeline. End-to-end AV2 bitstream generation remains to be built.
