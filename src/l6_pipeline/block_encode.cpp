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
  if (above.size() < 4) return false;
  if (left.size() < 4) return false;
  if (params.scan.size() < 16) return false;

  // 1. Intra prediction (project Vulkan shader intra_modes.comp). The
  //    above_ext/left_ext layout has top-left at index 0 and edge samples at
  //    1..4; modes kDc/kDc128/kDcLeft/kDcTop use those samples.
  std::vector<uint16_t> above_ext(6, 0);
  std::vector<uint16_t> left_ext(6, 0);
  for (int i = 0; i < 4; ++i) {
    above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
    left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
  }
  result->prediction.assign(16, 0);
  if (!compute->HighbdIntraPredictor(params.predictor_mode, above_ext,
                                      left_ext, 4, 4, 4, &result->prediction,
                                      params.bit_depth)) {
    return false;
  }

  // 2. Residual: src - prediction (16-bit signed, AVM residual range).
  std::vector<int16_t> residual(16);
  for (int i = 0; i < 16; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  // 3. Forward transform:
  //    lossless -> fwht4x4.comp / AVM av2_highbd_fwht4x4_c
  //    otherwise -> fdct4x4.comp / AVM avm_fdct4x4_c.
  if (params.lossless) {
    if (!compute->HighbdFwht4x4(residual, 4, &result->coeff)) {
      return false;
    }
  } else {
    if (!compute->Fdct4x4(residual, 4, &result->coeff)) {
      return false;
    }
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

bool EncodeIntraFrameDc4x4(VulkanCompute *compute,
                             const std::vector<uint16_t> &src, int width,
                             int height, const IntraBlock4x4Params &params,
                             IntraFrameEncodeResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (width <= 0 || height <= 0 || (width % 4) != 0 || (height % 4) != 0) {
    return false;
  }
  if (src.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  const int blocks_x = width / 4;
  const int blocks_y = height / 4;
  const size_t num_blocks = static_cast<size_t>(blocks_x) * blocks_y;
  result->recon.assign(static_cast<size_t>(width) * height, 0);
  result->qcoeff.assign(num_blocks * 16, 0);
  result->eob.assign(num_blocks, 0);

  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> block_src(16);
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          block_src[static_cast<size_t>(y * 4 + x)] =
              src[static_cast<size_t>(by * 4 + y) * width + bx * 4 + x];
        }
      }
      std::vector<uint16_t> above(4, 0);
      std::vector<uint16_t> left(4, 0);
      if (have_top) {
        const int row = by * 4 - 1;
        for (int x = 0; x < 4; ++x) {
          above[static_cast<size_t>(x)] =
              result->recon[static_cast<size_t>(row) * width + bx * 4 + x];
        }
      }
      if (have_left) {
        const int col = bx * 4 - 1;
        for (int y = 0; y < 4; ++y) {
          left[static_cast<size_t>(y)] =
              result->recon[static_cast<size_t>(by * 4 + y) * width + col];
        }
      }

      IntraBlock4x4Params block_params = params;
      if (!have_top && !have_left) {
        block_params.predictor_mode = IntraPredictorMode::kDc128;
      } else if (!have_top && have_left) {
        block_params.predictor_mode = IntraPredictorMode::kDcLeft;
      } else if (have_top && !have_left) {
        block_params.predictor_mode = IntraPredictorMode::kDcTop;
      } else {
        block_params.predictor_mode = IntraPredictorMode::kDc;
      }

      IntraBlock4x4Result block_result;
      if (!EncodeIntraBlock4x4(compute, block_src, above, left, block_params,
                                &block_result)) {
        return false;
      }
      for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
          result->recon[static_cast<size_t>(by * 4 + y) * width + bx * 4 + x] =
              block_result.recon[static_cast<size_t>(y * 4 + x)];
        }
      }
      const size_t block_index =
          static_cast<size_t>(by) * blocks_x + static_cast<size_t>(bx);
      for (int k = 0; k < 16; ++k) {
        result->qcoeff[block_index * 16 + k] =
            block_result.qcoeff[static_cast<size_t>(k)];
      }
      result->eob[block_index] = block_result.eob;
    }
  }
  return true;
}

bool EncodeIntraBlock8x8(VulkanCompute *compute,
                           const std::vector<uint16_t> &src,
                           const std::vector<uint16_t> &above,
                           const std::vector<uint16_t> &left,
                           const IntraBlock4x4Params &params,
                           IntraBlock8x8Result *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (src.size() < 64) return false;
  if (above.size() < 8) return false;
  if (left.size() < 8) return false;
  if (params.scan.size() < 64) return false;
  if (params.lossless) return false;  // no 8x8 lossless IWHT in the port

  // 1. Intra prediction (square DC or another mode using active edges only).
  std::vector<uint16_t> above_ext(10, 0);
  std::vector<uint16_t> left_ext(10, 0);
  for (int i = 0; i < 8; ++i) {
    above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
    left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
  }
  result->prediction.assign(64, 0);
  if (!compute->HighbdIntraPredictor(params.predictor_mode, above_ext,
                                      left_ext, 8, 8, 8, &result->prediction,
                                      params.bit_depth)) {
    return false;
  }

  // 2. Residual: src - prediction.
  std::vector<int16_t> residual(64);
  for (int i = 0; i < 64; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  // 3. Forward 8x8 DCT.
  if (!compute->HighbdFdct8x8(residual, 8, &result->coeff)) {
    return false;
  }

  // 4. Quantization (64 coefficients).
  if (!compute->HighbdQuantizeB(
          result->coeff, params.scan, 64, params.zbin, params.rnd,
          params.quant, params.quant_shift, params.dequant, params.log_scale,
          &result->qcoeff, &result->dqcoeff, &result->eob,
          params.adaptive_quant)) {
    return false;
  }

  // 5. Inverse 8x8 DCT + add.
  result->recon = result->prediction;
  if (!compute->HighbdIdct8x8Add(result->dqcoeff, params.bit_depth, 8,
                                   &result->recon)) {
    return false;
  }
  return true;
}

bool EncodeIntraBlock16x16(VulkanCompute *compute,
                             const std::vector<uint16_t> &src,
                             const std::vector<uint16_t> &above,
                             const std::vector<uint16_t> &left,
                             const IntraBlock4x4Params &params,
                             IntraBlock16x16Result *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (src.size() < 256) return false;
  if (above.size() < 16) return false;
  if (left.size() < 16) return false;
  if (params.scan.size() < 256) return false;
  if (params.lossless) return false;  // no 16x16 lossless IWHT in the port

  std::vector<uint16_t> above_ext(18, 0);
  std::vector<uint16_t> left_ext(18, 0);
  for (int i = 0; i < 16; ++i) {
    above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
    left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
  }
  result->prediction.assign(256, 0);
  if (!compute->HighbdIntraPredictor(params.predictor_mode, above_ext,
                                      left_ext, 16, 16, 16,
                                      &result->prediction, params.bit_depth)) {
    return false;
  }

  std::vector<int16_t> residual(256);
  for (int i = 0; i < 256; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  if (!compute->HighbdFdct16x16(residual, 16, &result->coeff)) {
    return false;
  }

  if (!compute->HighbdQuantizeB(
          result->coeff, params.scan, 256, params.zbin, params.rnd,
          params.quant, params.quant_shift, params.dequant, params.log_scale,
          &result->qcoeff, &result->dqcoeff, &result->eob,
          params.adaptive_quant)) {
    return false;
  }

  result->recon = result->prediction;
  if (!compute->HighbdIdct16x16Add(result->dqcoeff, params.bit_depth, 16,
                                    &result->recon)) {
    return false;
  }
  return true;
}

bool EncodeIntraBlock32x32(VulkanCompute *compute,
                             const std::vector<uint16_t> &src,
                             const std::vector<uint16_t> &above,
                             const std::vector<uint16_t> &left,
                             const IntraBlock4x4Params &params,
                             IntraBlock32x32Result *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (src.size() < 1024) return false;
  if (above.size() < 32) return false;
  if (left.size() < 32) return false;
  if (params.scan.size() < 1024) return false;
  if (params.lossless) return false;  // no 32x32 lossless IWHT in the port

  std::vector<uint16_t> above_ext(34, 0);
  std::vector<uint16_t> left_ext(34, 0);
  for (int i = 0; i < 32; ++i) {
    above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
    left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
  }
  result->prediction.assign(1024, 0);
  if (!compute->HighbdIntraPredictor(params.predictor_mode, above_ext,
                                      left_ext, 32, 32, 32,
                                      &result->prediction, params.bit_depth)) {
    return false;
  }

  std::vector<int16_t> residual(1024);
  for (int i = 0; i < 1024; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  if (!compute->HighbdFdct32x32(residual, 32, &result->coeff)) {
    return false;
  }

  if (!compute->HighbdQuantizeB(
          result->coeff, params.scan, 1024, params.zbin, params.rnd,
          params.quant, params.quant_shift, params.dequant, params.log_scale,
          &result->qcoeff, &result->dqcoeff, &result->eob,
          params.adaptive_quant)) {
    return false;
  }

  result->recon = result->prediction;
  if (!compute->HighbdIdct32x32Add(result->dqcoeff, params.bit_depth, 32,
                                     &result->recon)) {
    return false;
  }
  return true;
}

}  // namespace av2vk
