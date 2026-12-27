// Next AV2 primitive on Vulkan: high-bit-depth DC intra prediction.
// All 25 AVM sizes x bit depths {8,10,12} are checked bit-exactly against
// generated/avm_dc_pred_golden.h, produced by the AVM-linked generator.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_dc_pred_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmDcPredGoldenCaseCount; ++i) {
    const av2vk::golden::AvmDcPredGoldenCase &c =
        av2vk::golden::kDcPredGoldenCases[i];
    std::vector<uint16_t> above(static_cast<size_t>(c.width));
    std::vector<uint16_t> left(static_cast<size_t>(c.height));
    for (int x = 0; x < c.width; ++x) {
      above[static_cast<size_t>(x)] = av2vk::golden::AvmDcInput(c.above_seed, x);
    }
    for (int y = 0; y < c.height; ++y) {
      left[static_cast<size_t>(y)] = av2vk::golden::AvmDcInput(c.left_seed, y);
    }
    const uint16_t sentinel = 0xBEEFu;
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.dst_stride, sentinel);
    if (!compute.HighbdDcPredictor(above, left, c.width, c.height, c.bit_depth,
                                    c.dst_stride, &dst)) {
      std::printf("FAIL: HighbdDcPredictor(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        const uint16_t expected = c.expected[static_cast<size_t>(y) * c.width + x];
        const uint16_t got = dst[static_cast<size_t>(y) * c.dst_stride + x];
        if (expected != got) {
          if (mismatches < 3) {
            std::printf("  mismatch %s at (%d,%d): expected=%u got=%u\n",
                        c.name, x, y, static_cast<unsigned>(expected),
                        static_cast<unsigned>(got));
          }
          mismatches++;
        }
      }
      for (int x = c.width; x < c.dst_stride; ++x) {
        if (dst[static_cast<size_t>(y) * c.dst_stride + x] != sentinel) {
          std::printf("  FAIL %s: padding overwritten at (%d,%d)\n", c.name, x, y);
          return 1;
        }
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s width=%d height=%d bd=%d expected[0]=%u got[0]=%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.bit_depth,
                static_cast<unsigned>(c.expected[0]),
                static_cast<unsigned>(dst[0]), mismatches, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d DC predictor case(s) failed\n", failures);
    return 1;
  }
  std::printf("dc_pred_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 highbd DC predictor)\n",
              av2vk::golden::kAvmDcPredGoldenCaseCount);
  return 0;
}
