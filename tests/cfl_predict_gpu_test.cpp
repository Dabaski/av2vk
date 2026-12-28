// CFL prediction core on Vulkan, bit-exact with pinned AVM v1.0.0
// av2_cfl_predict_hbd_c (av2/common/cfl.c:184).
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_cfl_golden.h"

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
  const int kCflBufLine = 128;
  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmCflGoldenCaseCount; ++i) {
    const av2vk::golden::AvmCflGoldenCase &c = av2vk::golden::kCflGoldenCases[i];
    const size_t ac_size = static_cast<size_t>(c.height) * kCflBufLine;
    const size_t dst_size = static_cast<size_t>(c.height) * c.dst_stride;
    const std::vector<int16_t> ac(c.ac_q3, c.ac_q3 + ac_size);
    std::vector<uint16_t> dst(c.before, c.before + dst_size);
    if (!compute.HighbdCflPredict(ac, kCflBufLine, c.width, c.height,
                                   c.alpha_q3, c.bit_depth, c.dst_stride,
                                   &dst)) {
      std::printf("FAIL: HighbdCflPredict(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (dst.size() != dst_size) {
      std::printf("FAIL: %s dst size %zu expected %zu\n", c.name, dst.size(),
                  dst_size);
      return 1;
    }
    for (size_t k = 0; k < dst_size; ++k) {
      if (dst[k] != c.after[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %zu: expected=%u got=%u\n", c.name, k,
                      static_cast<unsigned>(c.after[k]),
                      static_cast<unsigned>(dst[k]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d bd=%d alpha_q3=%d stride=%d before[0]=%u after[0]=%u/%u after[%zu]=%u/%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.bit_depth, c.alpha_q3,
                c.dst_stride, static_cast<unsigned>(c.before[0]),
                static_cast<unsigned>(c.after[0]),
                static_cast<unsigned>(dst[0]), dst_size - 1,
                static_cast<unsigned>(c.after[dst_size - 1]),
                static_cast<unsigned>(dst[dst_size - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d CFL prediction case(s) failed\n", failures);
    return 1;
  }
  std::printf("cfl_predict_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 CFL prediction)\n",
              av2vk::golden::kAvmCflGoldenCaseCount);
  return 0;
}
