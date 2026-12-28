// IDTX (identity transform) forward and inverse+add on Vulkan, bit-exact with
// pinned AVM v1.0.0 fwd_txfm_c / inv_txfm_c for TX_4X4/8X8/16X16/32X32.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_idtx_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmIdtxGoldenCaseCount; ++i) {
    const av2vk::golden::AvmIdtxGoldenCase &c =
        av2vk::golden::kIdtxGoldenCases[i];
    const int n = c.size * c.size;
    const size_t plane = static_cast<size_t>(c.size) * c.stride;
    const std::vector<int16_t> input(c.input, c.input + plane);
    std::vector<int32_t> fwd;
    if (!compute.HighbdIdtxForward(input, c.stride, c.size, &fwd)) {
      std::printf("FAIL: HighbdIdtxForward(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (fwd.size() != static_cast<size_t>(n)) {
      std::printf("FAIL: %s fwd size %zu expected %d\n", c.name, fwd.size(), n);
      return 1;
    }
    for (int k = 0; k < n; ++k) {
      if (fwd[static_cast<size_t>(k)] != c.fwd_expected[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s fwd[%d]: expected=%d got=%d\n", c.name, k,
                      c.fwd_expected[k], fwd[static_cast<size_t>(k)]);
        }
        mismatches++;
      }
    }
    const std::vector<int32_t> inv_input(c.inv_input, c.inv_input + n);
    std::vector<uint16_t> dest(c.before, c.before + plane);
    if (!compute.HighbdIdtxInverseAdd(inv_input, c.size, c.bit_depth, c.stride,
                                       &dest)) {
      std::printf("FAIL: HighbdIdtxInverseAdd(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    if (dest.size() != plane) {
      std::printf("FAIL: %s dest size %zu expected %zu\n", c.name, dest.size(),
                  plane);
      return 1;
    }
    for (size_t k = 0; k < plane; ++k) {
      if (dest[k] != c.after[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s inv[%zu]: expected=%u got=%u\n", c.name,
                      k, static_cast<unsigned>(c.after[k]),
                      static_cast<unsigned>(dest[k]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s size=%d stride=%d bd=%d fwd[0]=%d/%d fwd[last]=%d/%d inv[0]=%u/%u inv[last]=%u/%u mismatches=%d %s\n",
                c.name, c.size, c.stride, c.bit_depth,
                c.fwd_expected[0], fwd[0], c.fwd_expected[n - 1], fwd[n - 1],
                static_cast<unsigned>(c.after[0]),
                static_cast<unsigned>(dest[0]),
                static_cast<unsigned>(c.after[plane - 1]),
                static_cast<unsigned>(dest[plane - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d IDTX case(s) failed\n", failures);
    return 1;
  }
  std::printf("idtx_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 IDTX transforms)\n",
              av2vk::golden::kAvmIdtxGoldenCaseCount);
  return 0;
}
