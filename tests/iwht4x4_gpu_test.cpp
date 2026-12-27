// First AV2 inverse transform on Vulkan: lossless 4x4 inverse Walsh-Hadamard
// (AVM av2_highbd_iwht4x4_add: eob > 1 uses 16_add, else 1_add).
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_iwht4x4_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmIwht4x4GoldenCaseCount; ++i) {
    const av2vk::golden::AvmIwht4x4GoldenCase &c =
        av2vk::golden::kIwht4x4GoldenCases[i];
    const std::vector<int32_t> input(c.input, c.input + 16);
    const size_t dest_size = static_cast<size_t>(4) * c.stride;
    std::vector<uint16_t> dest(c.dest_before, c.dest_before + dest_size);
    if (!compute.HighbdIwht4x4(input, c.eob, c.bit_depth, c.stride, &dest)) {
      std::printf("FAIL: HighbdIwht4x4(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (dest.size() != dest_size) {
      std::printf("FAIL: %s dest size %zu expected %zu\n", c.name, dest.size(),
                  dest_size);
      return 1;
    }
    for (size_t k = 0; k < dest_size; ++k) {
      if (dest[k] != c.dest_after[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %zu: expected=%u got=%u\n", c.name, k,
                      static_cast<unsigned>(c.dest_after[k]),
                      static_cast<unsigned>(dest[k]));
        }
        mismatches++;
      }
    }
    std::printf("case=%s eob=%d bd=%d stride=%d expected[0]=%u got[0]=%u mismatches=%d %s\n",
                c.name, c.eob, c.bit_depth, c.stride,
                static_cast<unsigned>(c.dest_after[0]),
                static_cast<unsigned>(dest[0]), mismatches,
                mismatches == 0 ? "OK" : "MISMATCH");
    if (mismatches != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d IWHT4x4 case(s) failed\n", failures);
    return 1;
  }
  std::printf("iwht4x4_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 highbd IWHT4x4)\n",
              av2vk::golden::kAvmIwht4x4GoldenCaseCount);
  return 0;
}
