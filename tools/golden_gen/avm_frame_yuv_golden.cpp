// Golden generator for the 4:2:0 Y/U/V frame-level intra encode core.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d. Each plane is encoded in raster
// order with the DC family selected by availability (avm_dsp/intrapred.c;
// mapping av2/common/reconintra.c:340-343):
//   !top && !left -> dc_128, !top && left -> dc_left, top && !left -> dc_top,
//   top && left -> dc; then residual -> FDCT -> quantize -> inv_txfm add.
// Luma uses the full width x height; U and V use width/2 x height/2. The same
// block_size is used for every plane.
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
void fwd_txfm_c(const int16_t *resi, int32_t *coeff, int diff_stride,
                 TxfmParam *txfm_param);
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
void inv_txfm_c(const int32_t *input, uint16_t *dest, int stride,
                 const TxfmParam *txfm_param);
}

namespace {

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
TX_SIZE TxFor(int n) { return n == 8 ? TX_8X8 : TX_16X16; }

struct PlaneData {
  std::vector<uint16_t> src;
  std::vector<uint16_t> recon;
  std::vector<int32_t> qcoeff;
  std::vector<uint16_t> eob;
};

void RunPlane(int width, int height, int bs, int bit_depth, int log_scale,
               int adaptive, const int32_t zbin[2], const int32_t rnd[2],
               const int32_t quant[2], const int32_t qshift[2],
               const int32_t dequant[2], PlaneData *out) {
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
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> above(static_cast<size_t>(bs), 0);
      std::vector<uint16_t> left(static_cast<size_t>(bs), 0);
      if (have_top) {
        for (int x = 0; x < bs; ++x)
          above[static_cast<size_t>(x)] = out->recon[static_cast<size_t>(by * bs - 1) * width + bx * bs + x];
      }
      if (have_left) {
        for (int y = 0; y < bs; ++y)
          left[static_cast<size_t>(y)] = out->recon[static_cast<size_t>(by * bs + y) * width + bx * bs - 1];
      }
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
      std::vector<int16_t> residual(static_cast<size_t>(area), 0);
      for (int y = 0; y < bs; ++y) {
        for (int x = 0; x < bs; ++x) {
          const int idx = y * bs + x;
          residual[static_cast<size_t>(idx)] = static_cast<int16_t>(
              static_cast<int>(out->src[static_cast<size_t>(by * bs + y) * width + bx * bs + x]) -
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
          out->recon[static_cast<size_t>(by * bs + y) * width + bx * bs + x] = static_cast<uint16_t>(v);
        }
      }
      const size_t bi = static_cast<size_t>(by) * bw + bx;
      for (int k = 0; k < ncoeff; ++k) out->qcoeff[bi * ncoeff + k] = qcoeff[static_cast<size_t>(k)];
      out->eob[bi] = eob;
    }
  }
}

struct YuvCase {
  std::string name;
  int width = 32;
  int height = 32;
  int block_size = 8;
  int bit_depth = 8;
  int log_scale = 0;
  int adaptive = 0;
  int32_t zbin[2] = {16, 8};
  int32_t rnd[2] = {8, 4};
  int32_t quant[2] = {16384, 16384};
  int32_t qshift[2] = {16384, 16384};
  int32_t dequant[2] = {32, 32};
  PlaneData y, u, v;
};

void MakeSrc(int width, int height, int maxval, int sx, int sy, int add,
              std::vector<uint16_t> *dst) {
  dst->resize(static_cast<size_t>(width) * height);
  for (int yy = 0; yy < height; ++yy) {
    for (int xx = 0; xx < width; ++xx) {
      (*dst)[static_cast<size_t>(yy) * width + xx] = static_cast<uint16_t>(
          (xx * sx + yy * sy + add + ((xx * yy) >> 2)) & maxval);
    }
  }
}

std::vector<YuvCase> BuildCases() {
  struct Cfg { const char *name; int w, h, bs, bd, adaptive; };
  const Cfg cfgs[] = {
      {"yuv32x32_bd8_bs8_nonadaptive", 32, 32, 8, 8, 0},
      {"yuv64x64_bd10_bs16_adaptive", 64, 64, 16, 10, 1},
  };
  std::vector<YuvCase> cases;
  for (const Cfg &cfg : cfgs) {
    YuvCase c;
    c.name = cfg.name;
    c.width = cfg.w;
    c.height = cfg.h;
    c.block_size = cfg.bs;
    c.bit_depth = cfg.bd;
    c.adaptive = cfg.adaptive;
    const int maxval = (1 << cfg.bd) - 1;
    MakeSrc(cfg.w, cfg.h, maxval, 5, 9, 0, &c.y.src);
    MakeSrc(cfg.w / 2, cfg.h / 2, maxval, 13, 7, 40, &c.u.src);
    MakeSrc(cfg.w / 2, cfg.h / 2, maxval, 3, 17, 80, &c.v.src);
    RunPlane(cfg.w, cfg.h, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, &c.y);
    RunPlane(cfg.w / 2, cfg.h / 2, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, &c.u);
    RunPlane(cfg.w / 2, cfg.h / 2, cfg.bs, cfg.bd, c.log_scale, c.adaptive, c.zbin, c.rnd, c.quant, c.qshift, c.dequant, &c.v);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kYuvCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<YuvCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_frame_yuv_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// 4:2:0 Y/U/V raster intra frame composition with per-plane DC-family prediction.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_FRAME_YUV_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_FRAME_YUV_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmFrameYuvGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int block_size;\n  int bit_depth;\n  int log_scale;\n  int adaptive;\n";
  out << "  int32_t zbin[2];\n  int32_t rnd[2];\n  int32_t quant[2];\n  int32_t quant_shift[2];\n  int32_t dequant[2];\n";
  out << "  const uint16_t *y_src;\n  const uint16_t *y_recon;\n  const int32_t *y_qcoeff;\n  const uint16_t *y_eob;\n";
  out << "  const uint16_t *u_src;\n  const uint16_t *u_recon;\n  const int32_t *u_qcoeff;\n  const uint16_t *u_eob;\n";
  out << "  const uint16_t *v_src;\n  const uint16_t *v_recon;\n  const int32_t *v_qcoeff;\n  const uint16_t *v_eob;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const YuvCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " bs=" << c.block_size
        << " bd=" << c.bit_depth << " adaptive=" << c.adaptive
        << " y_eob[0]=" << c.y.eob[0] << " u_eob[0]=" << c.u.eob[0]
        << " v_eob[0]=" << c.v.eob[0] << " y_recon[last]=" << c.y.recon.back()
        << " u_recon[last]=" << c.u.recon.back() << " v_recon[last]=" << c.v.recon.back() << "\n";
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
  out << "inline constexpr AvmFrameYuvGoldenCase kFrameYuvGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const YuvCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.block_size << ", "
        << c.bit_depth << ", " << c.log_scale << ", " << c.adaptive << ", {" << c.zbin[0] << ", " << c.zbin[1]
        << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {" << c.quant[0] << ", " << c.quant[1]
        << "}, {" << c.qshift[0] << ", " << c.qshift[1] << "}, {" << c.dequant[0] << ", " << c.dequant[1]
        << "}, kYuvCase" << ci << "YSrc, kYuvCase" << ci << "YRecon, kYuvCase" << ci << "YQCoeff, kYuvCase" << ci
        << "YEob, kYuvCase" << ci << "USrc, kYuvCase" << ci << "URecon, kYuvCase" << ci
        << "UQCoeff, kYuvCase" << ci << "UEob, kYuvCase" << ci << "VSrc, kYuvCase" << ci
        << "VRecon, kYuvCase" << ci << "VQCoeff, kYuvCase" << ci << "VEob},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmFrameYuvGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_FRAME_YUV_GOLDEN_H_\n";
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
  const std::vector<YuvCase> cases = BuildCases();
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
    std::printf("WROTE %s bytes=%zu cases=%zu\n", argv[2], generated.size(),
                cases.size());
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
      std::printf("RESULT FAIL: %s differs from AVM-generated golden at byte "
                  "%zu (expected %zu bytes, actual %zu bytes)\n",
                  argv[2], diff, generated.size(), actual.size());
      return 1;
    }
    std::printf("RESULT PASS: %s matches AVM v1.0.0 YUV420 frame composition "
                "output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kFrameYuvGoldenCases[] = {\n");
    if (pos == std::string::npos) {
      std::printf("SELFTEST FAIL: marker not found\n");
      return 1;
    }
    const size_t digit = tampered.find_first_of("0123456789", pos);
    if (digit == std::string::npos) {
      std::printf("SELFTEST FAIL: no digit found\n");
      return 1;
    }
    tampered[digit] = (tampered[digit] == '9') ? '0' : (tampered[digit] + 1);
    if (FirstDifference(generated, tampered) == std::string::npos) {
      std::printf("SELFTEST FAIL: tampered output not detected\n");
      return 1;
    }
    if (FirstDifference(generated, generated) != std::string::npos) {
      std::printf("SELFTEST FAIL: identical output reported as different\n");
      return 1;
    }
    std::printf("SELFTEST PASS: pristine golden accepted; tampered byte "
                "detected at %zu\n", digit);
    return 0;
  }
  std::fprintf(stderr, "usage: avm_frame_yuv_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
