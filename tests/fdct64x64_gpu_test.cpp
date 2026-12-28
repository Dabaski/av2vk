// 64x64 forward DCT on Vulkan, bit-exact with pinned AVM v1.0.0
// fwd_txfm_c (TX_64X64 DCT_DCT), output packed into the first 1024 coefficients.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_fdct64x64_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmFdct64x64GoldenCaseCount; ++i) {
    const av2vk::golden::AvmFdct64x64GoldenCase &c =
        av2vk::golden::kFdct64x64GoldenCases[i];
    const int input_len = 64 * c.stride;
    std::vector<int16_t> input(c.input, c.input + input_len);
    std::vector<int32_t> got;
    if (!compute.HighbdFdct64x64(input, c.stride, &got)) {
      std::printf("FAIL: HighbdFdct64x64(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (got.size() != 1024) {
      std::printf("FAIL: %s output size %zu expected 1024\n", c.name, got.size());
      return 1;
    }
    for (int k = 0; k < 1024; ++k) {
      if (got[k] != c.expected[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %d: expected=%d got=%d\n", c.name, k,
                      c.expected[k], got[k]);
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s stride=%d expected[0]=%d got[0]=%d expected[1023]=%d got[1023]=%d mismatches=%d %s\n",
                c.name, c.stride, c.expected[0], got[0], c.expected[1023],
                got[1023], mismatches, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d FDCT64x64 case(s) failed\n", failures);
    return 1;
  }
  std::printf("fdct64x64_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 64x64 forward DCT)\n",
              av2vk::golden::kAvmFdct64x64GoldenCaseCount);
  return 0;
}
