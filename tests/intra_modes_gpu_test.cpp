// Additional AV2 intra predictors on Vulkan: Paeth, Smooth, Smooth-V, Smooth-H.
// All 25 AVM sizes for each mode (100 cases) are checked bit-exactly against
// generated/avm_intra_modes_golden.h, produced by the AVM-linked generator.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_intra_modes_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmIntraModeGoldenCaseCount; ++i) {
    const av2vk::golden::AvmIntraModeGoldenCase &c =
        av2vk::golden::kIntraModeGoldenCases[i];
    std::vector<uint16_t> above_ext(static_cast<size_t>(c.width) + 2);
    std::vector<uint16_t> left_ext(static_cast<size_t>(c.height) + 2);
    for (int k = 0; k < c.width + 2; ++k) {
      above_ext[static_cast<size_t>(k)] = av2vk::golden::AvmIntraEdgeInput(c.seed, k);
    }
    for (int k = 0; k < c.height + 2; ++k) {
      left_ext[static_cast<size_t>(k)] =
          av2vk::golden::AvmIntraEdgeInput(c.seed ^ 0xA5A5A5A5u, k);
    }
    const uint16_t sentinel = 0xBEEFu;
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.dst_stride, sentinel);
    if (!compute.HighbdIntraPredictor(
            static_cast<av2vk::IntraPredictorMode>(c.mode), above_ext, left_ext,
            c.width, c.height, c.dst_stride, &dst)) {
      std::printf("FAIL: HighbdIntraPredictor(%s): %s\n", c.name,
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
            std::printf("  mismatch %s at (%d,%d): expected=%u got=%u\n", c.name,
                        x, y, static_cast<unsigned>(expected),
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
    std::printf("case=%s mode=%d %dx%d expected[0]=%u got[0]=%u mismatches=%d %s\n",
                c.name, c.mode, c.width, c.height,
                static_cast<unsigned>(c.expected[0]),
                static_cast<unsigned>(dst[0]), mismatches, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d intra mode case(s) failed\n", failures);
    return 1;
  }
  std::printf("intra_modes_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 intra predictors)\n",
              av2vk::golden::kAvmIntraModeGoldenCaseCount);
  return 0;
}
