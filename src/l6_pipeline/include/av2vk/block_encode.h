// Pipeline layer (l6_pipeline) for the AV2 Vulkan encoder.
// First composed encoder path: intra DC prediction -> residual -> FDCT4x4 ->
// quantization -> inverse transform reconstruction for one 4x4 block.
#ifndef AV2VK_BLOCK_ENCODE_H_
#define AV2VK_BLOCK_ENCODE_H_

#include <array>
#include <cstdint>
#include <vector>

#include "av2vk/vk_compute.h"

namespace av2vk {

struct IntraBlock4x4Params {
  int bit_depth = 8;
  int log_scale = 0;
  std::array<int32_t, 2> zbin = {0, 0};
  std::array<int32_t, 2> rnd = {0, 0};
  std::array<int32_t, 2> quant = {0, 0};
  std::array<int32_t, 2> quant_shift = {0, 0};
  std::array<int32_t, 2> dequant = {0, 0};
  std::vector<int32_t> scan;  // at least 16 entries
  // true: lossless inverse (IWHT4x4); false: general inverse DCT_DCT.
  bool lossless = true;
  // true: use AVM adaptive quantization (qm_ptr/iqm_ptr are still NULL).
  bool adaptive_quant = false;
};

struct IntraBlock4x4Result {
  std::vector<uint16_t> prediction;  // 16, stride 4
  std::vector<int32_t> coeff;        // 16
  std::vector<int32_t> qcoeff;       // 16
  std::vector<int32_t> dqcoeff;      // 16
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 16, stride 4
};

// Runs the composed 4x4 intra encode path on Vulkan:
//   1. HighbdDcPredictor(4x4) -> prediction
//   2. residual = src - prediction
//   3. Fdct4x4(residual, stride 4) -> coeff
//   4. HighbdQuantizeB(coeff, scan, 16, ..., adaptive_quant) -> qcoeff,
//      dqcoeff, eob
//   5. reconstruction starting from prediction:
//      lossless=true  -> HighbdIwht4x4(dqcoeff, eob, bit_depth, 4)
//      lossless=false -> HighbdIdct4x4Add(dqcoeff, bit_depth, 4)
// Every stage is bit-exact with the pinned AVM v1.0.0 CPU functions named in
// docs/avm_block_encode_2026-12-27.md. Returns false with compute->last_error()
// set on failure.
bool EncodeIntraBlock4x4(VulkanCompute *compute,
                           const std::vector<uint16_t> &src,
                           const std::vector<uint16_t> &above,
                           const std::vector<uint16_t> &left,
                           const IntraBlock4x4Params &params,
                           IntraBlock4x4Result *result);

}  // namespace av2vk

#endif  // AV2VK_BLOCK_ENCODE_H_
