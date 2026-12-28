// Pipeline layer (l6_pipeline) for the AV2 Vulkan encoder.
#include "av2vk/block_encode.h"
#include "av2vk/cfl_alpha.h"

#include <cstdint>
#include <vector>

namespace av2vk {

namespace {

bool ComputeCflLumaQ3(const std::vector<uint16_t> &luma_crop, int luma_bs,
                        int filter_type, std::vector<uint16_t> *q3) {
  if (q3 == nullptr || luma_crop.size() < static_cast<size_t>(luma_bs) * luma_bs) {
    return false;
  }
  if (filter_type < 0 || filter_type > 2) return false;
  const int bs = luma_bs / 2;
  q3->assign(static_cast<size_t>(bs) * 128u, 0);
  const int S = luma_bs;
  for (int r = 0; r < bs; ++r) {
    for (int c = 0; c < bs; ++c) {
      const int i = 2 * c;
      const int j = 2 * r;
      int v = 0;
      if (filter_type == 0) {
        v = (static_cast<int>(luma_crop[static_cast<size_t>(j * S + i)]) +
             static_cast<int>(luma_crop[static_cast<size_t>(j * S + i + 1)]) +
             static_cast<int>(luma_crop[static_cast<size_t>((j + 1) * S + i)]) +
             static_cast<int>(luma_crop[static_cast<size_t>((j + 1) * S + i + 1)]))
            << 1;
      } else if (filter_type == 1) {
        const int left = (i & (-64)) > (i - 1) ? (i & (-64)) : (i - 1);
        v = static_cast<int>(luma_crop[static_cast<size_t>(j * S + left)]) +
            2 * static_cast<int>(luma_crop[static_cast<size_t>(j * S + i)]) +
            static_cast<int>(luma_crop[static_cast<size_t>(j * S + i + 1)]) +
            static_cast<int>(luma_crop[static_cast<size_t>((j + 1) * S + left)]) +
            2 * static_cast<int>(luma_crop[static_cast<size_t>((j + 1) * S + i)]) +
            static_cast<int>(luma_crop[static_cast<size_t>((j + 1) * S + i + 1)]);
      } else {
        const int left = (i & (-64)) > (i - 1) ? (i & (-64)) : (i - 1);
        const int top = ((j & 63) == 0) ? i : (i - S);
        const int bot = i + S;
        v = static_cast<int>(luma_crop[static_cast<size_t>(j * S + left)]) +
            4 * static_cast<int>(luma_crop[static_cast<size_t>(j * S + i)]) +
            static_cast<int>(luma_crop[static_cast<size_t>(j * S + i + 1)]) +
            static_cast<int>(luma_crop[static_cast<size_t>(j * S + top)]) +
            static_cast<int>(luma_crop[static_cast<size_t>(j * S + bot)]);
      }
      (*q3)[static_cast<size_t>(r) * 128u + static_cast<size_t>(c)] =
          static_cast<uint16_t>(v);
    }
  }
  return true;
}

bool EncodeIntraBlockFromPrediction(
    VulkanCompute *compute, const std::vector<uint16_t> &src,
    const std::vector<uint16_t> &pred, int size,
    const IntraBlock4x4Params &params, std::vector<uint16_t> *recon,
    std::vector<int32_t> *qcoeff_out, uint16_t *eob_out) {
  if (compute == nullptr || recon == nullptr || qcoeff_out == nullptr ||
      eob_out == nullptr) {
    return false;
  }
  if (size != 4 && size != 8 && size != 16 && size != 32 && size != 64) {
    return false;
  }
  if (params.lossless) return false;
  if (params.transform_type != IntraTransformType::kDctDct) return false;
  const int area = size * size;
  if (src.size() < static_cast<size_t>(area) ||
      pred.size() < static_cast<size_t>(area)) {
    return false;
  }
  const int ncoeff = (size == 64) ? 1024 : area;
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;

  std::vector<int16_t> residual(static_cast<size_t>(area));
  for (int i = 0; i < area; ++i) {
    const int v = static_cast<int>(src[static_cast<size_t>(i)]) -
                   static_cast<int>(pred[static_cast<size_t>(i)]);
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(v);
  }

  std::vector<int32_t> coeff;
  bool ok = false;
  if (size == 4) {
    ok = compute->Fdct4x4(residual, 4, &coeff);
  } else if (size == 8) {
    ok = compute->HighbdFdct8x8(residual, 8, &coeff);
  } else if (size == 16) {
    ok = compute->HighbdFdct16x16(residual, 16, &coeff);
  } else if (size == 32) {
    ok = compute->HighbdFdct32x32(residual, 32, &coeff);
  } else {
    ok = compute->HighbdFdct64x64(residual, 64, &coeff);
  }
  if (!ok) return false;

  std::vector<int32_t> qcoeff;
  std::vector<int32_t> dqcoeff;
  if (!compute->HighbdQuantizeB(
          coeff, params.scan, ncoeff, params.zbin, params.rnd, params.quant,
          params.quant_shift, params.dequant, params.log_scale, &qcoeff,
          &dqcoeff, eob_out, params.adaptive_quant)) {
    return false;
  }

  recon->assign(pred.begin(), pred.begin() + area);
  if (size == 4) {
    ok = compute->HighbdIdct4x4Add(dqcoeff, params.bit_depth, 4, recon);
  } else if (size == 8) {
    ok = compute->HighbdIdct8x8Add(dqcoeff, params.bit_depth, 8, recon);
  } else if (size == 16) {
    ok = compute->HighbdIdct16x16Add(dqcoeff, params.bit_depth, 16, recon);
  } else if (size == 32) {
    ok = compute->HighbdIdct32x32Add(dqcoeff, params.bit_depth, 32, recon);
  } else {
    ok = compute->HighbdIdct64x64Add(dqcoeff, params.bit_depth, 64, recon);
  }
  if (!ok) return false;
  *qcoeff_out = qcoeff;
  return true;
}

bool EncodeIntraChromaPlane(
    VulkanCompute *compute, const std::vector<uint16_t> &src,
    int plane_width, int plane_height, int block_size,
    const IntraBlock4x4Params &params, const std::vector<uint16_t> &luma_recon,
    int luma_width, bool use_cfl, bool auto_alpha, int alpha_q3,
    int filter_type,
    IntraFrameMultiBlockResult *result) {
  if (compute == nullptr || result == nullptr) return false;
  if (plane_width <= 0 || plane_height <= 0 ||
      plane_width % block_size != 0 || plane_height % block_size != 0) {
    return false;
  }
  const int area = block_size * block_size;
  const int ncoeff = (block_size == 64) ? 1024 : area;
  if (src.size() < static_cast<size_t>(plane_width) * plane_height) return false;
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;
  if (use_cfl) {
    if (filter_type < 0 || filter_type > 2) return false;
    if (luma_width < 2 * plane_width) return false;
    if (luma_recon.size() <
        static_cast<size_t>(luma_width) * static_cast<size_t>(2 * plane_height)) {
      return false;
    }
  }

  const int blocks_x = plane_width / block_size;
  const int blocks_y = plane_height / block_size;
  const size_t num_blocks = static_cast<size_t>(blocks_x) * blocks_y;
  result->block_size = block_size;
  result->blocks_x = blocks_x;
  result->blocks_y = blocks_y;
  result->coeffs_per_block = ncoeff;
  result->predictor_modes.clear();
  result->predictor_angles.clear();
  result->recon.assign(static_cast<size_t>(plane_width) * plane_height, 0);
  result->qcoeff.assign(num_blocks * static_cast<size_t>(ncoeff), 0);
  result->eob.assign(num_blocks, 0);

  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const int x0 = bx * block_size;
      const int y0 = by * block_size;
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> block_src(static_cast<size_t>(area));
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          block_src[static_cast<size_t>(y * block_size + x)] =
              src[static_cast<size_t>(y0 + y) * plane_width + x0 + x];
        }
      }
      std::vector<uint16_t> above(static_cast<size_t>(block_size), 0);
      std::vector<uint16_t> left(static_cast<size_t>(block_size), 0);
      if (have_top) {
        for (int x = 0; x < block_size; ++x) {
          above[static_cast<size_t>(x)] =
              result->recon[static_cast<size_t>(y0 - 1) * plane_width + x0 + x];
        }
      }
      if (have_left) {
        for (int y = 0; y < block_size; ++y) {
          left[static_cast<size_t>(y)] =
              result->recon[static_cast<size_t>(y0 + y) * plane_width +
                             (x0 - 1)];
        }
      }
      IntraPredictorMode mode = IntraPredictorMode::kDc;
      if (!have_top && !have_left) {
        mode = IntraPredictorMode::kDc128;
      } else if (!have_top && have_left) {
        mode = IntraPredictorMode::kDcLeft;
      } else if (have_top && !have_left) {
        mode = IntraPredictorMode::kDcTop;
      }
      std::vector<uint16_t> above_ext(static_cast<size_t>(block_size) + 2, 0);
      std::vector<uint16_t> left_ext(static_cast<size_t>(block_size) + 2, 0);
      for (int i = 0; i < block_size; ++i) {
        above_ext[static_cast<size_t>(1 + i)] = above[static_cast<size_t>(i)];
        left_ext[static_cast<size_t>(1 + i)] = left[static_cast<size_t>(i)];
      }
      std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
      if (!compute->HighbdIntraPredictor(mode, above_ext, left_ext, block_size,
                                          block_size, block_size, &pred,
                                          params.bit_depth)) {
        return false;
      }
      if (use_cfl) {
        const int luma_x0 = 2 * x0;
        const int luma_y0 = 2 * y0;
        const int luma_bs = 2 * block_size;
        std::vector<uint16_t> luma_crop(
            static_cast<size_t>(luma_bs) * luma_bs);
        for (int yy = 0; yy < luma_bs; ++yy) {
          for (int xx = 0; xx < luma_bs; ++xx) {
            luma_crop[static_cast<size_t>(yy * luma_bs + xx)] =
                luma_recon[static_cast<size_t>(luma_y0 + yy) * luma_width +
                            luma_x0 + xx];
          }
        }
        int effective_alpha = alpha_q3;
        if (auto_alpha) {
          std::vector<uint16_t> luma_q3;
          if (!ComputeCflLumaQ3(luma_crop, luma_bs, filter_type, &luma_q3)) {
            return false;
          }
          effective_alpha = DeriveCflAlpha(
              luma_q3.data(), block_src.data(), block_size, block_size, 128,
              block_size);
        }
        if (!compute->HighbdCflPredictLuma(
                luma_crop, luma_bs, block_size, block_size, filter_type,
                effective_alpha, params.bit_depth, block_size, &pred)) {
          return false;
        }
      }
      std::vector<uint16_t> block_recon;
      std::vector<int32_t> block_qcoeff;
      uint16_t block_eob = 0;
      if (!EncodeIntraBlockFromPrediction(
              compute, block_src, pred, block_size, params, &block_recon,
              &block_qcoeff, &block_eob)) {
        return false;
      }
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          result->recon[static_cast<size_t>(y0 + y) * plane_width + x0 + x] =
              block_recon[static_cast<size_t>(y * block_size + x)];
        }
      }
      const size_t bi = static_cast<size_t>(by) * blocks_x + bx;
      for (int k = 0; k < ncoeff; ++k) {
        result->qcoeff[bi * static_cast<size_t>(ncoeff) +
                        static_cast<size_t>(k)] =
            block_qcoeff[static_cast<size_t>(k)];
      }
      result->eob[bi] = block_eob;
    }
  }
  return true;
}

}  // namespace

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
  result->predictor_modes.clear();
  result->predictor_angles.clear();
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
  auto valid_dim = [](int v) {
    return v == 4 || v == 8 || v == 16 || v == 32 || v == 64;
  };
  if (!valid_dim(width) || !valid_dim(height)) return false;
  const bool is_square = (width == height);
  if (!is_square) {
    // Rectangular composed blocks support IDTX and DCT_DCT for all
    // width,height in {4,8,16,32}.
    if (width > 32 || height > 32) return false;
    if (params.lossless) return false;
  }
  const int area = width * height;
  const int ncoeff = (is_square && width == 64) ? 1024 : area;
  if (src.size() < static_cast<size_t>(area)) return false;
  const size_t edge_needed =
      static_cast<size_t>(width) + static_cast<size_t>(height) + 3;
  if (above_ext.size() < edge_needed || left_ext.size() < edge_needed) {
    return false;
  }
  if (params.scan.size() < static_cast<size_t>(ncoeff)) return false;
  if (params.lossless && (width != 4 || height != 4)) return false;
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
  if (!is_square) {
    if (params.transform_type == IntraTransformType::kIdtx) {
      ok = compute->HighbdIdtxForward2D(residual, width, width, height,
                                        &result->coeff);
    } else {
      ok = compute->HighbdFdctRect(residual, width, width, height,
                                   &result->coeff);
    }
  } else if (width == 4) {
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
  if (!is_square) {
    if (params.transform_type == IntraTransformType::kIdtx) {
      if (!compute->HighbdIdtxInverseAdd2D(result->dqcoeff, width, height,
                                            params.bit_depth, width,
                                            &result->recon)) {
        return false;
      }
    } else if (!compute->HighbdIdctRectAdd(result->dqcoeff, width, height,
                                           params.bit_depth, width,
                                           &result->recon)) {
      return false;
    }
  } else if (width == 4) {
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
  result->predictor_modes.clear();
  result->predictor_angles.clear();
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
                                IntraYuv420FrameResult *result,
                                const IntraCflParams *cfl) {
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
  const bool use_cfl_u = cfl != nullptr && cfl->use_cfl_u;
  const bool use_cfl_v = cfl != nullptr && cfl->use_cfl_v;
  if (use_cfl_u || use_cfl_v) {
    if (!EncodeIntraChromaPlane(compute, u, cw, ch, block_size, params,
                                 result->y.recon, width, use_cfl_u,
                                 cfl->auto_alpha_u,
                                 cfl->alpha_u_q3, cfl->filter_type,
                                 &result->u)) {
      return false;
    }
    if (!EncodeIntraChromaPlane(compute, v, cw, ch, block_size, params,
                                 result->y.recon, width, use_cfl_v,
                                 cfl->auto_alpha_v,
                                 cfl->alpha_v_q3, cfl->filter_type,
                                 &result->v)) {
      return false;
    }
    return true;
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

bool EncodeIntraFrameMode(VulkanCompute *compute,
                           const std::vector<uint16_t> &src, int width,
                           int height, int block_size,
                           IntraPredictorMode predictor_mode,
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
  if (predictor_mode != IntraPredictorMode::kPaeth &&
      predictor_mode != IntraPredictorMode::kSmooth &&
      predictor_mode != IntraPredictorMode::kSmoothV &&
      predictor_mode != IntraPredictorMode::kSmoothH &&
      predictor_mode != IntraPredictorMode::kVertical &&
      predictor_mode != IntraPredictorMode::kHorizontal) {
    return false;
  }
  if (params.lossless) return false;
  if (params.bit_depth != 8 && params.bit_depth != 10 &&
      params.bit_depth != 12) {
    return false;
  }
  if (params.transform_type == IntraTransformType::kIdtx && block_size == 64) {
    return false;
  }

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
  result->predictor_modes.clear();
  result->predictor_angles.clear();
  result->recon.assign(static_cast<size_t>(width) * height, 0);
  result->qcoeff.assign(num_blocks * static_cast<size_t>(ncoeff), 0);
  result->eob.assign(num_blocks, 0);

  const int base = 128 << (params.bit_depth - 8);
  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      const int x0 = bx * block_size;
      const int y0 = by * block_size;

      std::vector<uint16_t> block_src(static_cast<size_t>(area));
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          block_src[static_cast<size_t>(y * block_size + x)] =
              src[static_cast<size_t>(y0 + y) * width + x0 + x];
        }
      }

      std::vector<uint16_t> above_ext(static_cast<size_t>(block_size) + 2, 0);
      std::vector<uint16_t> left_ext(static_cast<size_t>(block_size) + 2, 0);
      uint16_t tl = static_cast<uint16_t>(base);
      if (have_top && have_left) {
        tl = result->recon[static_cast<size_t>(y0 - 1) * width + (x0 - 1)];
      } else if (have_top) {
        tl = result->recon[static_cast<size_t>(y0 - 1) * width + x0];
      } else if (have_left) {
        tl = result->recon[static_cast<size_t>(y0) * width + (x0 - 1)];
      }
      above_ext[0] = tl;
      left_ext[0] = tl;

      const uint16_t left0 =
          have_left ? result->recon[static_cast<size_t>(y0) * width + (x0 - 1)]
                     : static_cast<uint16_t>(base + 1);
      const uint16_t above0 =
          have_top ? result->recon[static_cast<size_t>(y0 - 1) * width + x0]
                    : static_cast<uint16_t>(base - 1);

      for (int i = 0; i < block_size; ++i) {
        if (have_top) {
          above_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(y0 - 1) * width + x0 + i];
        } else if (have_left) {
          above_ext[static_cast<size_t>(1 + i)] = left0;
        } else {
          above_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base - 1);
        }
        if (have_left) {
          left_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(y0 + i) * width + (x0 - 1)];
        } else if (have_top) {
          left_ext[static_cast<size_t>(1 + i)] = above0;
        } else {
          left_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base + 1);
        }
      }
      if (have_top && (x0 + block_size) < width) {
        above_ext[static_cast<size_t>(block_size + 1)] =
            result->recon[static_cast<size_t>(y0 - 1) * width +
                           x0 + block_size];
      } else {
        above_ext[static_cast<size_t>(block_size + 1)] =
            above_ext[static_cast<size_t>(block_size)];
      }
      left_ext[static_cast<size_t>(block_size + 1)] =
          left_ext[static_cast<size_t>(block_size)];

      std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
      if (!compute->HighbdIntraPredictor(
              predictor_mode, above_ext, left_ext, block_size, block_size,
              block_size, &pred, params.bit_depth)) {
        return false;
      }
      std::vector<uint16_t> block_recon;
      std::vector<int32_t> block_qcoeff;
      uint16_t block_eob = 0;
      if (!EncodeIntraBlockFromPrediction(
              compute, block_src, pred, block_size, params, &block_recon,
              &block_qcoeff, &block_eob)) {
        return false;
      }
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          result->recon[static_cast<size_t>(y0 + y) * width + x0 + x] =
              block_recon[static_cast<size_t>(y * block_size + x)];
        }
      }
      const size_t bi = static_cast<size_t>(by) * blocks_x + bx;
      for (int k = 0; k < ncoeff; ++k) {
        result->qcoeff[bi * static_cast<size_t>(ncoeff) +
                        static_cast<size_t>(k)] =
            block_qcoeff[static_cast<size_t>(k)];
      }
      result->eob[bi] = block_eob;
    }
  }
  return true;
}

bool SelectIntraMode(VulkanCompute *compute,
                       const std::vector<uint16_t> &src,
                       const std::vector<uint16_t> &above_ext,
                       const std::vector<uint16_t> &left_ext, int width,
                       int height, int bit_depth,
                       const std::vector<IntraPredictorMode> &candidates,
                       IntraPredictorMode *best_mode, int64_t *best_sad) {
  if (compute == nullptr || best_mode == nullptr || best_sad == nullptr) {
    return false;
  }
  if (candidates.empty()) return false;
  if (width <= 0 || height <= 0) return false;
  if (src.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  if (above_ext.size() < static_cast<size_t>(width) + 2 ||
      left_ext.size() < static_cast<size_t>(height) + 2) {
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) return false;

  bool have_best = false;
  int64_t best = 0;
  IntraPredictorMode best_val = candidates[0];
  const int area = width * height;
  for (IntraPredictorMode mode : candidates) {
    std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
    if (!compute->HighbdIntraPredictor(mode, above_ext, left_ext, width,
                                        height, width, &pred, bit_depth)) {
      return false;
    }
    int64_t sad = 0;
    for (int k = 0; k < area; ++k) {
      const int d = static_cast<int>(src[static_cast<size_t>(k)]) -
                     static_cast<int>(pred[static_cast<size_t>(k)]);
      sad += (d < 0) ? -d : d;
    }
    if (!have_best || sad < best) {
      have_best = true;
      best = sad;
      best_val = mode;
    }
  }
  *best_mode = best_val;
  *best_sad = best;
  return true;
}

bool SelectDirectionalAngle(VulkanCompute *compute,
                              const std::vector<uint16_t> &src,
                              const std::vector<uint16_t> &above_ext,
                              const std::vector<uint16_t> &left_ext, int width,
                              int height, int bit_depth, bool use_idif,
                              bool disable_edge_filter, int filter_type,
                              const std::vector<int> &angles,
                              int *best_angle, int64_t *best_sad) {
  if (compute == nullptr || best_angle == nullptr || best_sad == nullptr) {
    return false;
  }
  if (angles.empty()) return false;
  if (width <= 0 || height <= 0) return false;
  if (src.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    return false;
  }
  if (above_ext.size() < static_cast<size_t>(width) + static_cast<size_t>(height) + 3 ||
      left_ext.size() < static_cast<size_t>(width) + static_cast<size_t>(height) + 3) {
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) return false;
  bool have_best = false;
  int64_t best = 0;
  int best_val = angles[0];
  const int area = width * height;
  for (int angle : angles) {
    std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
    if (!compute->HighbdDrIntraPredictor(
            angle, use_idif, disable_edge_filter, filter_type, above_ext,
            left_ext, width, height, width, bit_depth, &pred)) {
      return false;
    }
    int64_t sad = 0;
    for (int k = 0; k < area; ++k) {
      const int d = static_cast<int>(src[static_cast<size_t>(k)]) -
                     static_cast<int>(pred[static_cast<size_t>(k)]);
      sad += (d < 0) ? -d : d;
    }
    if (!have_best || sad < best) {
      have_best = true;
      best = sad;
      best_val = angle;
    }
  }
  *best_angle = best_val;
  *best_sad = best;
  return true;
}

bool EncodeIntraFrameSearch(VulkanCompute *compute,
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
  if (params.lossless) return false;
  if (params.bit_depth != 8 && params.bit_depth != 10 &&
      params.bit_depth != 12) {
    return false;
  }
  if (params.transform_type == IntraTransformType::kIdtx && block_size == 64) {
    return false;
  }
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
  result->predictor_modes.clear();
  result->predictor_angles.clear();
  result->recon.assign(static_cast<size_t>(width) * height, 0);
  result->qcoeff.assign(num_blocks * static_cast<size_t>(ncoeff), 0);
  result->eob.assign(num_blocks, 0);
  result->predictor_modes.assign(num_blocks, 0);
  result->predictor_angles.assign(num_blocks, 0);

  const int edge_len = 2 * block_size + 3;
  const int base = 128 << (params.bit_depth - 8);
  for (int by = 0; by < blocks_y; ++by) {
    for (int bx = 0; bx < blocks_x; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      const int x0 = bx * block_size;
      const int y0 = by * block_size;
      std::vector<uint16_t> block_src(static_cast<size_t>(area));
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          block_src[static_cast<size_t>(y * block_size + x)] =
              src[static_cast<size_t>(y0 + y) * width + x0 + x];
        }
      }
      std::vector<uint16_t> above_ext(static_cast<size_t>(edge_len), 0);
      std::vector<uint16_t> left_ext(static_cast<size_t>(edge_len), 0);
      uint16_t tl = static_cast<uint16_t>(base);
      if (have_top && have_left) {
        tl = result->recon[static_cast<size_t>(y0 - 1) * width + (x0 - 1)];
      } else if (have_top) {
        tl = result->recon[static_cast<size_t>(y0 - 1) * width + x0];
      } else if (have_left) {
        tl = result->recon[static_cast<size_t>(y0) * width + (x0 - 1)];
      }
      above_ext[0] = tl;
      left_ext[0] = tl;
      const uint16_t left0 =
          have_left ? result->recon[static_cast<size_t>(y0) * width + (x0 - 1)]
                     : static_cast<uint16_t>(base + 1);
      const uint16_t above0 =
          have_top ? result->recon[static_cast<size_t>(y0 - 1) * width + x0]
                    : static_cast<uint16_t>(base - 1);
      for (int i = 0; i < edge_len - 1; ++i) {
        if (have_top) {
          int col = x0 + i;
          if (col >= width) col = width - 1;
          above_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(y0 - 1) * width + col];
        } else if (have_left) {
          above_ext[static_cast<size_t>(1 + i)] = left0;
        } else {
          above_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base - 1);
        }
        if (have_left) {
          int row = y0 + i;
          if (i >= block_size || row >= height) row = y0 + block_size - 1;
          left_ext[static_cast<size_t>(1 + i)] =
              result->recon[static_cast<size_t>(row) * width + (x0 - 1)];
        } else if (have_top) {
          left_ext[static_cast<size_t>(1 + i)] = above0;
        } else {
          left_ext[static_cast<size_t>(1 + i)] =
              static_cast<uint16_t>(base + 1);
        }
      }

      std::vector<IntraPredictorMode> candidates;
      if (!have_top && !have_left) {
        candidates.push_back(IntraPredictorMode::kDc128);
      } else if (!have_top && have_left) {
        candidates.push_back(IntraPredictorMode::kDcLeft);
      } else if (have_top && !have_left) {
        candidates.push_back(IntraPredictorMode::kDcTop);
      } else {
        candidates.push_back(IntraPredictorMode::kDc);
      }
      if (have_top) candidates.push_back(IntraPredictorMode::kVertical);
      if (have_left) candidates.push_back(IntraPredictorMode::kHorizontal);
      if (have_top && have_left) {
        candidates.push_back(IntraPredictorMode::kPaeth);
        candidates.push_back(IntraPredictorMode::kSmooth);
        candidates.push_back(IntraPredictorMode::kSmoothV);
        candidates.push_back(IntraPredictorMode::kSmoothH);
      }
      IntraPredictorMode chosen = IntraPredictorMode::kDc;
      int64_t sad = 0;
      if (!SelectIntraMode(compute, block_src, above_ext, left_ext,
                            block_size, block_size, params.bit_depth,
                            candidates, &chosen, &sad)) {
        return false;
      }

      std::vector<int> angles;
      if (have_top) {
        angles.push_back(45);
        angles.push_back(67);
      }
      if (have_top && have_left) {
        angles.push_back(113);
        angles.push_back(135);
        angles.push_back(157);
      }
      if (have_left) angles.push_back(203);
      int chosen_angle = 0;
      if (!angles.empty()) {
        int candidate_angle = 0;
        int64_t angle_sad = 0;
        if (!SelectDirectionalAngle(compute, block_src, above_ext, left_ext,
                                      block_size, block_size, params.bit_depth,
                                      true, false, 0, angles, &candidate_angle,
                                      &angle_sad)) {
          return false;
        }
        if (angle_sad < sad) chosen_angle = candidate_angle;
      }

      const size_t bi = static_cast<size_t>(by) * blocks_x + bx;
      result->predictor_modes[bi] = static_cast<int32_t>(chosen);
      result->predictor_angles[bi] = chosen_angle;
      std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
      if (chosen_angle != 0) {
        if (!compute->HighbdDrIntraPredictor(
                chosen_angle, true, false, 0, above_ext, left_ext, block_size,
                block_size, block_size, params.bit_depth, &pred)) {
          return false;
        }
      } else if (!compute->HighbdIntraPredictor(
                     chosen, above_ext, left_ext, block_size, block_size,
                     block_size, &pred, params.bit_depth)) {
        return false;
      }
      std::vector<uint16_t> block_recon;
      std::vector<int32_t> block_qcoeff;
      uint16_t block_eob = 0;
      if (!EncodeIntraBlockFromPrediction(
              compute, block_src, pred, block_size, params, &block_recon,
              &block_qcoeff, &block_eob)) {
        return false;
      }
      for (int y = 0; y < block_size; ++y) {
        for (int x = 0; x < block_size; ++x) {
          result->recon[static_cast<size_t>(y0 + y) * width + x0 + x] =
              block_recon[static_cast<size_t>(y * block_size + x)];
        }
      }
      for (int k = 0; k < ncoeff; ++k) {
        result->qcoeff[bi * static_cast<size_t>(ncoeff) +
                        static_cast<size_t>(k)] =
            block_qcoeff[static_cast<size_t>(k)];
      }
      result->eob[bi] = block_eob;
    }
  }
  return true;
}

}  // namespace av2vk
