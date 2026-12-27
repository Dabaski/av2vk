// First AV2 transform on Vulkan: avm_fdct4x4_c parity against AVM v1.0.0.
// Golden input/output cases come from generated/avm_fdct4x4_golden.h, which
// was produced by tools/golden_gen/avm_fdct4x4_golden.cpp linked to AVM.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_fdct4x4_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmFdct4x4GoldenCaseCount; ++i) {
    const av2vk::golden::AvmFdct4x4GoldenCase &c =
        av2vk::golden::kFdct4x4GoldenCases[i];
    const int input_len = 4 * c.stride;
    std::vector<int16_t> input(c.input, c.input + input_len);
    std::vector<int32_t> got;
    if (!compute.Fdct4x4(input, c.stride, &got)) {
      std::printf("FAIL: Fdct4x4(%s): %s\n", c.name, compute.last_error().c_str());
      return 1;
    }
    bool ok = got.size() == 16;
    int mismatches = 0;
    for (int k = 0; ok && k < 16; ++k) {
      if (got[k] != c.expected[k]) mismatches++;
    }
    ok = ok && mismatches == 0;
    std::printf("case=%s stride=%d expected[0]=%d got[0]=%d expected[15]=%d got[15]=%d mismatches=%d %s\n",
                c.name, c.stride, c.expected[0], got[0], c.expected[15],
                got[15], mismatches, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d FDCT4x4 case(s) failed\n", failures);
    return 1;
  }
  std::printf("fdct4x4_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 avm_fdct4x4_c)\n",
              av2vk::golden::kAvmFdct4x4GoldenCaseCount);
  return 0;
}
