// Adaptive quantization on Vulkan: AVM avm_highbd_quantize_b_(adaptive /
// 32x32_adaptive / 64x64_adaptive) parity, plus a non-adaptive rounded-zbin
// cross-check. Golden values from tools/golden_gen/avm_quantize_adaptive_golden.cpp.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_quantize_adaptive_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmQuantizeAdaptiveGoldenCaseCount; ++i) {
    const av2vk::golden::AvmQuantizeAdaptiveGoldenCase &c =
        av2vk::golden::kQuantizeAdaptiveGoldenCases[i];
    const std::vector<int32_t> coeff(c.coeff, c.coeff + c.n_coeffs);
    const std::vector<int32_t> scan(c.scan, c.scan + c.n_coeffs);
    const std::array<int32_t, 2> zbin = {c.zbin[0], c.zbin[1]};
    const std::array<int32_t, 2> rnd = {c.rnd[0], c.rnd[1]};
    const std::array<int32_t, 2> quant = {c.quant[0], c.quant[1]};
    const std::array<int32_t, 2> qshift = {c.quant_shift[0], c.quant_shift[1]};
    const std::array<int32_t, 2> dequant = {c.dequant[0], c.dequant[1]};
    std::vector<int32_t> qout;
    std::vector<int32_t> dqout;
    uint16_t eob = 0xFFFF;
    if (!compute.HighbdQuantizeB(coeff, scan, c.n_coeffs, zbin, rnd, quant,
                                  qshift, dequant, c.log_scale, &qout, &dqout,
                                  &eob, c.adaptive != 0)) {
      std::printf("FAIL: HighbdQuantizeB(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (qout.size() != static_cast<size_t>(c.n_coeffs) ||
        dqout.size() != static_cast<size_t>(c.n_coeffs)) {
      std::printf("FAIL: %s output size q=%zu dq=%zu expected=%d\n", c.name,
                  qout.size(), dqout.size(), c.n_coeffs);
      return 1;
    }
    for (int k = 0; k < c.n_coeffs; ++k) {
      if (qout[k] != c.qcoeff[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch qcoeff[%d]: expected=%d got=%d (%s)\n", k,
                      c.qcoeff[k], qout[k], c.name);
        }
        mismatches++;
      }
      if (dqout[k] != c.dqcoeff[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch dqcoeff[%d]: expected=%d got=%d (%s)\n", k,
                      c.dqcoeff[k], dqout[k], c.name);
        }
        mismatches++;
      }
    }
    if (eob != c.eob) mismatches++;
    std::printf("case=%s adaptive=%d n=%d log_scale=%d expected_eob=%u got_eob=%u q[0]=%d/%d dq[0]=%d/%d mismatches=%d %s\n",
                c.name, c.adaptive, c.n_coeffs, c.log_scale,
                static_cast<unsigned>(c.eob), static_cast<unsigned>(eob),
                c.qcoeff[0], qout[0], c.dqcoeff[0], dqout[0], mismatches,
                mismatches == 0 ? "OK" : "MISMATCH");
    if (mismatches != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d adaptive quantize case(s) failed\n", failures);
    return 1;
  }
  std::printf("quantize_adaptive_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0)\n",
              av2vk::golden::kAvmQuantizeAdaptiveGoldenCaseCount);
  return 0;
}
