// First real AV2 primitive on Vulkan: avm_satd_c parity against AVM v1.0.0.
// Golden input/output cases come from generated/avm_satd_golden.h, produced by
// tools/golden_gen/avm_satd_golden.cpp linked against the pinned AVM library.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_satd_golden.h"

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

  int mismatches = 0;
  for (int i = 0; i < av2vk::golden::kAvmSatdGoldenCaseCount; ++i) {
    const av2vk::golden::AvmSatdGoldenCase &c =
        av2vk::golden::kSatdGoldenCases[i];
    std::vector<int32_t> coeff(c.coeff, c.coeff + c.length);
    int32_t got = -1;
    if (!compute.Satd(coeff, &got)) {
      std::printf("FAIL: Satd(%s): %s\n", c.name, compute.last_error().c_str());
      return 1;
    }
    const bool ok = (got == c.expected);
    std::printf("case=%s length=%d expected=%d got=%d %s\n", c.name, c.length,
                c.expected, got, ok ? "OK" : "MISMATCH");
    if (!ok) mismatches++;
  }
  if (mismatches != 0) {
    std::printf("FAIL: %d SATD case(s) mismatched\n", mismatches);
    return 1;
  }
  std::printf("satd_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 avm_satd_c)\n",
              av2vk::golden::kAvmSatdGoldenCaseCount);
  return 0;
}
