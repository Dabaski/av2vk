// 64x64 composed encode path (l6_pipeline) against an AVM v1.0.0 composition:
// DC 64x64 prediction -> residual -> FDCT64x64 (packed 32x32 low frequencies) ->
// quantize (n=1024) -> IDCT64x64 add.
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_block64x64_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmBlock64x64GoldenCaseCount; ++i) {
    const av2vk::golden::AvmBlock64x64GoldenCase &c =
        av2vk::golden::kBlock64x64GoldenCases[i];
    const std::vector<uint16_t> src(c.src, c.src + 4096);
    const std::vector<uint16_t> above(c.above, c.above + 64);
    const std::vector<uint16_t> left(c.left, c.left + 64);
    av2vk::IntraBlock4x4Params params;
    params.bit_depth = c.bit_depth;
    params.log_scale = c.log_scale;
    params.lossless = false;
    params.adaptive_quant = c.adaptive != 0;
    params.zbin = {c.zbin[0], c.zbin[1]};
    params.rnd = {c.rnd[0], c.rnd[1]};
    params.quant = {c.quant[0], c.quant[1]};
    params.quant_shift = {c.quant_shift[0], c.quant_shift[1]};
    params.dequant = {c.dequant[0], c.dequant[1]};
    params.scan.assign(av2vk::golden::kBlock64x64Scan,
                         av2vk::golden::kBlock64x64Scan + 1024);
    params.predictor_mode = av2vk::IntraPredictorMode::kDc;

    av2vk::IntraBlock64x64Result r;
    if (!av2vk::EncodeIntraBlock64x64(&compute, src, above, left, params, &r)) {
      std::printf("FAIL: EncodeIntraBlock64x64(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    auto checkPixels = [&](const char *what, const std::vector<uint16_t> &got,
                            const uint16_t *exp) {
      if (got.size() != 4096) { mismatches++; return; }
      for (int k = 0; k < 4096; ++k) {
        if (got[static_cast<size_t>(k)] != exp[k]) {
          if (mismatches < 3)
            std::printf("  mismatch %s %s[%d]: expected=%u got=%u\n", c.name,
                        what, k, static_cast<unsigned>(exp[k]),
                        static_cast<unsigned>(got[static_cast<size_t>(k)]));
          mismatches++;
        }
      }
    };
    auto checkCoeffs = [&](const char *what, const std::vector<int32_t> &got,
                            const int32_t *exp) {
      if (got.size() != 1024) { mismatches++; return; }
      for (int k = 0; k < 1024; ++k) {
        if (got[static_cast<size_t>(k)] != exp[k]) {
          if (mismatches < 3)
            std::printf("  mismatch %s %s[%d]: expected=%d got=%d\n", c.name,
                        what, k, exp[k], got[static_cast<size_t>(k)]);
          mismatches++;
        }
      }
    };
    checkPixels("pred", r.prediction, c.pred);
    checkCoeffs("coeff", r.coeff, c.coeff);
    checkCoeffs("qcoeff", r.qcoeff, c.qcoeff);
    checkCoeffs("dqcoeff", r.dqcoeff, c.dqcoeff);
    if (r.eob != c.eob) mismatches++;
    checkPixels("recon", r.recon, c.recon);

    const bool ok = mismatches == 0;
    std::printf("case=%s bd=%d log_scale=%d adaptive=%d expected_eob=%u got_eob=%u pred[0]=%u/%u recon[4095]=%u/%u mismatches=%d %s\n",
                c.name, c.bit_depth, c.log_scale, c.adaptive,
                static_cast<unsigned>(c.eob), static_cast<unsigned>(r.eob),
                static_cast<unsigned>(c.pred[0]),
                static_cast<unsigned>(r.prediction[0]),
                static_cast<unsigned>(c.recon[4095]),
                static_cast<unsigned>(r.recon[4095]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d 64x64 block encode case(s) failed\n", failures);
    return 1;
  }
  std::printf("block64x64_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 64x64 composition)\n",
              av2vk::golden::kAvmBlock64x64GoldenCaseCount);
  return 0;
}
