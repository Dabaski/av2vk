// Transform layer (l3_transforms): AV2 quantizer parameter derivation.
//
// Ported from AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance
// for Open Media):
//   av2/common/quant_common.c
//     ac_qlookup_QTX[25], qlookup, get_q, av2_dc_quant_QTX, av2_ac_quant_QTX
//   av2/encoder/av2_quantize.c
//     invert_quant (:269), get_qzbin_factor (:283), av2_build_quantizer (:300)
//   av2/common/avm_dsp/avm_dsp_common.h QUANT_TABLE_BITS = 3
#include "av2vk/quant_tables.h"

#include <algorithm>
#include <cstdint>

namespace av2vk {
namespace {

// av2/common/quant_common.c:26 ac_qlookup_QTX[25]
const uint16_t kAcQlookupQtx[25] = {
    64, 40, 41, 43, 44, 45, 47, 48, 49, 51, 52, 54, 55,
    57, 59, 60, 62, 64, 66, 68, 70, 72, 74, 76, 78};

constexpr int kQuantTableBits = 3;
constexpr int kMaxQ8Bits = 255;
constexpr int kMaxQ10Bits = 303;
constexpr int kMaxQ12Bits = 351;

int32_t Qlookup(int q_clamped) {
  if (q_clamped < 25) {
    return kAcQlookupQtx[q_clamped];
  }
  return static_cast<int32_t>(kAcQlookupQtx[((q_clamped - 1) % 24) + 1])
         << ((q_clamped - 1) / 24);
}

int32_t GetQ(int qindex, int delta, int bit_depth) {
  if (qindex == 0 && delta <= 0) {
    return kAcQlookupQtx[0];
  }
  const int maxq = bit_depth == 8    ? kMaxQ8Bits
                    : bit_depth == 10 ? kMaxQ10Bits
                                       : kMaxQ12Bits;
  const int q_clamped = std::min(std::max(qindex + delta, 1), maxq);
  return Qlookup(q_clamped);
}

// av2/encoder/av2_quantize.c:269 invert_quant
void InvertQuant(int32_t *quant, int32_t *shift, int d) {
  uint32_t t = static_cast<uint32_t>(d);
  int l = 0;
  for (; t > 1; l++) t >>= 1;
  const int lcap = std::min(l, 15);
  const int m = static_cast<int>(
      1 + (1u << (16 + lcap)) / static_cast<uint32_t>(d >> (l - lcap)));
  *quant = static_cast<int32_t>(m - (1 << 16));
  *shift = 1 << (16 - l + kQuantTableBits);
}

// av2/encoder/av2_quantize.c:283 get_qzbin_factor
int GetQzbinFactor(int q, int base_y_dc_delta_q, int bit_depth) {
  const int quant = DcQuantQtx(q, 0, base_y_dc_delta_q, bit_depth);
  switch (bit_depth) {
    case 8:
      return q == 0 ? 64 : (quant < (148 << kQuantTableBits) ? 84 : 80);
    case 10:
      return q == 0 ? 64 : (quant < (592 << kQuantTableBits) ? 84 : 80);
    case 12:
      return q == 0 ? 64 : (quant < (2368 << kQuantTableBits) ? 84 : 80);
    default:
      return -1;
  }
}

}  // namespace

int MaxQForBitDepth(int bit_depth) {
  if (bit_depth == 8) return kMaxQ8Bits;
  if (bit_depth == 10) return kMaxQ10Bits;
  if (bit_depth == 12) return kMaxQ12Bits;
  return -1;
}

int32_t DcQuantQtx(int qindex, int delta, int base_dc_delta_q, int bit_depth) {
  return GetQ(qindex, delta + base_dc_delta_q, bit_depth);
}

int32_t AcQuantQtx(int qindex, int delta, int base_ac_delta_q, int bit_depth) {
  return GetQ(qindex, delta + base_ac_delta_q, bit_depth);
}

bool BuildQuantizerParams(int qindex, const QuantizerConfig &cfg,
                           PlaneQuantParams *y, PlaneQuantParams *u,
                           PlaneQuantParams *v) {
  if (y == nullptr || u == nullptr || v == nullptr) return false;
  const int maxq = MaxQForBitDepth(cfg.bit_depth);
  if (maxq < 0) return false;
  if (qindex < 0 || qindex > maxq) return false;

  const int q = qindex;
  const int bd = cfg.bit_depth;
  const int qrounding_factor = q == 0 ? 64 : 48;
  const int qzbin_factor = GetQzbinFactor(q, cfg.base_y_dc_delta_q, bd);

  PlaneQuantParams *planes[3] = {y, u, v};
  for (int plane = 0; plane < 3; ++plane) {
    PlaneQuantParams &p = *planes[plane];
    for (int i = 0; i < 2; ++i) {
      int32_t quant_qtx;
      if (plane == 0) {
        quant_qtx = i == 0
                         ? DcQuantQtx(q, cfg.y_dc_delta_q,
                                       cfg.base_y_dc_delta_q, bd)
                         : AcQuantQtx(q, 0, 0, bd);
      } else if (plane == 1) {
        quant_qtx = i == 0
                         ? DcQuantQtx(q, cfg.u_dc_delta_q,
                                       cfg.base_uv_dc_delta_q, bd)
                         : AcQuantQtx(q, cfg.u_ac_delta_q,
                                       cfg.base_uv_ac_delta_q, bd);
      } else {
        quant_qtx = i == 0
                         ? DcQuantQtx(q, cfg.v_dc_delta_q,
                                       cfg.base_uv_dc_delta_q, bd)
                         : AcQuantQtx(q, cfg.v_ac_delta_q,
                                       cfg.base_uv_ac_delta_q, bd);
      }
      InvertQuant(&p.quant[static_cast<size_t>(i)],
                   &p.quant_shift[static_cast<size_t>(i)], quant_qtx);
      // ROUND_POWER_OF_TWO(qzbin_factor * quant_qtx, 7 + QUANT_TABLE_BITS)
      p.zbin[static_cast<size_t>(i)] =
          (qzbin_factor * quant_qtx + (1 << (7 + kQuantTableBits - 1))) >>
          (7 + kQuantTableBits);
      // (qrounding_factor * quant_qtx) >> (7 + QUANT_TABLE_BITS)
      p.round[static_cast<size_t>(i)] =
          (qrounding_factor * quant_qtx) >> (7 + kQuantTableBits);
      p.dequant[static_cast<size_t>(i)] = quant_qtx;
    }
  }
  return true;
}

}  // namespace av2vk
