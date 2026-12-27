// Availability-aware DC intra predictors (dc_128, dc_left, dc_top) on Vulkan,
// bit-exact with pinned AVM v1.0.0 (avm_dsp/intrapred.c:382-428).
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_dc_edge_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmDcEdgeGoldenCaseCount; ++i) {
    const av2vk::golden::AvmDcEdgeGoldenCase &c =
        av2vk::golden::kDcEdgeGoldenCases[i];
    std::vector<uint16_t> above_ext(static_cast<size_t>(c.width) + 2);
    std::vector<uint16_t> left_ext(static_cast<size_t>(c.height) + 2);
    for (int k = 0; k < c.width + 2; ++k) {
      above_ext[static_cast<size_t>(k)] = av2vk::golden::AvmDcEdgeInput(c.seed, k);
    }
    for (int k = 0; k < c.height + 2; ++k) {
      left_ext[static_cast<size_t>(k)] =
          av2vk::golden::AvmDcEdgeInput(c.seed ^ 0xA5A5A5A5u, k);
    }
    const uint16_t sentinel = 0xBEEFu;
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.stride, sentinel);
    if (!compute.HighbdIntraPredictor(
            static_cast<av2vk::IntraPredictorMode>(c.mode), above_ext, left_ext,
            c.width, c.height, c.stride, &dst, c.bit_depth)) {
      std::printf("FAIL: HighbdIntraPredictor(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        if (dst[static_cast<size_t>(y) * c.stride + x] != c.expected) {
          if (mismatches < 3) {
            std::printf("  mismatch %s at (%d,%d): expected=%u got=%u\n", c.name,
                        x, y, static_cast<unsigned>(c.expected),
                        static_cast<unsigned>(dst[static_cast<size_t>(y) * c.stride + x]));
          }
          mismatches++;
        }
      }
      for (int x = c.width; x < c.stride; ++x) {
        if (dst[static_cast<size_t>(y) * c.stride + x] != sentinel) {
          std::printf("  FAIL %s: padding overwritten at (%d,%d)\n", c.name, x, y);
          return 1;
        }
      }
    }
    const bool ok = mismatches == 0;
    if (!ok || (i % 10 == 0)) {
      std::printf("case=%s mode=%d bd=%d %dx%d expected=%u got[0]=%u mismatches=%d %s\n",
                  c.name, c.mode, c.bit_depth, c.width, c.height,
                  static_cast<unsigned>(c.expected),
                  static_cast<unsigned>(dst[0]), mismatches, ok ? "OK" : "MISMATCH");
    }
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d DC edge case(s) failed\n", failures);
    return 1;
  }
  std::printf("dc_edge_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 dc_128/dc_left/dc_top)\n",
              av2vk::golden::kAvmDcEdgeGoldenCaseCount);
  return 0;
}
