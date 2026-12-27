// Forward 4x4 Walsh-Hadamard transform on Vulkan, bit-exact with pinned
// AVM v1.0.0 av2_highbd_fwht4x4_c (the forward transform used for lossless).
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_fwht4x4_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmFwht4x4GoldenCaseCount; ++i) {
    const av2vk::golden::AvmFwht4x4GoldenCase &c =
        av2vk::golden::kFwht4x4GoldenCases[i];
    const int input_len = 4 * c.stride;
    std::vector<int16_t> input(c.input, c.input + input_len);
    std::vector<int32_t> got;
    if (!compute.HighbdFwht4x4(input, c.stride, &got)) {
      std::printf("FAIL: HighbdFwht4x4(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (got.size() != 16) {
      std::printf("FAIL: %s output size %zu expected 16\n", c.name, got.size());
      return 1;
    }
    for (int k = 0; k < 16; ++k) {
      if (got[k] != c.expected[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %d: expected=%d got=%d\n", c.name, k,
                      c.expected[k], got[k]);
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s stride=%d expected[0]=%d got[0]=%d expected[15]=%d got[15]=%d mismatches=%d %s\n",
                c.name, c.stride, c.expected[0], got[0], c.expected[15],
                got[15], mismatches, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d FWHT4x4 case(s) failed\n", failures);
    return 1;
  }
  std::printf("fwht4x4_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 av2_highbd_fwht4x4_c)\n",
              av2vk::golden::kAvmFwht4x4GoldenCaseCount);
  return 0;
}
