// Golden generator for the first frame-level intra encoder core (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d. Raster-order 4x4 block loop with
// DC-family prediction selected by availability:
//   !top && !left: avm_highbd_dc_128_predictor_4x4_c   avm_dsp/intrapred.c:382
//   !top &&  left: avm_highbd_dc_left_predictor_4x4_c  avm_dsp/intrapred.c:396
//    top && !left: avm_highbd_dc_top_predictor_4x4_c   avm_dsp/intrapred.c:410
//    top &&  left: avm_highbd_dc_predictor_4x4_c       avm_dsp/intrapred.c:431
//   (availability mapping: av2/common/reconintra.c:340-343)
// then av2_highbd_fwht4x4_c (lossless) or avm_fdct4x4_c (non-lossless),
// avm_highbd_quantize_b_c or avm_highbd_quantize_b_adaptive_c, and IWHT4x4
// (lossless) or inv_txfm_c TX_4X4 DCT_DCT (non-lossless) add.
#include "avm_dsp/txfm_common.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
void avm_highbd_dc_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
                                     const uint16_t *above,
                                     const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
                                         const uint16_t *above,
                                         const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
                                          const uint16_t *above,
                                          const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
                                         const uint16_t *above,
                                         const uint16_t *left, int bd);
void avm_fdct4x4_c(const int16_t *input, int32_t *output, int stride);
void av2_highbd_fwht4x4_c(const int16_t *input, int32_t *output, int stride);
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
void av2_highbd_iwht4x4_16_add_c(const int32_t *input, uint16_t *dest,
                                   int stride, int bd);
void av2_highbd_iwht4x4_1_add_c(const int32_t *in, uint16_t *dest,
                                  int dest_stride, int bd);
void inv_txfm_c(const int32_t *input, uint16_t *dest, int stride,
                 const TxfmParam *txfm_param);
}

namespace {

const int16_t kScan[16] = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};

struct FrameCase {
  std::string name;
  int width = 16;
  int height = 16;
  int bit_depth = 8;
  int log_scale = 0;
  int lossless = 1;
  int adaptive = 0;
  int32_t zbin[2] = {16, 8};
  int32_t rnd[2] = {8, 4};
  int32_t quant[2] = {16384, 16384};
  int32_t quant_shift[2] = {16384, 16384};
  int32_t dequant[2] = {32, 32};
  std::vector<uint16_t> src;
  std::vector<uint16_t> recon;
  std::vector<int32_t> qcoeff;  // num_blocks * 16
  std::vector<uint16_t> eob;    // num_blocks
};

std::vector<FrameCase> BuildCases() {
  std::vector<FrameCase> cases;
  {
    FrameCase c;
    c.name = "frame16x16_bd8_lossless_nonadaptive";
    c.bit_depth = 8;
    c.lossless = 1;
    c.adaptive = 0;
    c.src.resize(static_cast<size_t>(c.width) * c.height);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.src[static_cast<size_t>(y) * c.width + x] =
            static_cast<uint16_t>((x * 7 + y * 13) & 255);
      }
    }
    cases.push_back(c);
  }
  {
    FrameCase c;
    c.name = "frame16x16_bd10_idct_adaptive";
    c.bit_depth = 10;
    c.lossless = 0;
    c.adaptive = 1;
    c.src.resize(static_cast<size_t>(c.width) * c.height);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.src[static_cast<size_t>(y) * c.width + x] =
            static_cast<uint16_t>((x * 31 + y * 17 + 100) & 1023);
      }
    }
    cases.push_back(c);
  }
  for (FrameCase &c : cases) {
    const int bw = c.width / 4;
    const int bh = c.height / 4;
    c.recon.assign(static_cast<size_t>(c.width) * c.height, 0);
    c.qcoeff.assign(static_cast<size_t>(bw) * bh * 16, 0);
    c.eob.assign(static_cast<size_t>(bw) * bh, 0);
    const int maxval = (1 << c.bit_depth) - 1;
    for (int by = 0; by < bh; ++by) {
      for (int bx = 0; bx < bw; ++bx) {
        const bool have_top = by > 0;
        const bool have_left = bx > 0;
        uint16_t above[4] = {0, 0, 0, 0};
        uint16_t left[4] = {0, 0, 0, 0};
        if (have_top) {
          const int row = by * 4 - 1;
          for (int x = 0; x < 4; ++x) {
            above[x] = c.recon[static_cast<size_t>(row) * c.width + bx * 4 + x];
          }
        }
        if (have_left) {
          const int col = bx * 4 - 1;
          for (int y = 0; y < 4; ++y) {
            left[y] = c.recon[static_cast<size_t>(by * 4 + y) * c.width + col];
          }
        }
        uint16_t pred[16];
        if (!have_top && !have_left) {
          avm_highbd_dc_128_predictor_4x4_c(pred, 4, above, left, c.bit_depth);
        } else if (!have_top && have_left) {
          avm_highbd_dc_left_predictor_4x4_c(pred, 4, above, left, c.bit_depth);
        } else if (have_top && !have_left) {
          avm_highbd_dc_top_predictor_4x4_c(pred, 4, above, left, c.bit_depth);
        } else {
          avm_highbd_dc_predictor_4x4_c(pred, 4, above, left, c.bit_depth);
        }

        int16_t residual[16];
        for (int y = 0; y < 4; ++y) {
          for (int x = 0; x < 4; ++x) {
            const int idx = y * 4 + x;
            const uint16_t s =
                c.src[static_cast<size_t>(by * 4 + y) * c.width + bx * 4 + x];
            residual[idx] = static_cast<int16_t>(static_cast<int>(s) -
                                                  static_cast<int>(pred[idx]));
          }
        }
        int32_t coeff[16] = {0};
        if (c.lossless) {
          av2_highbd_fwht4x4_c(residual, coeff, 4);
        } else {
          avm_fdct4x4_c(residual, coeff, 4);
        }
        int32_t qcoeff[16] = {0};
        int32_t dqcoeff[16] = {0};
        uint16_t eob = 0;
        if (c.adaptive) {
          avm_highbd_quantize_b_adaptive_c(
              coeff, 16, c.zbin, c.rnd, c.quant, c.quant_shift, qcoeff, dqcoeff,
              c.dequant, &eob, kScan, kScan);
        } else {
          avm_highbd_quantize_b_c(coeff, 16, c.zbin, c.rnd, c.quant,
                                    c.quant_shift, qcoeff, dqcoeff, c.dequant,
                                    &eob, kScan, kScan, c.log_scale);
        }
        uint16_t recon_blk[16];
        std::memcpy(recon_blk, pred, sizeof(recon_blk));
        if (c.lossless) {
          if (eob > 1) {
            av2_highbd_iwht4x4_16_add_c(dqcoeff, recon_blk, 4, c.bit_depth);
          } else {
            av2_highbd_iwht4x4_1_add_c(dqcoeff, recon_blk, 4, c.bit_depth);
          }
        } else {
          TxfmParam p;
          std::memset(&p, 0, sizeof(p));
          p.tx_type = DCT_DCT;
          p.tx_size = TX_4X4;
          p.lossless = 0;
          p.bd = c.bit_depth;
          p.use_ddt = 0;
          p.eob = eob;
          inv_txfm_c(dqcoeff, recon_blk, 4, &p);
        }
        for (int y = 0; y < 4; ++y) {
          for (int x = 0; x < 4; ++x) {
            int v = recon_blk[y * 4 + x];
            if (v > maxval) v = maxval;
            c.recon[static_cast<size_t>(by * 4 + y) * c.width + bx * 4 + x] =
                static_cast<uint16_t>(v);
          }
        }
        const size_t block_index = static_cast<size_t>(by) * bw + bx;
        std::memcpy(&c.qcoeff[block_index * 16], qcoeff, sizeof(qcoeff));
        c.eob[block_index] = eob;
      }
    }
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kFrameCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<FrameCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_frame_encode_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Raster 4x4 intra frame composition: DC family by availability -> "
         "FDCT4x4 -> quantize -> IWHT4x4 or IDCT4x4 add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_FRAME_ENCODE_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_FRAME_ENCODE_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kFrameEncodeScan[] = {";
  for (int i = 0; i < 16; ++i) out << " " << kScan[i] << ",";
  out << " };\n\n";
  out << "struct AvmFrameEncodeGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n";
  out << "  int height;\n";
  out << "  int bit_depth;\n";
  out << "  int log_scale;\n";
  out << "  int lossless;\n";
  out << "  int adaptive;\n";
  out << "  int32_t zbin[2];\n";
  out << "  int32_t rnd[2];\n";
  out << "  int32_t quant[2];\n";
  out << "  int32_t quant_shift[2];\n";
  out << "  int32_t dequant[2];\n";
  out << "  int num_blocks;\n";
  out << "  const uint16_t *src;\n";
  out << "  const uint16_t *recon;\n";
  out << "  const int32_t *qcoeff;\n";
  out << "  const uint16_t *eob;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const FrameCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height
        << " bd=" << c.bit_depth << " lossless=" << c.lossless
        << " adaptive=" << c.adaptive << " eob[0]=" << c.eob[0] << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Src", c.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Recon", c.recon);
    EmitArray<int32_t>(out, "int32_t", ci, "QCoeff", c.qcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Eob", c.eob);
    out << "\n";
  }
  out << "inline constexpr AvmFrameEncodeGoldenCase kFrameEncodeGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const FrameCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", "
        << c.bit_depth << ", " << c.log_scale << ", " << c.lossless << ", "
        << c.adaptive << ", {" << c.zbin[0] << ", " << c.zbin[1] << "}, {"
        << c.rnd[0] << ", " << c.rnd[1] << "}, {" << c.quant[0] << ", "
        << c.quant[1] << "}, {" << c.quant_shift[0] << ", "
        << c.quant_shift[1] << "}, {" << c.dequant[0] << ", " << c.dequant[1]
        << "}, " << (c.width / 4) * (c.height / 4) << ", kFrameCase" << ci
        << "Src, kFrameCase" << ci << "Recon, kFrameCase" << ci
        << "QCoeff, kFrameCase" << ci << "Eob},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmFrameEncodeGoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_FRAME_ENCODE_GOLDEN_H_\n";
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
  const std::vector<FrameCase> cases = BuildCases();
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
  if (argc == 4 && std::strcmp(argv[1], "--write") == 0) {
    return 1;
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 frame composition output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kFrameEncodeGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_frame_encode_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
