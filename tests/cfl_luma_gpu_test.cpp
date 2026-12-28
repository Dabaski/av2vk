// Luma-input CFL prediction (subsample + average subtract + alpha predict) on
// Vulkan, bit-exact with pinned AVM v1.0.0 CFL subsampling, average
// subtraction and prediction sequence.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_cfl_luma_golden.h"

int main() {
  if (!av2vk::IsVulkanLoaderAvailable()) {
    std::printf("SKIP: Vulkan loader (vulkan-1.dll / libvulkan) not available\n");
    return 0;
  }
  if (av2vk::EnumerateVulkanComputeDevices().empty()) {
    std::printf("SKIP: no Vulkan compute device available\n");
    return 0;
  }
  av2vk::VulkanCompute compute;
  if (!compute.Initialize()) {
    std::printf("FAIL: VulkanCompute::Initialize: %s\n",
                compute.last_error().c_str());
    return 1;
  }

  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmCflLumaGoldenCaseCount; ++i) {
    const av2vk::golden::AvmCflLumaGoldenCase &c =
        av2vk::golden::kCflLumaGoldenCases[i];
    const size_t luma_size = static_cast<size_t>(2 * c.chroma_height) * c.luma_stride;
    const size_t dst_size = static_cast<size_t>(c.chroma_height) * c.dst_stride;
    const std::vector<uint16_t> luma(c.luma, c.luma + luma_size);
    std::vector<uint16_t> dst(c.before, c.before + dst_size);
    if (!compute.HighbdCflPredictLuma(luma, c.luma_stride, c.chroma_width,
                                       c.chroma_height, c.filter_type,
                                       c.alpha_q3, c.bit_depth, c.dst_stride,
                                       &dst)) {
      std::printf("FAIL: HighbdCflPredictLuma(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (dst.size() != dst_size) {
      std::printf("FAIL: %s dst size %zu expected %zu\n", c.name, dst.size(),
                  dst_size);
      return 1;
    }
    for (size_t k = 0; k < dst_size; ++k) {
      if (dst[k] != c.after[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %zu: expected=%u got=%u\n", c.name, k,
                      static_cast<unsigned>(c.after[k]),
                      static_cast<unsigned>(dst[k]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d filter=%d bd=%d alpha_q3=%d luma_stride=%d dst_stride=%d before[0]=%u after[0]=%u/%u after[%zu]=%u/%u mismatches=%d %s\n",
                c.name, c.chroma_width, c.chroma_height, c.filter_type,
                c.bit_depth, c.alpha_q3, c.luma_stride, c.dst_stride,
                static_cast<unsigned>(c.before[0]),
                static_cast<unsigned>(c.after[0]),
                static_cast<unsigned>(dst[0]), dst_size - 1,
                static_cast<unsigned>(c.after[dst_size - 1]),
                static_cast<unsigned>(dst[dst_size - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d CFL luma case(s) failed\n", failures);
    return 1;
  }
  std::printf("cfl_luma_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 CFL luma prediction)\n",
              av2vk::golden::kAvmCflLumaGoldenCaseCount);
  return 0;
}
