// Heuristic per-block intra mode selection test: SelectIntraMode and
// EncodeIntraFrameSearch (SAD over available AVM-parity predictors).
#include <av2vk/block_encode.h>
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_frame_modes_golden.h"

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

  // Direct selector tests on a 16x16 block with fully available edges.
  const int bs = 16;
  std::vector<uint16_t> above(bs + 2, 128), left(bs + 2, 128);
  for (int i = 0; i < bs; ++i) {
    above[static_cast<size_t>(1 + i)] = static_cast<uint16_t>(20 + i * 5);
    left[static_cast<size_t>(1 + i)] = static_cast<uint16_t>(200 - i * 7);
  }
  above[bs + 1] = above[bs];
  left[bs + 1] = left[bs];
  const std::vector<av2vk::IntraPredictorMode> candidates = {
      av2vk::IntraPredictorMode::kDc, av2vk::IntraPredictorMode::kVertical,
      av2vk::IntraPredictorMode::kHorizontal, av2vk::IntraPredictorMode::kPaeth,
      av2vk::IntraPredictorMode::kSmooth, av2vk::IntraPredictorMode::kSmoothV,
      av2vk::IntraPredictorMode::kSmoothH};
  int failures = 0;
  {
    std::vector<uint16_t> src(bs * bs);
    for (int r = 0; r < bs; ++r)
      for (int c = 0; c < bs; ++c)
        src[static_cast<size_t>(r * bs + c)] = above[static_cast<size_t>(1 + c)];
    av2vk::IntraPredictorMode best = av2vk::IntraPredictorMode::kDc128;
    int64_t sad = -1;
    if (!av2vk::SelectIntraMode(&compute, src, above, left, bs, bs, 8,
                                 candidates, &best, &sad)) {
      std::printf("FAIL: SelectIntraMode(vertical): %s\n", compute.last_error().c_str());
      return 1;
    }
    const bool ok = (best == av2vk::IntraPredictorMode::kVertical && sad == 0);
    std::printf("case=select_vertical mode=%d sad=%lld %s\n", static_cast<int>(best),
                static_cast<long long>(sad), ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  {
    std::vector<uint16_t> src(bs * bs);
    for (int r = 0; r < bs; ++r)
      for (int c = 0; c < bs; ++c)
        src[static_cast<size_t>(r * bs + c)] = left[static_cast<size_t>(1 + r)];
    av2vk::IntraPredictorMode best = av2vk::IntraPredictorMode::kDc128;
    int64_t sad = -1;
    if (!av2vk::SelectIntraMode(&compute, src, above, left, bs, bs, 8,
                                 candidates, &best, &sad)) {
      std::printf("FAIL: SelectIntraMode(horizontal): %s\n", compute.last_error().c_str());
      return 1;
    }
    const bool ok = (best == av2vk::IntraPredictorMode::kHorizontal && sad == 0);
    std::printf("case=select_horizontal mode=%d sad=%lld %s\n", static_cast<int>(best),
                static_cast<long long>(sad), ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  {
    std::vector<uint16_t> flat_above(bs + 2, 128), flat_left(bs + 2, 128);
    std::vector<uint16_t> src(bs * bs, 128);
    av2vk::IntraPredictorMode best = av2vk::IntraPredictorMode::kVertical;
    int64_t sad = -1;
    if (!av2vk::SelectIntraMode(&compute, src, flat_above, flat_left, bs, bs, 8,
                                 candidates, &best, &sad)) {
      std::printf("FAIL: SelectIntraMode(flat): %s\n", compute.last_error().c_str());
      return 1;
    }
    const bool ok = (best == av2vk::IntraPredictorMode::kDc && sad == 0);
    std::printf("case=select_flat_tie mode=%d sad=%lld %s\n", static_cast<int>(best),
                static_cast<long long>(sad), ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }

  // Frame-level search on a constant 128 frame: DC availability modes tie at
  // SAD 0 and are selected first; reconstruction is exact and eob is zero.
  {
    const int width = 32, height = 32, block = 16;
    std::vector<uint16_t> frame(static_cast<size_t>(width) * height, 128);
    av2vk::IntraBlock4x4Params params;
    params.bit_depth = 8;
    params.log_scale = 0;
    params.lossless = false;
    params.adaptive_quant = false;
    params.zbin = {16, 8};
    params.rnd = {8, 4};
    params.quant = {16384, 16384};
    params.quant_shift = {16384, 16384};
    params.dequant = {32, 32};
    params.scan.assign(av2vk::golden::kFrameModeScan16x16,
                        av2vk::golden::kFrameModeScan16x16 + 256);
    av2vk::IntraFrameMultiBlockResult r;
    if (!av2vk::EncodeIntraFrameSearch(&compute, frame, width, height, block,
                                        params, &r)) {
      std::printf("FAIL: EncodeIntraFrameSearch: %s\n", compute.last_error().c_str());
      return 1;
    }
    const int expected_modes[4] = {4, 5, 6, 7};  // kDc128, kDcLeft, kDcTop, kDc
    bool ok = r.predictor_modes.size() == 4 && r.recon.size() == frame.size();
    if (ok) {
      for (int i = 0; i < 4; ++i) {
        if (r.predictor_modes[static_cast<size_t>(i)] != expected_modes[i]) ok = false;
      }
      for (size_t k = 0; k < frame.size(); ++k) {
        if (r.recon[k] != 128) ok = false;
      }
      for (int i = 0; i < 4; ++i) {
        if (r.eob[static_cast<size_t>(i)] != 0) ok = false;
      }
    }
    std::printf("case=frame_search_flat128 modes=%d,%d,%d,%d recon[last]=%u eob[0]=%u %s\n",
                r.predictor_modes.size() > 0 ? r.predictor_modes[0] : -1,
                r.predictor_modes.size() > 1 ? r.predictor_modes[1] : -1,
                r.predictor_modes.size() > 2 ? r.predictor_modes[2] : -1,
                r.predictor_modes.size() > 3 ? r.predictor_modes[3] : -1,
                static_cast<unsigned>(r.recon.empty() ? 0 : r.recon.back()),
                static_cast<unsigned>(r.eob.empty() ? 0 : r.eob[0]),
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }

  if (failures != 0) {
    std::printf("FAIL: %d mode search case(s) failed\n", failures);
    return 1;
  }
  std::printf("mode_search_gpu_test PASS (heuristic SAD mode selection and frame search)\n");
  return 0;
}
