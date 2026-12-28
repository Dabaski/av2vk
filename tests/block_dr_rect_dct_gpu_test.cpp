// Rectangular composed directional DCT block test (EncodeIntraBlockDr) against
// an AVM v1.0.0 composition.
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_block_dr_rect_dct_golden.h"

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
    std::printf("FAIL: VulkanCompute::Initialize: %s\n", compute.last_error().c_str());
    return 1;
  }

  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmBlockDrRectDctGoldenCaseCount; ++i) {
    const av2vk::golden::AvmBlockDrRectDctGoldenCase &c = av2vk::golden::kBlockDrRectDctGoldenCases[i];
    const int area = c.width * c.height;
    const size_t edge_len = static_cast<size_t>(c.width + c.height + 3);
    const std::vector<uint16_t> src(c.src, c.src + area);
    const std::vector<uint16_t> above(c.above, c.above + edge_len);
    const std::vector<uint16_t> left(c.left, c.left + edge_len);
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
    params.transform_type = av2vk::IntraTransformType::kDctDct;
    const int32_t *scan = av2vk::golden::kBlockDrRectScan16x8;
    if (c.width == 4 && c.height == 8) scan = av2vk::golden::kBlockDrRectScan4x8;
    else if (c.width == 8 && c.height == 4) scan = av2vk::golden::kBlockDrRectScan8x4;
    else if (c.width == 8 && c.height == 16) scan = av2vk::golden::kBlockDrRectScan8x16;
    else if (c.width == 4 && c.height == 16) scan = av2vk::golden::kBlockDrRectScan4x16;
    else if (c.width == 16 && c.height == 4) scan = av2vk::golden::kBlockDrRectScan16x4;
    else if (c.width == 16 && c.height == 32) scan = av2vk::golden::kBlockDrRectScan16x32;
    else if (c.width == 32 && c.height == 16) scan = av2vk::golden::kBlockDrRectScan32x16;
    params.scan.assign(scan, scan + area);

    av2vk::IntraBlockDrResult r;
    if (!av2vk::EncodeIntraBlockDr(&compute, src, above, left, c.width, c.height,
                                    c.angle, c.use_idif != 0,
                                    c.disable_edge_filter != 0, c.filter_type,
                                    params, &r)) {
      std::printf("FAIL: EncodeIntraBlockDr(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    auto checkPixels = [&](const char *what, const std::vector<uint16_t> &got,
                            const uint16_t *exp) {
      if (got.size() != static_cast<size_t>(area)) { mismatches++; return; }
      for (int k = 0; k < area; ++k) {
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
      if (got.size() != static_cast<size_t>(area)) { mismatches++; return; }
      for (int k = 0; k < area; ++k) {
        if (got[static_cast<size_t>(k)] != exp[k]) {
          if (mismatches < 3)
            std::printf("  mismatch %s %s[%d]: expected=%d got=%d\n", c.name,
                        what, k, exp[k], got[static_cast<size_t>(k)]);
          mismatches++;
        }
      }
    };
    if (r.width != c.width || r.height != c.height) mismatches++;
    checkPixels("pred", r.prediction, c.pred);
    checkCoeffs("coeff", r.coeff, c.coeff);
    checkCoeffs("qcoeff", r.qcoeff, c.qcoeff);
    checkCoeffs("dqcoeff", r.dqcoeff, c.dqcoeff);
    if (r.eob != c.eob) mismatches++;
    checkPixels("recon", r.recon, c.recon);
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d angle=%d idif=%d bd=%d adaptive=%d ncoeff=%d expected_eob=%u got_eob=%u pred[0]=%u/%u recon[last]=%u/%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.angle, c.use_idif, c.bit_depth,
                c.adaptive, c.ncoeff, static_cast<unsigned>(c.eob),
                static_cast<unsigned>(r.eob), static_cast<unsigned>(c.pred[0]),
                static_cast<unsigned>(r.prediction[0]),
                static_cast<unsigned>(c.recon[area - 1]),
                static_cast<unsigned>(r.recon[area - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d rectangular directional block case(s) failed\n", failures);
    return 1;
  }
  std::printf("block_dr_rect_dct_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 rectangular directional DCT block composition)\n",
              av2vk::golden::kAvmBlockDrRectDctGoldenCaseCount);
  return 0;
}
