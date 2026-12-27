// First frame-level intra encode loop (l6_pipeline) against an AVM v1.0.0
// composed golden. Runs DC-family prediction by availability -> FDCT4x4 ->
// quantize -> IWHT4x4 or IDCT4x4 reconstruction for every 4x4 block in raster
// order, feeding reconstructed pixels back into later predictions.
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_frame_encode_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmFrameEncodeGoldenCaseCount; ++i) {
    const av2vk::golden::AvmFrameEncodeGoldenCase &c =
        av2vk::golden::kFrameEncodeGoldenCases[i];
    const size_t plane = static_cast<size_t>(c.width) * c.height;
    const std::vector<uint16_t> src(c.src, c.src + plane);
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
    params.scan.assign(std::begin(av2vk::golden::kFrameEncodeScan),
                        std::end(av2vk::golden::kFrameEncodeScan));

    av2vk::IntraFrameEncodeResult r;
    if (!av2vk::EncodeIntraFrameDc4x4(&compute, src, c.width, c.height, params,
                                       &r)) {
      std::printf("FAIL: EncodeIntraFrameDc4x4(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (r.recon.size() != plane) {
      std::printf("FAIL: %s recon size %zu expected %zu\n", c.name,
                  r.recon.size(), plane);
      return 1;
    }
    for (size_t k = 0; k < plane; ++k) {
      if (r.recon[k] != c.recon[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s recon[%zu]: expected=%u got=%u\n", c.name,
                      k, static_cast<unsigned>(c.recon[k]),
                      static_cast<unsigned>(r.recon[k]));
        }
        mismatches++;
      }
    }
    if (r.qcoeff.size() != static_cast<size_t>(c.num_blocks) * 16) {
      std::printf("FAIL: %s qcoeff size %zu\n", c.name, r.qcoeff.size());
      return 1;
    }
    for (size_t k = 0; k < r.qcoeff.size(); ++k) {
      if (r.qcoeff[k] != c.qcoeff[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s qcoeff[%zu]: expected=%d got=%d\n",
                      c.name, k, c.qcoeff[k], r.qcoeff[k]);
        }
        mismatches++;
      }
    }
    for (int bi = 0; bi < c.num_blocks; ++bi) {
      if (r.eob[static_cast<size_t>(bi)] != c.eob[bi]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s eob[%d]: expected=%u got=%u\n", c.name, bi,
                      static_cast<unsigned>(c.eob[bi]),
                      static_cast<unsigned>(r.eob[static_cast<size_t>(bi)]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d bd=%d lossless=%d adaptive=%d blocks=%d eob[0]=%u/%u recon[0]=%u/%u recon[%zu]=%u/%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.bit_depth, c.lossless, c.adaptive,
                c.num_blocks, static_cast<unsigned>(c.eob[0]),
                static_cast<unsigned>(r.eob[0]),
                static_cast<unsigned>(c.recon[0]),
                static_cast<unsigned>(r.recon[0]), plane - 1,
                static_cast<unsigned>(c.recon[plane - 1]),
                static_cast<unsigned>(r.recon[plane - 1]), mismatches,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d frame encode case(s) failed\n", failures);
    return 1;
  }
  std::printf("frame_encode_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 frame composition)\n",
              av2vk::golden::kAvmFrameEncodeGoldenCaseCount);
  return 0;
}
