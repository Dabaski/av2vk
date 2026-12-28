// General 32x32 inverse DCT_DCT + reconstruction add on Vulkan, bit-exact with
// pinned AVM v1.0.0 inv_txfm_c (TX_32X32, DCT_DCT, non-lossless).
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_idct32x32_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmIdct32x32GoldenCaseCount; ++i) {
    const av2vk::golden::AvmIdct32x32GoldenCase &c =
        av2vk::golden::kIdct32x32GoldenCases[i];
    const std::vector<int32_t> input(c.input, c.input + 1024);
    const size_t dest_size = static_cast<size_t>(32) * c.stride;
    std::vector<uint16_t> dest(c.before, c.before + dest_size);
    if (!compute.HighbdIdct32x32Add(input, c.bit_depth, c.stride, &dest)) {
      std::printf("FAIL: HighbdIdct32x32Add(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    if (dest.size() != dest_size) {
      std::printf("FAIL: %s dest size %zu expected %zu\n", c.name, dest.size(),
                  dest_size);
      return 1;
    }
    int mismatches = 0;
    for (size_t k = 0; k < dest_size; ++k) {
      if (dest[k] != c.after[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %zu: expected=%u got=%u\n", c.name, k,
                      static_cast<unsigned>(c.after[k]),
                      static_cast<unsigned>(dest[k]));
        }
        mismatches++;
      }
    }
    std::printf("case=%s bd=%d stride=%d expected[0]=%u got[0]=%u expected[%zu]=%u got[%zu]=%u mismatches=%d %s\n",
                c.name, c.bit_depth, c.stride,
                static_cast<unsigned>(c.after[0]),
                static_cast<unsigned>(dest[0]), dest_size - 1,
                static_cast<unsigned>(c.after[dest_size - 1]), dest_size - 1,
                static_cast<unsigned>(dest[dest_size - 1]), mismatches,
                mismatches == 0 ? "OK" : "MISMATCH");
    if (mismatches != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d IDCT32x32 case(s) failed\n", failures);
    return 1;
  }
  std::printf("idct32x32_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 inv_txfm_c TX_32X32 DCT_DCT)\n",
              av2vk::golden::kAvmIdct32x32GoldenCaseCount);
  return 0;
}
