// 4:2:0 Y/U/V frame-level intra encode with automatic per-block CFL alpha
// derivation against AVM v1.0.0 composed goldens.
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_frame_yuv_cfl_auto_golden.h"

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
    static const int32_t kScan8[64] = {
        0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 32, 25, 18, 11, 4, 40,
        33, 26, 19, 12, 5, 48, 41, 34, 27, 20, 13, 6, 56, 49, 42, 35,
        28, 21, 14, 7, 57, 50, 43, 36, 29, 22, 15, 58, 51, 44, 37, 30,
        23, 59, 52, 45, 38, 31, 60, 53, 46, 39, 61, 54, 47, 62, 55, 63,
    };
    static const int32_t kScan16[256] = {
        0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80,
        65, 50, 35, 20, 5, 96, 81, 66, 51, 36, 21, 6, 112, 97, 82, 67,
        52, 37, 22, 7, 128, 113, 98, 83, 68, 53, 38, 23, 8, 144, 129, 114,
        99, 84, 69, 54, 39, 24, 9, 160, 145, 130, 115, 100, 85, 70, 55, 40,
        25, 10, 176, 161, 146, 131, 116, 101, 86, 71, 56, 41, 26, 11, 192, 177,
        162, 147, 132, 117, 102, 87, 72, 57, 42, 27, 12, 208, 193, 178, 163, 148,
        133, 118, 103, 88, 73, 58, 43, 28, 13, 224, 209, 194, 179, 164, 149, 134,
        119, 104, 89, 74, 59, 44, 29, 14, 240, 225, 210, 195, 180, 165, 150, 135,
        120, 105, 90, 75, 60, 45, 30, 15, 241, 226, 211, 196, 181, 166, 151, 136,
        121, 106, 91, 76, 61, 46, 31, 242, 227, 212, 197, 182, 167, 152, 137, 122,
        107, 92, 77, 62, 47, 243, 228, 213, 198, 183, 168, 153, 138, 123, 108, 93,
        78, 63, 244, 229, 214, 199, 184, 169, 154, 139, 124, 109, 94, 79, 245, 230,
        215, 200, 185, 170, 155, 140, 125, 110, 95, 246, 231, 216, 201, 186, 171, 156,
        141, 126, 111, 247, 232, 217, 202, 187, 172, 157, 142, 127, 248, 233, 218, 203,
        188, 173, 158, 143, 249, 234, 219, 204, 189, 174, 159, 250, 235, 220, 205, 190,
        175, 251, 236, 221, 206, 191, 252, 237, 222, 207, 253, 238, 223, 254, 239, 255,
    };
  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmFrameYuvCflAutoGoldenCaseCount; ++i) {
    const av2vk::golden::AvmFrameYuvCflAutoGoldenCase &c = av2vk::golden::kFrameYuvCflAutoGoldenCases[i];
    const size_t y_plane = static_cast<size_t>(c.width) * c.height;
    const size_t c_plane = static_cast<size_t>(c.width / 2) * (c.height / 2);
    const std::vector<uint16_t> ys(c.y_src, c.y_src + y_plane);
    const std::vector<uint16_t> us(c.u_src, c.u_src + c_plane);
    const std::vector<uint16_t> vs(c.v_src, c.v_src + c_plane);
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
    const int32_t *scan = c.block_size == 8 ? kScan8 : kScan16;
    params.scan.assign(scan, scan + c.block_size * c.block_size);
    av2vk::IntraCflParams cfl;
    cfl.use_cfl_u = c.use_cfl_u != 0;
    cfl.use_cfl_v = c.use_cfl_v != 0;
    cfl.auto_alpha_u = c.use_cfl_u != 0;
    cfl.auto_alpha_v = c.use_cfl_v != 0;
    cfl.alpha_u_q3 = c.alpha_u_q3;
    cfl.alpha_v_q3 = c.alpha_v_q3;
    cfl.filter_type = c.filter_type;

    av2vk::IntraYuv420FrameResult r;
    if (!av2vk::EncodeIntraFrameDcYuv420(&compute, ys, us, vs, c.width, c.height,
                                          c.block_size, params, &r, &cfl)) {
      std::printf("FAIL: EncodeIntraFrameDcYuv420(%s): %s\n", c.name, compute.last_error().c_str());
      return 1;
    }
    int mismatches = 0;
    auto checkPlane = [&](const char *pname, const av2vk::IntraFrameMultiBlockResult &res,
                           int pw, int ph, const uint16_t *exp_recon,
                           const int32_t *exp_qcoeff, const uint16_t *exp_eob) {
      const size_t plane = static_cast<size_t>(pw) * ph;
      const int bw = pw / c.block_size;
      const int bh = ph / c.block_size;
      const int blocks = bw * bh;
      int local = 0;
      if (res.block_size != c.block_size || res.blocks_x != bw || res.blocks_y != bh ||
          res.coeffs_per_block != c.block_size * c.block_size) {
        local++;
      }
      if (res.recon.size() != plane) { local++; }
      else {
        for (size_t k = 0; k < plane; ++k) {
          if (res.recon[k] != exp_recon[k]) {
            if (mismatches + local < 3)
              std::printf("  mismatch %s %s recon[%zu]: expected=%u got=%u\n", c.name, pname, k,
                          static_cast<unsigned>(exp_recon[k]), static_cast<unsigned>(res.recon[k]));
            local++;
          }
        }
      }
      const size_t qsize = static_cast<size_t>(blocks) * c.block_size * c.block_size;
      if (res.qcoeff.size() != qsize) { local++; }
      else {
        for (size_t k = 0; k < qsize; ++k) {
          if (res.qcoeff[k] != exp_qcoeff[k]) {
            if (mismatches + local < 3)
              std::printf("  mismatch %s %s qcoeff[%zu]: expected=%d got=%d\n", c.name, pname, k, exp_qcoeff[k], res.qcoeff[k]);
            local++;
          }
        }
      }
      if (res.eob.size() != static_cast<size_t>(blocks)) { local++; }
      else {
        for (int bi = 0; bi < blocks; ++bi) {
          if (res.eob[static_cast<size_t>(bi)] != exp_eob[bi]) {
            if (mismatches + local < 3)
              std::printf("  mismatch %s %s eob[%d]: expected=%u got=%u\n", c.name, pname, bi,
                          static_cast<unsigned>(exp_eob[bi]), static_cast<unsigned>(res.eob[static_cast<size_t>(bi)]));
            local++;
          }
        }
      }
      const bool ok = local == 0;
      std::printf("case=%s plane=%s %dx%d bs=%d blocks=%d eob[0]=%u/%u recon[0]=%u/%u recon[%zu]=%u/%u mismatches=%d %s\n",
                  c.name, pname, pw, ph, c.block_size, blocks,
                  static_cast<unsigned>(exp_eob[0]), static_cast<unsigned>(res.eob[0]),
                  static_cast<unsigned>(exp_recon[0]), static_cast<unsigned>(res.recon[0]),
                  plane - 1, static_cast<unsigned>(exp_recon[plane - 1]),
                  static_cast<unsigned>(res.recon[plane - 1]), local, ok ? "OK" : "MISMATCH");
      mismatches += local;
    };
    checkPlane("Y", r.y, c.width, c.height, c.y_recon, c.y_qcoeff, c.y_eob);
    checkPlane("U", r.u, c.width / 2, c.height / 2, c.u_recon, c.u_qcoeff, c.u_eob);
    checkPlane("V", r.v, c.width / 2, c.height / 2, c.v_recon, c.v_qcoeff, c.v_eob);
    if (mismatches != 0) failures++;
  }
  if (failures != 0) { std::printf("FAIL: %d auto-alpha YUV420 CFL frame case(s) failed\n", failures); return 1; }
  std::printf("frame_yuv_cfl_auto_gpu_test PASS (%d cases, 6 planes, bit-exact with AVM v1.0.0 auto-alpha YUV420 CFL frame composition)\n",
              av2vk::golden::kAvmFrameYuvCflAutoGoldenCaseCount);
  return 0;
}
