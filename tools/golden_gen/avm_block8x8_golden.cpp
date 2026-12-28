// Golden generator for the 8x8 composed encode path (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   1. avm_highbd_dc_predictor_8x8_c   (avm_dsp/intrapred.c, square DC)
//   2. residual = src - pred (int16)
//   3. avm_highbd_fdct8x8_c             (avm_dsp/fwd_txfm.c:141)
//   4. avm_highbd_quantize_b_c or _adaptive_c (avm_dsp/quantize.c), n=64,
//      scan = default_scan_8x8 (av2/common/scan.c:295)
//   5. inv_txfm_c TX_8X8 DCT_DCT non-lossless add (av2/common/idct.c:643)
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
                                     const uint16_t *above,
                                     const uint16_t *left, int bd);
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
void inv_txfm_c(const int32_t *input, uint16_t *dest, int stride,
                 const TxfmParam *txfm_param);
}

namespace {

// AVM av2/common/scan.c:295 default_scan_8x8[64]
const int16_t kScan8x8[64] = {
    0,  8,  1,  16, 9,  2,  24, 17, 10, 3,  32, 25, 18, 11, 4,  40,
    33, 26, 19, 12, 5,  48, 41, 34, 27, 20, 13, 6,  56, 49, 42, 35,
    28, 21, 14, 7,  57, 50, 43, 36, 29, 22, 15, 58, 51, 44, 37, 30,
    23, 59, 52, 45, 38, 31, 60, 53, 46, 39, 61, 54, 47, 62, 55, 63};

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
  std::vector<uint16_t> src;     // 64
  std::vector<uint16_t> above;   // 8
  std::vector<uint16_t> left;    // 8
  std::vector<uint16_t> pred;    // 64
  std::vector<int32_t> coeff;    // 64
  std::vector<int32_t> qcoeff;   // 64
  std::vector<int32_t> dqcoeff;  // 64
  uint16_t eob = 0;
  std::vector<uint16_t> recon;   // 64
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
    c.above.resize(8);
    c.left.resize(8);
    c.src.resize(64);
    for (int i = 0; i < 8; ++i) {
      c.above[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      c.left[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
    }
    c.pred.assign(64, 0);
    avm_highbd_dc_predictor_8x8_c(c.pred.data(), 8, c.above.data(), c.left.data(), cfg.bit_depth);
    if (cfg.kind == 0) {
      for (int i = 0; i < 64; ++i) {
        c.src[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      }
    } else {
      c.src = c.pred;
    }
    std::vector<int16_t> residual(64);
    for (int i = 0; i < 64; ++i) {
      residual[static_cast<size_t>(i)] = static_cast<int16_t>(
          static_cast<int>(c.src[static_cast<size_t>(i)]) -
          static_cast<int>(c.pred[static_cast<size_t>(i)]));
    }
    c.coeff.assign(64, 0);
    avm_highbd_fdct8x8_c(residual.data(), c.coeff.data(), 8);
    c.qcoeff.assign(64, 0);
    c.dqcoeff.assign(64, 0);
    if (cfg.adaptive) {
      avm_highbd_quantize_b_adaptive_c(
          c.coeff.data(), 64, cfg.zbin, cfg.rnd, cfg.quant, cfg.qshift,
          c.qcoeff.data(), c.dqcoeff.data(), cfg.dequant, &c.eob, kScan8x8,
          kScan8x8);
    } else {
      avm_highbd_quantize_b_c(c.coeff.data(), 64, cfg.zbin, cfg.rnd, cfg.quant,
                                cfg.qshift, c.qcoeff.data(), c.dqcoeff.data(),
                                cfg.dequant, &c.eob, kScan8x8, kScan8x8,
                                cfg.log_scale);
    }
    c.recon = c.pred;
    TxfmParam p;
    std::memset(&p, 0, sizeof(p));
    p.tx_type = DCT_DCT;
    p.tx_size = TX_8X8;
    p.lossless = 0;
    p.bd = cfg.bit_depth;
    p.use_ddt = 0;
    p.eob = c.eob;
    inv_txfm_c(c.dqcoeff.data(), c.recon.data(), 8, &p);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlock8Case" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block8x8_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Composition: highbd DC 8x8 -> residual -> highbd FDCT8x8 -> "
         "quantize (non-adaptive/adaptive) -> inv_txfm TX_8X8 DCT_DCT add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK8X8_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK8X8_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kBlock8x8Scan[] = {";
  for (int i = 0; i < 64; ++i) out << " " << kScan8x8[i] << ",";
  out << " };\n\n";
  out << "struct AvmBlock8x8GoldenCase {\n";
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
  out << "inline constexpr AvmBlock8x8GoldenCase kBlock8x8GoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.cfg.name << "\", " << c.cfg.bit_depth << ", "
        << c.cfg.log_scale << ", " << c.cfg.adaptive << ", {"
        << c.cfg.zbin[0] << ", " << c.cfg.zbin[1] << "}, {" << c.cfg.rnd[0]
        << ", " << c.cfg.rnd[1] << "}, {" << c.cfg.quant[0] << ", "
        << c.cfg.quant[1] << "}, {" << c.cfg.qshift[0] << ", "
        << c.cfg.qshift[1] << "}, {" << c.cfg.dequant[0] << ", "
        << c.cfg.dequant[1] << "}, kBlock8Case" << ci << "Src, kBlock8Case"
        << ci << "Above, kBlock8Case" << ci << "Left, kBlock8Case" << ci
        << "Pred, kBlock8Case" << ci << "Coeff, kBlock8Case" << ci
        << "QCoeff, kBlock8Case" << ci << "DQCoeff, " << c.eob
        << ", kBlock8Case" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlock8x8GoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK8X8_GOLDEN_H_\n";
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 8x8 block composition output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlock8x8GoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block8x8_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
