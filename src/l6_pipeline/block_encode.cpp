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
  if (params.lossless && params.transform_type == IntraTransformType::kIdtx) {
    return false;
  }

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
  //    kIdtx    -> idtx.comp / AVM fwd_txfm_idtx_size4_c
  //    otherwise -> fdct4x4.comp / AVM avm_fdct4x4_c.
  if (params.lossless) {
    if (!compute->HighbdFwht4x4(residual, 4, &result->coeff)) {
      return false;
    }
  } else if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxForward(residual, 4, 4, &result->coeff)) {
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
  //    kIdtx    -> idtx.comp / AVM inv_txfm_idtx_size4_c
  //    otherwise -> idct4x4.comp / AVM inv_txfm_c TX_4X4 DCT_DCT.
  result->recon = result->prediction;
  if (params.lossless) {
    if (!compute->HighbdIwht4x4(result->dqcoeff, result->eob, params.bit_depth,
                                 4, &result->recon)) {
      return false;
    }
  } else if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 4, params.bit_depth, 4,
                                       &result->recon)) {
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
  IntraFrameMultiBlockResult multi;
  if (!EncodeIntraFrameDc(compute, src, width, height, 4, params, &multi)) {
    return false;
  }
  result->recon = multi.recon;
  result->qcoeff = multi.qcoeff;
  result->eob = multi.eob;
  return true;
}

bool EncodeIntraFrameDc(VulkanCompute *compute,
                          const std::vector<uint16_t> &src, int width,
                          int height, int block_size,
                          const IntraBlock4x4Params &params,
                          IntraFrameMultiBlockResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (block_size != 4 && block_size != 8 && block_size != 16 &&
      block_size != 32 && block_size != 64) {
    return false;
  }
  if (width <= 0 || height <= 0 || (width % block_size) != 0 ||
      (height % block_size) != 0) {
    return false;
  }
  if (src.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  if (block_size != 4 && params.lossless) return false;
  const int area = block_size * block_size;
  const int ncoeff = (block_size == 64) ? 1024 : area;
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;

  const int blocks_x = width / block_size;
  const int blocks_y = height / block_size;
  const size_t num_blocks = static_cast<size_t>(blocks_x) * blocks_y;
  result->block_size = block_size;
  result->blocks_x = blocks_x;
  result->blocks_y = blocks_y;
  result->coeffs_per_block = ncoeff;
  result->recon.assign(static_cast<size_t>(width) * height, 0);
  result->qcoeff.assign(num_blocks * static_cast<size_t>(ncoeff), 0);
  result->eob.assign(num_blocks, 0);

  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> block_src(static_cast<size_t>(area));
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          block_src[static_cast<size_t>(y * block_size + x)] =
              src[static_cast<size_t>(by * block_size + y) * width +
                  bx * block_size + x];
        }
      }
      std::vector<uint16_t> above(static_cast<size_t>(block_size), 0);
      std::vector<uint16_t> left(static_cast<size_t>(block_size), 0);
      if (have_top) {
        const int row = by * block_size - 1;
        for (int x = 0; x < block_size; ++x) {
          above[static_cast<size_t>(x)] =
              result->recon[static_cast<size_t>(row) * width +
                             bx * block_size + x];
        }
      }
      if (have_left) {
        const int col = bx * block_size - 1;
        for (int y = 0; y < block_size; ++y) {
          left[static_cast<size_t>(y)] =
              result->recon[static_cast<size_t>(by * block_size + y) * width +
                             col];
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

      const size_t block_index =
          static_cast<size_t>(by) * blocks_x + static_cast<size_t>(bx);
      auto commit = [&](const std::vector<uint16_t> &recon_blk,
                         const std::vector<int32_t> &qcoeff_blk,
                         uint16_t eob, int qcount) {
        for (int y = 0; y < block_size; ++y) {
          for (int x = 0; x < block_size; ++x) {
            result->recon[static_cast<size_t>(by * block_size + y) * width +
                           bx * block_size + x] =
                recon_blk[static_cast<size_t>(y * block_size + x)];
          }
        }
        for (int k = 0; k < qcount; ++k) {
          result->qcoeff[block_index * static_cast<size_t>(ncoeff) +
                          static_cast<size_t>(k)] =
              qcoeff_blk[static_cast<size_t>(k)];
        }
        result->eob[block_index] = eob;
      };

      if (block_size == 4) {
        IntraBlock4x4Result block_result;
        if (!EncodeIntraBlock4x4(compute, block_src, above, left,
                                  block_params, &block_result)) {
          return false;
        }
        commit(block_result.recon, block_result.qcoeff, block_result.eob, area);
      } else if (block_size == 8) {
        IntraBlock8x8Result block_result;
        if (!EncodeIntraBlock8x8(compute, block_src, above, left,
                                  block_params, &block_result)) {
          return false;
        }
        commit(block_result.recon, block_result.qcoeff, block_result.eob, area);
      } else if (block_size == 16) {
        IntraBlock16x16Result block_result;
        if (!EncodeIntraBlock16x16(compute, block_src, above, left,
                                    block_params, &block_result)) {
          return false;
        }
        commit(block_result.recon, block_result.qcoeff, block_result.eob, area);
      } else if (block_size == 32) {
        IntraBlock32x32Result block_result;
        if (!EncodeIntraBlock32x32(compute, block_src, above, left,
                                    block_params, &block_result)) {
          return false;
        }
        commit(block_result.recon, block_result.qcoeff, block_result.eob, area);
      } else {
        IntraBlock64x64Result block_result;
        if (!EncodeIntraBlock64x64(compute, block_src, above, left,
                                    block_params, &block_result)) {
          return false;
        }
        commit(block_result.recon, block_result.qcoeff, block_result.eob,
               ncoeff);
      }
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

  // 3. Forward 8x8 transform.
  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxForward(residual, 8, 8, &result->coeff)) {
      return false;
    }
  } else if (!compute->HighbdFdct8x8(residual, 8, &result->coeff)) {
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

  // 5. Inverse 8x8 transform + add.
  result->recon = result->prediction;
  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 8, params.bit_depth, 8,
                                       &result->recon)) {
      return false;
    }
  } else if (!compute->HighbdIdct8x8Add(result->dqcoeff, params.bit_depth, 8,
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

  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxForward(residual, 16, 16, &result->coeff)) {
      return false;
    }
  } else if (!compute->HighbdFdct16x16(residual, 16, &result->coeff)) {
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
  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 16, params.bit_depth,
                                       16, &result->recon)) {
      return false;
    }
  } else if (!compute->HighbdIdct16x16Add(result->dqcoeff, params.bit_depth, 16,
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

  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxForward(residual, 32, 32, &result->coeff)) {
      return false;
    }
  } else if (!compute->HighbdFdct32x32(residual, 32, &result->coeff)) {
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
  if (params.transform_type == IntraTransformType::kIdtx) {
    if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 32, params.bit_depth,
                                       32, &result->recon)) {
      return false;
    }
  } else if (!compute->HighbdIdct32x32Add(result->dqcoeff, params.bit_depth, 32,
                                          &result->recon)) {
    return false;
  }
  return true;
}

bool EncodeIntraBlock64x64(VulkanCompute *compute,
                             const std::vector<uint16_t> &src,
                             const std::vector<uint16_t> &above,
                             const std::vector<uint16_t> &left,
                             const IntraBlock4x4Params &params,
                             IntraBlock64x64Result *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (src.size() < 4096) return false;
  if (above.size() < 64) return false;
  if (left.size() < 64) return false;
  if (params.scan.size() < 1024) return false;
  if (params.lossless) return false;  // no 64x64 lossless IWHT in the port
  if (params.transform_type != IntraTransformType::kDctDct) return false;

  std::vector<uint16_t> above_ext(66, 0);
  std::vector<uint16_t> left_ext(66, 0);
  for (int i = 0; i < 64; ++i) {
    above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
    left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
  }
  result->prediction.assign(4096, 0);
  if (!compute->HighbdIntraPredictor(params.predictor_mode, above_ext,
                                      left_ext, 64, 64, 64,
                                      &result->prediction, params.bit_depth)) {
    return false;
  }

  std::vector<int16_t> residual(4096);
  for (int i = 0; i < 4096; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  if (!compute->HighbdFdct64x64(residual, 64, &result->coeff)) {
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
  if (!compute->HighbdIdct64x64Add(result->dqcoeff, params.bit_depth, 64,
                                     &result->recon)) {
    return false;
  }
  return true;
}

bool EncodeIntraBlockDr(VulkanCompute *compute,
                          const std::vector<uint16_t> &src,
                          const std::vector<uint16_t> &above_ext,
                          const std::vector<uint16_t> &left_ext, int width,
                          int height, int angle, bool use_idif,
                          bool disable_edge_filter, int filter_type,
                          const IntraBlock4x4Params &params,
                          IntraBlockDrResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (width != height ||
      (width != 4 && width != 8 && width != 16 && width != 32 &&
       width != 64)) {
    return false;
  }
  const int area = width * height;
  const int ncoeff = (width == 64) ? 1024 : area;
  if (src.size() < static_cast<size_t>(area)) return false;
  const size_t edge_needed =
      static_cast<size_t>(width) + static_cast<size_t>(height) + 3;
  if (above_ext.size() < edge_needed || left_ext.size() < edge_needed) {
    return false;
  }
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;
  if (params.lossless && width != 4) return false;
  if (params.lossless && params.transform_type == IntraTransformType::kIdtx) {
    return false;
  }

  result->width = width;
  result->height = height;
  result->prediction.assign(static_cast<size_t>(area), 0);
  if (!compute->HighbdDrIntraPredictor(
          angle, use_idif, disable_edge_filter, filter_type, above_ext,
          left_ext, width, height, width, params.bit_depth,
          &result->prediction)) {
    return false;
  }

  std::vector<int16_t> residual(static_cast<size_t>(area));
  for (int i = 0; i < area; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(result->prediction[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  if (params.transform_type == IntraTransformType::kIdtx && width == 64) {
    return false;
  }
  bool ok = false;
  if (width == 4) {
    if (params.lossless) {
      ok = compute->HighbdFwht4x4(residual, 4, &result->coeff);
    } else if (params.transform_type == IntraTransformType::kIdtx) {
      ok = compute->HighbdIdtxForward(residual, 4, 4, &result->coeff);
    } else {
      ok = compute->Fdct4x4(residual, 4, &result->coeff);
    }
  } else if (width == 8) {
    ok = (params.transform_type == IntraTransformType::kIdtx)
             ? compute->HighbdIdtxForward(residual, 8, 8, &result->coeff)
             : compute->HighbdFdct8x8(residual, 8, &result->coeff);
  } else if (width == 16) {
    ok = (params.transform_type == IntraTransformType::kIdtx)
             ? compute->HighbdIdtxForward(residual, 16, 16, &result->coeff)
             : compute->HighbdFdct16x16(residual, 16, &result->coeff);
  } else if (width == 32) {
    ok = (params.transform_type == IntraTransformType::kIdtx)
             ? compute->HighbdIdtxForward(residual, 32, 32, &result->coeff)
             : compute->HighbdFdct32x32(residual, 32, &result->coeff);
  } else {
    ok = compute->HighbdFdct64x64(residual, 64, &result->coeff);
  }
  if (!ok) return false;

  if (!compute->HighbdQuantizeB(
          result->coeff, params.scan, ncoeff, params.zbin, params.rnd,
          params.quant, params.quant_shift, params.dequant, params.log_scale,
          &result->qcoeff, &result->dqcoeff, &result->eob,
          params.adaptive_quant)) {
    return false;
  }

  result->recon = result->prediction;
  if (width == 4) {
    if (params.lossless) {
      if (!compute->HighbdIwht4x4(result->dqcoeff, result->eob,
                                    params.bit_depth, 4, &result->recon)) {
        return false;
      }
    } else if (params.transform_type == IntraTransformType::kIdtx) {
      if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 4, params.bit_depth,
                                         4, &result->recon)) {
        return false;
      }
    } else {
      if (!compute->HighbdIdct4x4Add(result->dqcoeff, params.bit_depth, 4,
                                      &result->recon)) {
        return false;
      }
    }
  } else if (width == 8) {
    if (params.transform_type == IntraTransformType::kIdtx) {
      if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 8, params.bit_depth,
                                         8, &result->recon)) {
        return false;
      }
    } else if (!compute->HighbdIdct8x8Add(result->dqcoeff, params.bit_depth, 8,
                                           &result->recon)) {
      return false;
    }
  } else if (width == 16) {
    if (params.transform_type == IntraTransformType::kIdtx) {
      if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 16, params.bit_depth,
                                         16, &result->recon)) {
        return false;
      }
    } else if (!compute->HighbdIdct16x16Add(result->dqcoeff, params.bit_depth,
                                            16, &result->recon)) {
      return false;
    }
  } else if (width == 32) {
    if (params.transform_type == IntraTransformType::kIdtx) {
      if (!compute->HighbdIdtxInverseAdd(result->dqcoeff, 32, params.bit_depth,
                                         32, &result->recon)) {
        return false;
      }
    } else if (!compute->HighbdIdct32x32Add(result->dqcoeff, params.bit_depth,
                                            32, &result->recon)) {
      return false;
    }
  } else {
    if (!compute->HighbdIdct64x64Add(result->dqcoeff, params.bit_depth, 64,
                                      &result->recon)) {
      return false;
    }
  }
  return true;
}

bool EncodeIntraFrameDr(VulkanCompute *compute,
                          const std::vector<uint16_t> &src, int width,
                          int height, int block_size, int angle,
                          bool use_idif, bool disable_edge_filter,
                          int filter_type, const IntraBlock4x4Params &params,
                          IntraFrameMultiBlockResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (block_size != 4 && block_size != 8 && block_size != 16 &&
      block_size != 32 && block_size != 64) {
    return false;
  }
  if (width <= 0 || height <= 0 || (width % block_size) != 0 ||
      (height % block_size) != 0) {
    return false;
  }
  if (src.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  if (params.lossless && block_size != 4) return false;
  if (params.lossless && params.transform_type == IntraTransformType::kIdtx) {
    return false;
  }
  if (params.transform_type == IntraTransformType::kIdtx && block_size == 64) {
    return false;
  }
  if (filter_type != 0 && filter_type != 1) return false;

  const int area = block_size * block_size;
  const int ncoeff = (block_size == 64) ? 1024 : area;
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;

  const int blocks_x = width / block_size;
  const int blocks_y = height / block_size;
  const size_t num_blocks = static_cast<size_t>(blocks_x) * blocks_y;
  result->block_size = block_size;
  result->blocks_x = blocks_x;
  result->blocks_y = blocks_y;
  result->coeffs_per_block = ncoeff;
  result->recon.assign(static_cast<size_t>(width) * height, 0);
  result->qcoeff.assign(num_blocks * static_cast<size_t>(ncoeff), 0);
  result->eob.assign(num_blocks, 0);

  const int edge_len = 2 * block_size + 3;
  const int base = 128 << (params.bit_depth - 8);
  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> above_ext(static_cast<size_t>(edge_len), 0);
      std::vector<uint16_t> left_ext(static_cast<size_t>(edge_len), 0);
      const int block_x0 = bx * block_size;
      const int block_y0 = by * block_size;
      uint16_t tl = static_cast<uint16_t>(base);
      if (have_top && have_left) {
        tl = result->recon[static_cast<size_t>(block_y0 - 1) * width +
                            (block_x0 - 1)];
      } else if (have_top) {
        tl = result->recon[static_cast<size_t>(block_y0 - 1) * width + block_x0];
      } else if (have_left) {
        tl = result->recon[static_cast<size_t>(block_y0) * width +
                            (block_x0 - 1)];
      }
      above_ext[0] = tl;
      left_ext[0] = tl;
      const uint16_t above0 =
          have_top ? result->recon[static_cast<size_t>(block_y0 - 1) * width +
                                    block_x0]
                    : tl;
      const uint16_t left0 =
          have_left ? result->recon[static_cast<size_t>(block_y0) * width +
                                     (block_x0 - 1)]
                     : tl;
      for (int i = 0; i < edge_len - 1; ++i) {
        if (have_top) {
          int col = block_x0 + i;
          if (col >= width) col = width - 1;
          above_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(block_y0 - 1) * width + col];
        } else if (have_left) {
          above_ext[static_cast<size_t>(1 + i)] = left0;
        } else {
          above_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base - 1);
        }
        if (have_left) {
          int row = block_y0 + i;
          if (i >= block_size || row >= height) {
            row = block_y0 + block_size - 1;
          }
          left_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(row) * width + (block_x0 - 1)];
        } else if (have_top) {
          left_ext[static_cast<size_t>(1 + i)] = above0;
        } else {
          left_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base + 1);
        }
      }

      std::vector<uint16_t> block_src(static_cast<size_t>(area));
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          block_src[static_cast<size_t>(y * block_size + x)] =
              src[static_cast<size_t>(block_y0 + y) * width + block_x0 + x];
        }
      }
      IntraBlockDrResult block_result;
      if (!EncodeIntraBlockDr(
              compute, block_src, above_ext, left_ext, block_size,
              block_size, angle, use_idif, disable_edge_filter, filter_type,
              params, &block_result)) {
        return false;
      }
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          result->recon[static_cast<size_t>(block_y0 + y) * width +
                         block_x0 + x] =
              block_result.recon[static_cast<size_t>(y * block_size + x)];
        }
      }
      const size_t block_index =
          static_cast<size_t>(by) * blocks_x + static_cast<size_t>(bx);
      for (int k = 0; k < ncoeff; ++k) {
        result->qcoeff[block_index * static_cast<size_t>(ncoeff) +
                        static_cast<size_t>(k)] =
            block_result.qcoeff[static_cast<size_t>(k)];
      }
      result->eob[block_index] = block_result.eob;
    }
  }
  return true;
}

bool EncodeIntraFrameDcYuv420(VulkanCompute *compute,
                                const std::vector<uint16_t> &y,
                                const std::vector<uint16_t> &u,
                                const std::vector<uint16_t> &v, int width,
                                int height, int block_size,
                                const IntraBlock4x4Params &params,
                                IntraYuv420FrameResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (width <= 0 || height <= 0 || (width % 2) != 0 || (height % 2) != 0) {
    return false;
  }
  if (width % block_size != 0 || height % block_size != 0) return false;
  const int cw = width / 2;
  const int ch = height / 2;
  if (cw < block_size || ch < block_size || cw % block_size != 0 ||
      ch % block_size != 0) {
    return false;
  }
  if (y.size() < static_cast<size_t>(width) * height ||
      u.size() < static_cast<size_t>(cw) * ch ||
      v.size() < static_cast<size_t>(cw) * ch) {
    return false;
  }
  if (!EncodeIntraFrameDc(compute, y, width, height, block_size, params,
                           &result->y)) {
    return false;
  }
  if (!EncodeIntraFrameDc(compute, u, cw, ch, block_size, params,
                           &result->u)) {
    return false;
  }
  if (!EncodeIntraFrameDc(compute, v, cw, ch, block_size, params,
                           &result->v)) {
    return false;
  }
  return true;
}

}  // namespace av2vk
