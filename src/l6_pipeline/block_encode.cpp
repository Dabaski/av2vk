// Pipeline layer (l6_pipeline) for the AV2 Vulkan encoder.
#include "av2vk/block_encode.h"

#include <cstdint>
#include <vector>

namespace av2vk {

bool EncodeIntraBlock4x4(VulkanCompute *compute,
                           const std::vector<uint16_t> &src,
                           const std::vector<uint16_t> &above,
                           const std::vector<uint16_t> &left,
                           const IntraBlock4x4Params &params,
                           IntraBlock4x4Result *result) {
  if (compute == nullptr) return false;
  if (result == nullptr) return false;
  if (src.size() < 16) return false;
  if (params.scan.size() < 16) return false;

  // 1. Intra DC prediction (project Vulkan shader dc_pred.comp / AVM
  //    avm_highbd_dc_predictor_4x4_c).
  result->prediction.assign(16, 0);
  if (!compute->HighbdDcPredictor(above, left, 4, 4, params.bit_depth, 4,
                                   &result->prediction)) {
    return false;
  }

  // 2. Residual: src - prediction (16-bit signed, AVM residual range).
  std::vector<int16_t> residual(16);
  for (int i = 0; i < 16; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  // 3. Forward 4x4 DCT (fdct4x4.comp / AVM avm_fdct4x4_c).
  if (!compute->Fdct4x4(residual, 4, &result->coeff)) {
    return false;
  }

  // 4. Quantization (quantize.comp / AVM avm_highbd_quantize_b_c).
  if (!compute->HighbdQuantizeB(
          result->coeff, params.scan, 16, params.zbin, params.rnd,
          params.quant, params.quant_shift, params.dequant, params.log_scale,
          &result->qcoeff, &result->dqcoeff, &result->eob,
          params.adaptive_quant)) {
    return false;
  }

  // 5. Inverse transform + reconstruction add:
  //    lossless -> iwht4x4.comp / AVM av2_highbd_iwht4x4_16_add_c or _1_add_c
  //    non-lossless -> idct4x4.comp / AVM inv_txfm_c TX_4X4 DCT_DCT.
  result->recon = result->prediction;
  if (params.lossless) {
    if (!compute->HighbdIwht4x4(result->dqcoeff, result->eob, params.bit_depth,
                                 4, &result->recon)) {
      return false;
    }
  } else {
    if (!compute->HighbdIdct4x4Add(result->dqcoeff, params.bit_depth, 4,
                                     &result->recon)) {
      return false;
    }
  }
  return true;
}

}  // namespace av2vk
