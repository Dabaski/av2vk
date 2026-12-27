// First composed Vulkan encoder path (l6_pipeline) against AVM v1.0.0.
// Runs DC predictor -> residual -> FDCT4x4 -> quantize -> IWHT4x4 reconstruction
// through VulkanCompute and compares every intermediate and final value with
// generated/avm_block_encode_golden.h (computed by the pinned AVM CPU library).
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_block_encode_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmBlockEncodeGoldenCaseCount; ++i) {
    const av2vk::golden::AvmBlockEncodeGoldenCase &c =
        av2vk::golden::kBlockEncodeGoldenCases[i];
    const std::vector<uint16_t> src(c.src, c.src + 16);
    const std::vector<uint16_t> above(c.above, c.above + 4);
    const std::vector<uint16_t> left(c.left, c.left + 4);
    av2vk::IntraBlock4x4Params params;
    params.bit_depth = c.bit_depth;
    params.log_scale = c.log_scale;
    params.lossless = c.lossless != 0;
    params.adaptive_quant = c.adaptive != 0;
    params.zbin = {c.zbin[0], c.zbin[1]};
    params.rnd = {c.rnd[0], c.rnd[1]};
    params.quant = {c.quant[0], c.quant[1]};
    params.quant_shift = {c.quant_shift[0], c.quant_shift[1]};
    params.dequant = {c.dequant[0], c.dequant[1]};
    params.scan.assign(std::begin(av2vk::golden::kBlock4x4Scan),
                        std::end(av2vk::golden::kBlock4x4Scan));

    av2vk::IntraBlock4x4Result r;
    if (!av2vk::EncodeIntraBlock4x4(&compute, src, above, left, params, &r)) {
      std::printf("FAIL: EncodeIntraBlock4x4(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    auto expect16u16 = [&](const char *what, const std::vector<uint16_t> &got,
                            const uint16_t *exp) {
      if (got.size() != 16) {
        std::printf("FAIL: %s %s size %zu\n", c.name, what, got.size());
        mismatches++;
        return;
      }
      for (int k = 0; k < 16; ++k) {
        if (got[k] != exp[k]) {
          if (mismatches < 3)
            std::printf("  mismatch %s %s[%d]: expected=%u got=%u\n", c.name,
                        what, k, static_cast<unsigned>(exp[k]),
                        static_cast<unsigned>(got[k]));
          mismatches++;
        }
      }
    };
    auto expect16i32 = [&](const char *what, const std::vector<int32_t> &got,
                            const int32_t *exp) {
      if (got.size() != 16) {
        std::printf("FAIL: %s %s size %zu\n", c.name, what, got.size());
        mismatches++;
        return;
      }
      for (int k = 0; k < 16; ++k) {
        if (got[k] != exp[k]) {
          if (mismatches < 3)
            std::printf("  mismatch %s %s[%d]: expected=%d got=%d\n", c.name,
                        what, k, exp[k], got[k]);
          mismatches++;
        }
      }
    };
    expect16u16("pred", r.prediction, c.pred);
    expect16i32("coeff", r.coeff, c.coeff);
    expect16i32("qcoeff", r.qcoeff, c.qcoeff);
    expect16i32("dqcoeff", r.dqcoeff, c.dqcoeff);
    if (r.eob != c.eob) {
      std::printf("  mismatch %s eob: expected=%u got=%u\n", c.name,
                  static_cast<unsigned>(c.eob), static_cast<unsigned>(r.eob));
      mismatches++;
    }
    expect16u16("recon", r.recon, c.recon);

    const bool ok = mismatches == 0;
    std::printf("case=%s bd=%d log_scale=%d lossless=%d adaptive=%d expected_eob=%u got_eob=%u pred[0]=%u/%u recon[15]=%u/%u mismatches=%d %s\n",
                c.name, c.bit_depth, c.log_scale, c.lossless, c.adaptive,
                static_cast<unsigned>(c.eob), static_cast<unsigned>(r.eob),
                static_cast<unsigned>(c.pred[0]),
                static_cast<unsigned>(r.prediction[0]),
                static_cast<unsigned>(c.recon[15]),
                static_cast<unsigned>(r.recon[15]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d block encode case(s) failed\n", failures);
    return 1;
  }
  std::printf("block_encode_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 CPU composition)\n",
              av2vk::golden::kAvmBlockEncodeGoldenCaseCount);
  return 0;
}
