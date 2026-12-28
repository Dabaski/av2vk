// Golden generator for the 16x16 composed encode path (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   1. avm_highbd_dc_predictor_16x16_c   (avm_dsp/intrapred.c, square DC)
//   2. residual = src - pred (int16)
//   3. fwd_txfm_c             (av2/encoder/hybrid_fwd_txfm.c:948)
//   4. avm_highbd_quantize_b_c or _adaptive_c (avm_dsp/quantize.c), n=256,
//      scan = default_scan_16x16 (av2/common/scan.c:295)
//   5. inv_txfm_c TX_16X16 DCT_DCT non-lossless add (av2/common/idct.c:643)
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
void avm_highbd_dc_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
                                     const uint16_t *above,
                                     const uint16_t *left, int bd);
void fwd_txfm_c(const int16_t *resi, int32_t *coeff, int diff_stride, TxfmParam *txfm_param);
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

// AVM av2/common/scan.c:295 default_scan_16x16[256]
const int16_t kScan16x16[256] = {
    0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80, 65, 50, 35, 20, 5, 96, 81, 66, 51, 36, 21, 6, 112, 97, 82, 67, 52, 37, 22, 7, 128, 113, 98, 83, 68, 53, 38, 23, 8, 144, 129, 114, 99, 84, 69, 54, 39, 24, 9, 160, 145, 130, 115, 100, 85, 70, 55, 40, 25, 10, 176, 161, 146, 131, 116, 101, 86, 71, 56, 41, 26, 11, 192, 177, 162, 147, 132, 117, 102, 87, 72, 57, 42, 27, 12, 208, 193, 178, 163, 148, 133, 118, 103, 88, 73, 58, 43, 28, 13, 224, 209, 194, 179, 164, 149, 134, 119, 104, 89, 74, 59, 44, 29, 14, 240, 225, 210, 195, 180, 165, 150, 135, 120, 105, 90, 75, 60, 45, 30, 15, 241, 226, 211, 196, 181, 166, 151, 136, 121, 106, 91, 76, 61, 46, 31, 242, 227, 212, 197, 182, 167, 152, 137, 122, 107, 92, 77, 62, 47, 243, 228, 213, 198, 183, 168, 153, 138, 123, 108, 93, 78, 63, 244, 229, 214, 199, 184, 169, 154, 139, 124, 109, 94, 79, 245, 230, 215, 200, 185, 170, 155, 140, 125, 110, 95, 246, 231, 216, 201, 186, 171, 156, 141, 126, 111, 247, 232, 217, 202, 187, 172, 157, 142, 127, 248, 233, 218, 203, 188, 173, 158, 143, 249, 234, 219, 204, 189, 174, 159, 250, 235, 220, 205, 190, 175, 251, 236, 221, 206, 191, 252, 237, 222, 207, 253, 238, 223, 254, 239, 255};

struct CaseCfg {
  const char *name;
  int bit_depth;
  int log_scale;
  int adaptive;
  int32_t zbin[2];
  int32_t rnd[2];
  int32_t quant[2];
  int32_t qshift[2];
  int32_t dequant[2];
  uint32_t seed;
  int kind;  // 0 = random src, 1 = zero residual
};

struct GoldenCase {
  CaseCfg cfg;
  std::vector<uint16_t> src;     // 256
  std::vector<uint16_t> above;   // 16
  std::vector<uint16_t> left;    // 16
  std::vector<uint16_t> pred;    // 256
  std::vector<int32_t> coeff;    // 256
  std::vector<int32_t> qcoeff;   // 256
  std::vector<int32_t> dqcoeff;  // 256
  uint16_t eob = 0;
  std::vector<uint16_t> recon;   // 256
};

uint32_t Next(uint32_t *state) {
  *state = (*state) * 1664525u + 1013904223u;
  return *state;
}

std::vector<GoldenCase> BuildCases() {
  const CaseCfg cfgs[] = {
      {"rand_bd8_log0", 8, 0, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x11111111u, 0},
      {"rand_bd10_log0", 10, 0, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x22222222u, 0},
      {"rand_bd12_log0", 12, 0, 0, {32, 16}, {16, 8}, {16384, 16384}, {16384, 16384}, {64, 64}, 0x33333333u, 0},
      {"rand_bd10_log1", 10, 1, 0, {32, 16}, {16, 8}, {13107, 13107}, {16384, 16384}, {64, 64}, 0x44444444u, 0},
      {"rand_bd10_adaptive", 10, 0, 1, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x55555555u, 0},
      {"zero_residual_bd10", 10, 0, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x66666666u, 1},
  };
  std::vector<GoldenCase> cases;
  for (const CaseCfg &cfg : cfgs) {
    GoldenCase c;
    c.cfg = cfg;
    const uint32_t maxval = (1u << cfg.bit_depth) - 1u;
    uint32_t state = cfg.seed;
    c.above.resize(16);
    c.left.resize(16);
    c.src.resize(256);
    for (int i = 0; i < 16; ++i) {
      c.above[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      c.left[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
    }
    c.pred.assign(256, 0);
    avm_highbd_dc_predictor_16x16_c(c.pred.data(), 16, c.above.data(), c.left.data(), cfg.bit_depth);
    if (cfg.kind == 0) {
      for (int i = 0; i < 256; ++i) {
        c.src[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      }
    } else {
      c.src = c.pred;
    }
    std::vector<int16_t> residual(256);
    for (int i = 0; i < 256; ++i) {
      residual[static_cast<size_t>(i)] = static_cast<int16_t>(
          static_cast<int>(c.src[static_cast<size_t>(i)]) -
          static_cast<int>(c.pred[static_cast<size_t>(i)]));
    }
    c.coeff.assign(256, 0);
    TxfmParam fp;
    std::memset(&fp, 0, sizeof(fp));
    fp.tx_type = DCT_DCT;
    fp.tx_size = TX_16X16;
    fp.lossless = 0;
    fp.use_ddt = 0;
    fp.eob = 256;
    fwd_txfm_c(residual.data(), c.coeff.data(), 16, &fp);
    c.qcoeff.assign(256, 0);
    c.dqcoeff.assign(256, 0);
    if (cfg.adaptive) {
      avm_highbd_quantize_b_adaptive_c(
          c.coeff.data(), 256, cfg.zbin, cfg.rnd, cfg.quant, cfg.qshift,
          c.qcoeff.data(), c.dqcoeff.data(), cfg.dequant, &c.eob, kScan16x16,
          kScan16x16);
    } else {
      avm_highbd_quantize_b_c(c.coeff.data(), 256, cfg.zbin, cfg.rnd, cfg.quant,
                                cfg.qshift, c.qcoeff.data(), c.dqcoeff.data(),
                                cfg.dequant, &c.eob, kScan16x16, kScan16x16,
                                cfg.log_scale);
    }
    c.recon = c.pred;
    TxfmParam p;
    std::memset(&p, 0, sizeof(p));
    p.tx_type = DCT_DCT;
    p.tx_size = TX_16X16;
    p.lossless = 0;
    p.bd = cfg.bit_depth;
    p.use_ddt = 0;
    p.eob = c.eob;
    inv_txfm_c(c.dqcoeff.data(), c.recon.data(), 16, &p);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlock16Case" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block16x16_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Composition: highbd DC 16x16 -> residual -> highbd FDCT16x16 -> "
         "quantize (non-adaptive/adaptive) -> inv_txfm TX_16X16 DCT_DCT add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK16X16_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK16X16_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kBlock16x16Scan[] = {";
  for (int i = 0; i < 256; ++i) out << " " << kScan16x16[i] << ",";
  out << " };\n\n";
  out << "struct AvmBlock16x16GoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int bit_depth;\n";
  out << "  int log_scale;\n";
  out << "  int adaptive;\n";
  out << "  int32_t zbin[2];\n";
  out << "  int32_t rnd[2];\n";
  out << "  int32_t quant[2];\n";
  out << "  int32_t quant_shift[2];\n";
  out << "  int32_t dequant[2];\n";
  out << "  const uint16_t *src;\n";
  out << "  const uint16_t *above;\n";
  out << "  const uint16_t *left;\n";
  out << "  const uint16_t *pred;\n";
  out << "  const int32_t *coeff;\n";
  out << "  const int32_t *qcoeff;\n";
  out << "  const int32_t *dqcoeff;\n";
  out << "  uint16_t eob;\n";
  out << "  const uint16_t *recon;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "// " << c.cfg.name << ": bd=" << c.cfg.bit_depth
        << " log_scale=" << c.cfg.log_scale << " adaptive=" << c.cfg.adaptive
        << " eob=" << c.eob << " coeff[0]=" << c.coeff[0] << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Src", c.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Above", c.above);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Left", c.left);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Pred", c.pred);
    EmitArray<int32_t>(out, "int32_t", ci, "Coeff", c.coeff);
    EmitArray<int32_t>(out, "int32_t", ci, "QCoeff", c.qcoeff);
    EmitArray<int32_t>(out, "int32_t", ci, "DQCoeff", c.dqcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Recon", c.recon);
    out << "\n";
  }
  out << "inline constexpr AvmBlock16x16GoldenCase kBlock16x16GoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.cfg.name << "\", " << c.cfg.bit_depth << ", "
        << c.cfg.log_scale << ", " << c.cfg.adaptive << ", {"
        << c.cfg.zbin[0] << ", " << c.cfg.zbin[1] << "}, {" << c.cfg.rnd[0]
        << ", " << c.cfg.rnd[1] << "}, {" << c.cfg.quant[0] << ", "
        << c.cfg.quant[1] << "}, {" << c.cfg.qshift[0] << ", "
        << c.cfg.qshift[1] << "}, {" << c.cfg.dequant[0] << ", "
        << c.cfg.dequant[1] << "}, kBlock16Case" << ci << "Src, kBlock16Case"
        << ci << "Above, kBlock16Case" << ci << "Left, kBlock16Case" << ci
        << "Pred, kBlock16Case" << ci << "Coeff, kBlock16Case" << ci
        << "QCoeff, kBlock16Case" << ci << "DQCoeff, " << c.eob
        << ", kBlock16Case" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlock16x16GoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK16X16_GOLDEN_H_\n";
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
  const std::vector<GoldenCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 16x16 block composition output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlock16x16GoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block16x16_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
