// Vertical and horizontal intra predictors on Vulkan, bit-exact with pinned AVM
// v1.0.0 highbd_v_predictor / highbd_h_predictor across all 25 block sizes.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_intra_vh_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmIntraVhGoldenCaseCount; ++i) {
    const av2vk::golden::AvmIntraVhGoldenCase &c =
        av2vk::golden::kIntraVhGoldenCases[i];
    const size_t plane = static_cast<size_t>(c.width) * c.height;
    const std::vector<uint16_t> above(c.above, c.above + c.width + 2);
    const std::vector<uint16_t> left(c.left, c.left + c.height + 2);
    std::vector<uint16_t> got;
    const av2vk::IntraPredictorMode mode =
        c.mode == 8 ? av2vk::IntraPredictorMode::kVertical
                     : av2vk::IntraPredictorMode::kHorizontal;
    if (!compute.HighbdIntraPredictor(mode, above, left, c.width, c.height,
                                       c.width, &got, c.bit_depth)) {
      std::printf("FAIL: HighbdIntraPredictor(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (got.size() != plane) {
      std::printf("FAIL: %s output size %zu expected %zu\n", c.name, got.size(),
                  plane);
      return 1;
    }
    for (size_t k = 0; k < plane; ++k) {
      if (got[k] != c.expected[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %zu: expected=%u got=%u\n", c.name, k,
                      static_cast<unsigned>(c.expected[k]),
                      static_cast<unsigned>(got[k]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d mode=%d expected[0]=%u got[0]=%u expected[%zu]=%u got[%zu]=%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.mode,
                static_cast<unsigned>(c.expected[0]),
                static_cast<unsigned>(got[0]), plane - 1,
                static_cast<unsigned>(c.expected[plane - 1]), plane - 1,
                static_cast<unsigned>(got[plane - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d V/H predictor case(s) failed\n", failures);
    return 1;
  }
  std::printf("intra_vh_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 V/H predictors)\n",
              av2vk::golden::kAvmIntraVhGoldenCaseCount);
  return 0;
}
