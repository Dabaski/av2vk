// Golden generator for the 4:2:0 Y/U/V frame encoder with automatic per-block CFL alpha.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d. Luma is encoded with the DC-family
// raster loop. Each chroma block first gets the DC-family prediction by
// availability, then (when CFL is enabled for that plane) AVM's public
// 4:2:0 luma subsampling (filter 0/1/2) produces q3; cfl_derive_block_implicit_scaling_factor
// derives alpha per block from that q3 and the source chroma block, then average
// subtraction and av2_cfl_predict_hbd_c are applied. Residual -> FDCT -> quantize -> inverse add as
// in the DC frame path.
#define cfl_derive_block_implicit_scaling_factor avm_header_unused_cfl_derive
#include "av2/common/cfl.h"
#undef cfl_derive_block_implicit_scaling_factor
#include "config/av2_rtcd.h"
#include "avm_dsp/txfm_common.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
void avm_highbd_dc_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_fdct8x8_c(const int16_t *input, int32_t *output, int stride);
void avm_highbd_quantize_b_c(
    const int32_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan, const int log_scale);
void avm_highbd_quantize_b_adaptive_c(
    const int32_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan);
void av2_cfl_predict_hbd_c(const int16_t *ac_buf_q3, uint16_t *dst,
                            int dst_stride, int alpha_q3, int bit_depth,
                            int width, int height);
void cfl_derive_block_implicit_scaling_factor(
    uint16_t *l, const uint16_t *c, const int width, const int height,
    const int stride, const int chroma_stride, int *alpha);
}

namespace {

constexpr int kCflBufLine = 128;

const int16_t kScan8x8[64] = {
    0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 32, 25, 18, 11, 4, 40, 33, 26, 19, 12, 5, 48, 41, 34,
    27, 20, 13, 6, 56, 49, 42, 35, 28, 21, 14, 7, 57, 50, 43, 36, 29, 22, 15, 58, 51, 44, 37, 30,
    23, 59, 52, 45, 38, 31, 60, 53, 46, 39, 61, 54, 47, 62, 55, 63,
};
const int16_t kScan16x16[256] = {
    0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80, 65, 50, 35, 20, 5, 96, 81, 66,
    51, 36, 21, 6, 112, 97, 82, 67, 52, 37, 22, 7, 128, 113, 98, 83, 68, 53, 38, 23, 8, 144, 129, 114,
    99, 84, 69, 54, 39, 24, 9, 160, 145, 130, 115, 100, 85, 70, 55, 40, 25, 10, 176, 161, 146, 131, 116, 101,
    86, 71, 56, 41, 26, 11, 192, 177, 162, 147, 132, 117, 102, 87, 72, 57, 42, 27, 12, 208, 193, 178, 163, 148,
    133, 118, 103, 88, 73, 58, 43, 28, 13, 224, 209, 194, 179, 164, 149, 134, 119, 104, 89, 74, 59, 44, 29, 14,
    240, 225, 210, 195, 180, 165, 150, 135, 120, 105, 90, 75, 60, 45, 30, 15, 241, 226, 211, 196, 181, 166, 151, 136,
    121, 106, 91, 76, 61, 46, 31, 242, 227, 212, 197, 182, 167, 152, 137, 122, 107, 92, 77, 62, 47, 243, 228, 213,
    198, 183, 168, 153, 138, 123, 108, 93, 78, 63, 244, 229, 214, 199, 184, 169, 154, 139, 124, 109, 94, 79, 245, 230,
    215, 200, 185, 170, 155, 140, 125, 110, 95, 246, 231, 216, 201, 186, 171, 156, 141, 126, 111, 247, 232, 217, 202, 187,
    172, 157, 142, 127, 248, 233, 218, 203, 188, 173, 158, 143, 249, 234, 219, 204, 189, 174, 159, 250, 235, 220, 205, 190,
    175, 251, 236, 221, 206, 191, 252, 237, 222, 207, 253, 238, 223, 254, 239, 255,
};

const int16_t *ScanFor(int n) { return n == 8 ? kScan8x8 : kScan16x16; }
TX_SIZE TxFor(int n) { if (n == 8) return TX_8X8; if (n == 16) return TX_16X16; if (n == 32) return TX_32X32; return TX_64X64; }

struct PlaneData {
  std::vector<uint16_t> src;
  std::vector<uint16_t> recon;
  std::vector<int32_t> qcoeff;
  std::vector<uint16_t> eob;
};

void RunPlane(int width, int height, int bs, int bit_depth, int log_scale,
               int adaptive, const int32_t zbin[2], const int32_t rnd[2],
               const int32_t quant[2], const int32_t qshift[2],
               const int32_t dequant[2], const std::vector<uint16_t> *luma_recon,
               int luma_width, bool use_cfl, bool auto_alpha, int alpha_q3,
               int filter_type, PlaneData *out) {
  const int bw = width / bs;
  const int bh = height / bs;
  const int area = bs * bs;
  const int ncoeff = area;
  out->recon.assign(static_cast<size_t>(width) * height, 0);
  out->qcoeff.assign(static_cast<size_t>(bw) * bh * ncoeff, 0);
  out->eob.assign(static_cast<size_t>(bw) * bh, 0);
  const int maxval = (1 << bit_depth) - 1;
  const int16_t *scan = ScanFor(bs);
  for (int by = 0; by < bh; ++by) {
    for (int bx = 0; bx < bw; ++bx) {
      const int x0 = bx * bs;
      const int y0 = by * bs;
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> above(static_cast<size_t>(bs), 0);
      std::vector<uint16_t> left(static_cast<size_t>(bs), 0);
      if (have_top) for (int x = 0; x < bs; ++x) above[static_cast<size_t>(x)] = out->recon[static_cast<size_t>(y0 - 1) * width + x0 + x];
      if (have_left) for (int y = 0; y < bs; ++y) left[static_cast<size_t>(y)] = out->recon[static_cast<size_t>(y0 + y) * width + x0 - 1];
      std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
      if (bs == 8) {
        if (!have_top && !have_left) avm_highbd_dc_128_predictor_8x8_c(pred.data(), 8, above.data(), left.data(), bit_depth);
        else if (!have_top && have_left) avm_highbd_dc_left_predictor_8x8_c(pred.data(), 8, above.data(), left.data(), bit_depth);
        else if (have_top && !have_left) avm_highbd_dc_top_predictor_8x8_c(pred.data(), 8, above.data(), left.data(), bit_depth);
        else avm_highbd_dc_predictor_8x8_c(pred.data(), 8, above.data(), left.data(), bit_depth);
      } else {
        if (!have_top && !have_left) avm_highbd_dc_128_predictor_16x16_c(pred.data(), 16, above.data(), left.data(), bit_depth);
        else if (!have_top && have_left) avm_highbd_dc_left_predictor_16x16_c(pred.data(), 16, above.data(), left.data(), bit_depth);
        else if (have_top && !have_left) avm_highbd_dc_top_predictor_16x16_c(pred.data(), 16, above.data(), left.data(), bit_depth);
        else avm_highbd_dc_predictor_16x16_c(pred.data(), 16, above.data(), left.data(), bit_depth);
      }
      if (use_cfl) {
        const int luma_bs = 2 * bs;
        std::vector<uint16_t> luma_crop(static_cast<size_t>(luma_bs) * luma_bs, 0);
        for (int yy = 0; yy < luma_bs; ++yy) {
          for (int xx = 0; xx < luma_bs; ++xx) {
            luma_crop[static_cast<size_t>(yy * luma_bs + xx)] =
                (*luma_recon)[static_cast<size_t>(2 * y0 + yy) * luma_width + 2 * x0 + xx];
          }
        }
        const TX_SIZE tx_chroma = TxFor(bs);
        const TX_SIZE tx_luma = TxFor(luma_bs);
        std::vector<uint16_t> recon_q3(static_cast<size_t>(bs) * kCflBufLine, 0);
        if (filter_type == 0) {
          av2_cfl_get_luma_subsampling_420_hbd_c(tx_luma)(luma_crop.data(), luma_bs, recon_q3.data());
        } else if (filter_type == 1) {
          av2_cfl_get_luma_subsampling_420_hbd_121_c(tx_luma)(luma_crop.data(), luma_bs, recon_q3.data());
        } else {
          av2_cfl_get_luma_subsampling_420_hbd_colocated_c(tx_luma)(luma_crop.data(), luma_bs, recon_q3.data());
        }
        int derived_alpha = alpha_q3;
        if (auto_alpha) {
          cfl_derive_block_implicit_scaling_factor(
              recon_q3.data(),
              out->src.data() + static_cast<size_t>(y0) * width + x0,
              bs, bs, kCflBufLine, width, &derived_alpha);
        }
        std::vector<int16_t> ac_q3(static_cast<size_t>(bs) * kCflBufLine, 0);
        av2_cfl_get_subtract_average_fn_c(tx_chroma)(recon_q3.data(), ac_q3.data());
        av2_cfl_predict_hbd_c(ac_q3.data(), pred.data(), bs, derived_alpha, bit_depth, bs, bs);
      }
      std::vector<int16_t> residual(static_cast<size_t>(area), 0);
      for (int y = 0; y < bs; ++y) {
        for (int x = 0; x < bs; ++x) {
          const int idx = y * bs + x;
          residual[static_cast<size_t>(idx)] = static_cast<int16_t>(
              static_cast<int>(out->src[static_cast<size_t>(y0 + y) * width + x0 + x]) -
              static_cast<int>(pred[static_cast<size_t>(idx)]));
        }
      }
      std::vector<int32_t> coeff(static_cast<size_t>(area), 0);
      if (bs == 8) {
        avm_highbd_fdct8x8_c(residual.data(), coeff.data(), 8);
      } else {
        TxfmParam fp;
        std::memset(&fp, 0, sizeof(fp));
        fp.tx_type = DCT_DCT;
        fp.tx_size = TX_16X16;
        fp.lossless = 0;
        fp.use_ddt = 0;
        fp.eob = area;
        fwd_txfm_c(residual.data(), coeff.data(), 16, &fp);
      }
      std::vector<int32_t> qcoeff(static_cast<size_t>(ncoeff), 0);
      std::vector<int32_t> dqcoeff(static_cast<size_t>(ncoeff), 0);
      uint16_t eob = 0;
      if (adaptive) {
        avm_highbd_quantize_b_adaptive_c(coeff.data(), ncoeff, zbin, rnd, quant, qshift, qcoeff.data(), dqcoeff.data(), dequant, &eob, scan, scan);
      } else {
        avm_highbd_quantize_b_c(coeff.data(), ncoeff, zbin, rnd, quant, qshift, qcoeff.data(), dqcoeff.data(), dequant, &eob, scan, scan, log_scale);
      }
      std::vector<uint16_t> recon_blk = pred;
      TxfmParam ip;
      std::memset(&ip, 0, sizeof(ip));
      ip.tx_type = DCT_DCT;
      ip.tx_size = TxFor(bs);
      ip.lossless = 0;
      ip.bd = bit_depth;
      ip.use_ddt = 0;
      ip.eob = eob;
      inv_txfm_c(dqcoeff.data(), recon_blk.data(), bs, &ip);
      for (int y = 0; y < bs; ++y) {
        for (int x = 0; x < bs; ++x) {
          const int idx = y * bs + x;
          int v = recon_blk[static_cast<size_t>(idx)];
          if (v > maxval) v = maxval;
          out->recon[static_cast<size_t>(y0 + y) * width + x0 + x] = static_cast<uint16_t>(v);
        }
      }
      const size_t bi = static_cast<size_t>(by) * bw + bx;
      for (int k = 0; k < ncoeff; ++k) out->qcoeff[bi * ncoeff + k] = qcoeff[static_cast<size_t>(k)];
      out->eob[bi] = eob;
    }
  }
}

struct YuvCflCase {
  std::string name;
  int width = 32;
  int height = 32;
  int block_size = 8;
  int bit_depth = 8;
  int log_scale = 0;
  int adaptive = 0;
  int use_cfl_u = 1;
  int use_cfl_v = 1;
  int alpha_u_q3 = 3;
  int alpha_v_q3 = -7;
  int filter_type = 0;
  int32_t zbin[2] = {16, 8};
  int32_t rnd[2] = {8, 4};
  int32_t quant[2] = {16384, 16384};
  int32_t qshift[2] = {16384, 16384};
  int32_t dequant[2] = {32, 32};
  PlaneData y, u, v;
};

void MakeSrc(int width, int height, int maxval, int sx, int sy, int add, std::vector<uint16_t> *dst) {
  dst->resize(static_cast<size_t>(width) * height);
  for (int yy = 0; yy < height; ++yy) {
    for (int xx = 0; xx < width; ++xx) {
      (*dst)[static_cast<size_t>(yy) * width + xx] = static_cast<uint16_t>(
          (xx * sx + yy * sy + add + ((xx * yy) >> 2)) & maxval);
    }
  }
}

std::vector<YuvCflCase> BuildCases() {
  struct Cfg { const char *name; int w, h, bs, bd, adaptive, use_u, use_v, au, av, filt; };
  const Cfg cfgs[] = {
      {"yuv32x32_bd8_bs8_cfl_uv", 32, 32, 8, 8, 0, 1, 1, 3, -7, 0},
      {"yuv64x64_bd10_bs16_cfl_u_dc_v", 64, 64, 16, 10, 1, 1, 0, 11, 0, 1},
  };
  std::vector<YuvCflCase> cases;
  for (const Cfg &cfg : cfgs) {
    YuvCflCase c;
    c.name = cfg.name;
    c.width = cfg.w; c.height = cfg.h; c.block_size = cfg.bs;
    c.bit_depth = cfg.bd; c.adaptive = cfg.adaptive;
    c.use_cfl_u = cfg.use_u; c.use_cfl_v = cfg.use_v;
    c.alpha_u_q3 = cfg.au; c.alpha_v_q3 = cfg.av; c.filter_type = cfg.filt;
    const int maxval = (1 << cfg.bd) - 1;
    MakeSrc(cfg.w, cfg.h, maxval, 5, 9, 0, &c.y.src);
    MakeSrc(cfg.w / 2, cfg.h / 2, maxval, 13, 7, 40, &c.u.src);
    MakeSrc(cfg.w / 2, cfg.h / 2, maxval, 3, 17, 80, &c.v.src);
    RunPlane(cfg.w, cfg.h, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, nullptr, 0, false, false, 0, 0, &c.y);
    RunPlane(cfg.w / 2, cfg.h / 2, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, &c.y.recon, cfg.w, cfg.use_u != 0, cfg.use_u != 0, cfg.au, cfg.filt, &c.u);
    RunPlane(cfg.w / 2, cfg.h / 2, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, &c.y.recon, cfg.w, cfg.use_v != 0, cfg.use_v != 0, cfg.av, cfg.filt, &c.v);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci, const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kYuvCflAutoCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<YuvCflCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_frame_yuv_cfl_auto_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// 4:2:0 Y/U/V raster intra composition with per-plane DC family and CFL chroma prediction.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_FRAME_YUV_CFL_AUTO_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_FRAME_YUV_CFL_AUTO_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmFrameYuvCflAutoGoldenCase {\n";
  out << "  const char *name;\n  int width;\n  int height;\n  int block_size;\n  int bit_depth;\n  int log_scale;\n  int adaptive;\n";
  out << "  int use_cfl_u;\n  int use_cfl_v;\n  int alpha_u_q3;\n  int alpha_v_q3;\n  int filter_type;\n";
  out << "  int32_t zbin[2];\n  int32_t rnd[2];\n  int32_t quant[2];\n  int32_t quant_shift[2];\n  int32_t dequant[2];\n";
  out << "  const uint16_t *y_src;\n  const uint16_t *y_recon;\n  const int32_t *y_qcoeff;\n  const uint16_t *y_eob;\n";
  out << "  const uint16_t *u_src;\n  const uint16_t *u_recon;\n  const int32_t *u_qcoeff;\n  const uint16_t *u_eob;\n";
  out << "  const uint16_t *v_src;\n  const uint16_t *v_recon;\n  const int32_t *v_qcoeff;\n  const uint16_t *v_eob;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const YuvCflCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " bs=" << c.block_size
        << " bd=" << c.bit_depth << " cfl_u=" << c.use_cfl_u << " alpha_u=" << c.alpha_u_q3
        << " cfl_v=" << c.use_cfl_v << " alpha_v=" << c.alpha_v_q3 << " filter=" << c.filter_type
        << " y_recon[last]=" << c.y.recon.back() << " u_recon[last]=" << c.u.recon.back()
        << " v_recon[last]=" << c.v.recon.back() << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "YSrc", c.y.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "YRecon", c.y.recon);
    EmitArray<int32_t>(out, "int32_t", ci, "YQCoeff", c.y.qcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "YEob", c.y.eob);
    EmitArray<uint16_t>(out, "uint16_t", ci, "USrc", c.u.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "URecon", c.u.recon);
    EmitArray<int32_t>(out, "int32_t", ci, "UQCoeff", c.u.qcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "UEob", c.u.eob);
    EmitArray<uint16_t>(out, "uint16_t", ci, "VSrc", c.v.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "VRecon", c.v.recon);
    EmitArray<int32_t>(out, "int32_t", ci, "VQCoeff", c.v.qcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "VEob", c.v.eob);
    out << "\n";
  }
  out << "inline constexpr AvmFrameYuvCflAutoGoldenCase kFrameYuvCflAutoGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const YuvCflCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.block_size << ", "
        << c.bit_depth << ", " << c.log_scale << ", " << c.adaptive << ", " << c.use_cfl_u << ", "
        << c.use_cfl_v << ", " << c.alpha_u_q3 << ", " << c.alpha_v_q3 << ", " << c.filter_type << ", {"
        << c.zbin[0] << ", " << c.zbin[1] << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {"
        << c.quant[0] << ", " << c.quant[1] << "}, {" << c.qshift[0] << ", " << c.qshift[1] << "}, {"
        << c.dequant[0] << ", " << c.dequant[1] << "}, kYuvCflAutoCase" << ci << "YSrc, kYuvCflAutoCase"
        << ci << "YRecon, kYuvCflAutoCase" << ci << "YQCoeff, kYuvCflAutoCase" << ci << "YEob, kYuvCflAutoCase"
        << ci << "USrc, kYuvCflAutoCase" << ci << "URecon, kYuvCflAutoCase" << ci << "UQCoeff, kYuvCflAutoCase"
        << ci << "UEob, kYuvCflAutoCase" << ci << "VSrc, kYuvCflAutoCase" << ci << "VRecon, kYuvCflAutoCase"
        << ci << "VQCoeff, kYuvCflAutoCase" << ci << "VEob},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmFrameYuvCflAutoGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_FRAME_YUV_CFL_AUTO_GOLDEN_H_\n";
  return out.str();
}

bool ReadFile(const char *path, std::string *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  *out = std::string(std::istreambuf_iterator<char>(in),
                      std::istreambuf_iterator<char>());
  return true;
}

size_t FirstDifference(const std::string &a, const std::string &b) {
  const size_t n = a.size() < b.size() ? a.size() : b.size();
  for (size_t i = 0; i < n; ++i) {
    if (a[i] != b[i]) return i;
  }
  if (a.size() != b.size()) return n;
  return std::string::npos;
}

}  // namespace

int main(int argc, char **argv) {
  const std::vector<YuvCflCase> cases = BuildCases();
  const std::string generated = GenerateHeader(cases);
  if (argc == 1) {
    std::fwrite(generated.data(), 1, generated.size(), stdout);
    return 0;
  }
  if (argc == 3 && std::strcmp(argv[1], "--write") == 0) {
    std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
    if (!out) {
      std::fprintf(stderr, "cannot open %s for writing\n", argv[2]);
      return 1;
    }
    out.write(generated.data(), static_cast<std::streamsize>(generated.size()));
    if (!out) {
      std::fprintf(stderr, "write failed: %s\n", argv[2]);
      return 1;
    }
    std::printf("WROTE %s bytes=%zu cases=%zu\n", argv[2], generated.size(), cases.size());
    return 0;
  }
  if (argc == 3 && std::strcmp(argv[1], "--verify") == 0) {
    std::string actual;
    if (!ReadFile(argv[2], &actual)) {
      std::printf("RESULT FAIL: cannot read %s\n", argv[2]);
      return 1;
    }
    const size_t diff = FirstDifference(generated, actual);
    if (diff != std::string::npos) {
      std::printf("RESULT FAIL: %s differs from AVM-generated golden at byte %zu (expected %zu bytes, actual %zu bytes)\n", argv[2], diff, generated.size(), actual.size());
      return 1;
    }
    std::printf("RESULT PASS: %s matches AVM v1.0.0 YUV420 CFL frame composition output (%zu bytes, %zu cases)\n", argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kFrameYuvCflAutoGoldenCases[] = {\n");
    if (pos == std::string::npos) { std::printf("SELFTEST FAIL: marker not found\n"); return 1; }
    const size_t digit = tampered.find_first_of("0123456789", pos);
    if (digit == std::string::npos) { std::printf("SELFTEST FAIL: no digit found\n"); return 1; }
    tampered[digit] = (tampered[digit] == '9') ? '0' : (tampered[digit] + 1);
    if (FirstDifference(generated, tampered) == std::string::npos) { std::printf("SELFTEST FAIL: tampered output not detected\n"); return 1; }
    if (FirstDifference(generated, generated) != std::string::npos) { std::printf("SELFTEST FAIL: identical output reported as different\n"); return 1; }
    std::printf("SELFTEST PASS: pristine golden accepted; tampered byte detected at %zu\n", digit);
    return 0;
  }
  std::fprintf(stderr, "usage: avm_frame_yuv_cfl_auto_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
