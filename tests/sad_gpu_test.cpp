// Second real AV2 primitive family on Vulkan: AVM high-bit-depth SAD.
// All 35 AVM sizes are checked bit-exactly against generated/avm_sad_golden.h,
// which was produced by tools/golden_gen/avm_sad_golden.cpp linked to AVM.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_sad_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmSadGoldenCaseCount; ++i) {
    const av2vk::golden::AvmSadGoldenCase &c =
        av2vk::golden::kSadGoldenCases[i];
    std::vector<uint16_t> src(static_cast<size_t>(c.height) * c.src_stride);
    std::vector<uint16_t> ref(static_cast<size_t>(c.height) * c.ref_stride);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.src_stride; ++x) {
        src[static_cast<size_t>(y) * c.src_stride + x] =
            av2vk::golden::AvmSadInput(c.src_seed, y * c.src_stride + x);
      }
      for (int x = 0; x < c.ref_stride; ++x) {
        ref[static_cast<size_t>(y) * c.ref_stride + x] =
            av2vk::golden::AvmSadInput(c.ref_seed, y * c.ref_stride + x);
      }
    }
    uint32_t got = 0xFFFFFFFFu;
    if (!compute.Sad(src, c.src_stride, ref, c.ref_stride, c.width, c.height,
                      &got)) {
      std::printf("FAIL: Sad(%s): %s\n", c.name, compute.last_error().c_str());
      return 1;
    }
    const bool ok = (got == c.expected);
    std::printf("case=%s width=%d height=%d expected=%u got=%u %s\n", c.name,
                c.width, c.height, c.expected, got, ok ? "OK" : "MISMATCH");
    if (!ok) mismatches++;
  }
  if (mismatches != 0) {
    std::printf("FAIL: %d SAD case(s) mismatched\n", mismatches);
    return 1;
  }
  std::printf("sad_gpu_test PASS (%d sizes, bit-exact with AVM v1.0.0 highbd SAD)\n",
              av2vk::golden::kAvmSadGoldenCaseCount);
  return 0;
}
