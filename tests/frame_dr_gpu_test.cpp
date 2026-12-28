// Directional frame-level intra encode (l6_pipeline) against AVM v1.0.0
// compositions: raster 64x64 frames with filtered directional prediction,
// availability-based edge padding, reconstruction feedback, and block transforms.
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_frame_dr_golden.h"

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
  for (int i = 0; i < av2vk::golden::kAvmFrameDrGoldenCaseCount; ++i) {
    const av2vk::golden::AvmFrameDrGoldenCase &c =
        av2vk::golden::kFrameDrGoldenCases[i];
    const size_t plane = static_cast<size_t>(c.width) * c.height;
    const std::vector<uint16_t> src(c.src, c.src + plane);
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
    const int32_t *scan = (c.block_size == 16)
                               ? av2vk::golden::kFrameDrScan16x16
                               : av2vk::golden::kFrameDrScan32x32;
    params.scan.assign(scan, scan + c.ncoeff);

    av2vk::IntraFrameMultiBlockResult r;
    if (!av2vk::EncodeIntraFrameDr(
            &compute, src, c.width, c.height, c.block_size, c.angle,
            c.use_idif != 0, c.disable_edge_filter != 0, c.filter_type,
            params, &r)) {
      std::printf("FAIL: EncodeIntraFrameDr(%s): %s\n", c.name,
                  compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    if (r.block_size != c.block_size || r.blocks_x != c.width / c.block_size ||
        r.blocks_y != c.height / c.block_size ||
        r.coeffs_per_block != c.ncoeff) {
      mismatches++;
    }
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
    const size_t qsize = static_cast<size_t>(c.num_blocks) * c.ncoeff;
    if (r.qcoeff.size() != qsize) {
      std::printf("FAIL: %s qcoeff size %zu expected %zu\n", c.name,
                  r.qcoeff.size(), qsize);
      return 1;
    }
    for (size_t k = 0; k < qsize; ++k) {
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
          std::printf("  mismatch %s eob[%d]: expected=%u got=%u\n", c.name,
                      bi, static_cast<unsigned>(c.eob[bi]),
                      static_cast<unsigned>(r.eob[static_cast<size_t>(bi)]));
        }
        mismatches++;
      }
    }
    const bool ok = mismatches == 0;
    std::printf("case=%s %dx%d bs=%d angle=%d idif=%d disable_edge_filter=%d filter_type=%d bd=%d adaptive=%d blocks=%d eob[0]=%u/%u recon[0]=%u/%u recon[%zu]=%u/%u mismatches=%d %s\n",
                c.name, c.width, c.height, c.block_size, c.angle, c.use_idif,
                c.disable_edge_filter, c.filter_type, c.bit_depth, c.adaptive,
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
    std::printf("FAIL: %d directional frame encode case(s) failed\n", failures);
    return 1;
  }
  std::printf("frame_dr_gpu_test PASS (%d cases, bit-exact with AVM v1.0.0 directional frame composition)\n",
              av2vk::golden::kAvmFrameDrGoldenCaseCount);
  return 0;
}
