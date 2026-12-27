// Golden generator for the first composed encoder path (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.
// CPU composition per 4x4 intra block:
//   1. avm_highbd_dc_predictor_4x4_c  (avm_dsp/intrapred.c)
//   2. residual[i] = src[i] - pred[i]
//   3. av2_highbd_fwht4x4_c when lossless (av2/encoder/hybrid_fwd_txfm.c),
//      else avm_fdct4x4_c (avm_dsp/fwd_txfm.c)
//   4. quantization: avm_highbd_quantize_b_c (avm_dsp/quantize.c:204) or
//      avm_highbd_quantize_b_adaptive_c (:168)
//   5. reconstruction:
//      lossless: recon = pred; av2_highbd_iwht4x4_16_add_c if eob > 1 else
//                 av2_highbd_iwht4x4_1_add_c (av2/common/av2_inv_txfm2d.c)
//      non-lossless: recon = pred; inv_txfm_c TX_4X4 DCT_DCT
//                 (av2/common/idct.c:643)
//
// Links build/avm_ref/Release/avm.lib and calls the real AVM functions.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "avm_dsp/txfm_common.h"

extern "C" {
void avm_highbd_dc_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
                                     const uint16_t *above,
                                     const uint16_t *left, int bd);
void avm_fdct4x4_c(const int16_t *input, int32_t *output, int stride);
void av2_highbd_fwht4x4_c(const int16_t *input, int32_t *output, int stride);
void avm_highbd_quantize_b_c(
    const int32_t *coeff_ptr, std::intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan, const int log_scale);
void av2_highbd_iwht4x4_16_add_c(const int32_t *input, uint16_t *dest,
                                   int stride, int bd);
void av2_highbd_iwht4x4_1_add_c(const int32_t *in, uint16_t *dest,
                                  int dest_stride, int bd);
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

const int32_t kScan[16] = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};

struct CaseCfg {
  const char *name;
  int bit_depth;
  int log_scale;
  int lossless;
  int adaptive;
  int32_t zbin[2];
  int32_t rnd[2];
  int32_t quant[2];
  int32_t qshift[2];
  int32_t dequant[2];
  uint32_t seed;
  int kind;  // 0 = random src, 1 = zero residual, 2 = constant positive residual
};

struct GoldenCase {
  CaseCfg cfg;
  std::vector<uint16_t> src;    // 16
  std::vector<uint16_t> above;  // 4
  std::vector<uint16_t> left;   // 4
  std::vector<uint16_t> pred;   // 16
  std::vector<int32_t> coeff;   // 16
  std::vector<int32_t> qcoeff;  // 16
  std::vector<int32_t> dqcoeff; // 16
  uint16_t eob = 0;
  std::vector<uint16_t> recon;  // 16
};

uint32_t Next(uint32_t *state) {
  *state = (*state) * 1664525u + 1013904223u;
  return *state;
}

std::vector<GoldenCase> BuildCases() {
  const CaseCfg cfgs[] = {
      {"rand_bd8_log0", 8, 0, 1, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x11111111u, 0},
      {"rand_bd10_log0", 10, 0, 1, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x22222222u, 0},
      {"rand_bd12_log0", 12, 0, 1, 0, {32, 16}, {16, 8}, {16384, 16384}, {16384, 16384}, {64, 64}, 0x33333333u, 0},
      {"rand_bd10_log1", 10, 1, 1, 0, {32, 16}, {16, 8}, {13107, 13107}, {16384, 16384}, {64, 64}, 0x44444444u, 0},
      {"zero_residual_bd10", 10, 0, 1, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x55555555u, 1},
      {"dc_only_residual_bd10", 10, 0, 1, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x66666666u, 2},
      {"rand_bd8_log0_idct", 8, 0, 0, 0, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x77777777u, 0},
      {"rand_bd12_log0_idct", 12, 0, 0, 0, {32, 16}, {16, 8}, {16384, 16384}, {16384, 16384}, {64, 64}, 0x88888888u, 0},
      {"rand_bd10_adaptive_idct", 10, 0, 0, 1, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0x99999999u, 0},
      {"rand_bd8_adaptive_lossless", 8, 0, 1, 1, {16, 8}, {8, 4}, {16384, 16384}, {16384, 16384}, {32, 32}, 0xAAAAAAAu, 0},
  };
  std::vector<GoldenCase> cases;
  for (const CaseCfg &cfg : cfgs) {
    GoldenCase c;
    c.cfg = cfg;
    const uint32_t maxval = (1u << cfg.bit_depth) - 1u;
    uint32_t state = cfg.seed;
    c.above.resize(4);
    c.left.resize(4);
    c.src.resize(16);
    if (cfg.kind == 2) {
      // Keep prediction away from the clip boundary so the residual is constant.
      for (int i = 0; i < 4; ++i) {
        c.above[i] = static_cast<uint16_t>(448 + (Next(&state) % 128));
        c.left[i] = static_cast<uint16_t>(448 + (Next(&state) % 128));
      }
    } else {
      for (int i = 0; i < 4; ++i) {
        c.above[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
        c.left[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      }
    }
    c.pred.assign(16, 0);
    avm_highbd_dc_predictor_4x4_c(c.pred.data(), 4, c.above.data(), c.left.data(),
                                    cfg.bit_depth);
    if (cfg.kind == 0) {
      for (int i = 0; i < 16; ++i) {
        c.src[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      }
    } else if (cfg.kind == 1) {
      c.src = c.pred;
    } else {
      for (int i = 0; i < 16; ++i) {
        int v = static_cast<int>(c.pred[i]) + 200;
        if (v > static_cast<int>(maxval)) v = static_cast<int>(maxval);
        c.src[i] = static_cast<uint16_t>(v);
      }
    }

    std::vector<int16_t> residual(16);
    for (int i = 0; i < 16; ++i) {
      residual[i] = static_cast<int16_t>(static_cast<int>(c.src[i]) - static_cast<int>(c.pred[i]));
    }
    c.coeff.assign(16, 0);
    if (cfg.lossless) {
      av2_highbd_fwht4x4_c(residual.data(), c.coeff.data(), 4);
    } else {
      avm_fdct4x4_c(residual.data(), c.coeff.data(), 4);
    }
    c.qcoeff.assign(16, 0);
    c.dqcoeff.assign(16, 0);
    std::vector<int16_t> scan16(std::begin(kScan), std::end(kScan));
    if (cfg.adaptive) {
      avm_highbd_quantize_b_adaptive_c(
          c.coeff.data(), 16, cfg.zbin, cfg.rnd, cfg.quant, cfg.qshift,
          c.qcoeff.data(), c.dqcoeff.data(), cfg.dequant, &c.eob,
          scan16.data(), scan16.data());
    } else {
      avm_highbd_quantize_b_c(c.coeff.data(), 16, cfg.zbin, cfg.rnd,
                                cfg.quant, cfg.qshift, c.qcoeff.data(),
                                c.dqcoeff.data(), cfg.dequant, &c.eob,
                                scan16.data(), scan16.data(), cfg.log_scale);
    }
    c.recon = c.pred;
    if (cfg.lossless) {
      if (c.eob > 1) {
        av2_highbd_iwht4x4_16_add_c(c.dqcoeff.data(), c.recon.data(), 4, cfg.bit_depth);
      } else {
        av2_highbd_iwht4x4_1_add_c(c.dqcoeff.data(), c.recon.data(), 4, cfg.bit_depth);
      }
    } else {
      TxfmParam txfm_param;
      std::memset(&txfm_param, 0, sizeof(txfm_param));
      txfm_param.tx_type = DCT_DCT;
      txfm_param.tx_size = TX_4X4;
      txfm_param.lossless = 0;
      txfm_param.bd = cfg.bit_depth;
      txfm_param.use_ddt = 0;
      txfm_param.eob = c.eob;
      inv_txfm_c(c.dqcoeff.data(), c.recon.data(), 4, &txfm_param);
    }
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlockCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block_encode_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// CPU composition: DC predictor -> residual -> FDCT4x4 -> quantize -> "
         "IWHT4x4 add.\n";
  out << "// Expected values were computed by the pinned AVM static library "
         "(build/avm_ref/Release/avm.lib).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK_ENCODE_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK_ENCODE_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kBlock4x4Scan[] = {";
  for (int i = 0; i < 16; ++i) out << " " << kScan[i] << ",";
  out << " };\n\n";
  out << "struct AvmBlockEncodeGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int bit_depth;\n";
  out << "  int log_scale;\n";
  out << "  int lossless;\n";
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
        << " log_scale=" << c.cfg.log_scale
        << " lossless=" << c.cfg.lossless << " adaptive=" << c.cfg.adaptive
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
  out << "inline constexpr AvmBlockEncodeGoldenCase kBlockEncodeGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.cfg.name << "\", " << c.cfg.bit_depth << ", "
        << c.cfg.log_scale << ", " << c.cfg.lossless << ", " << c.cfg.adaptive
        << ", {" << c.cfg.zbin[0] << ", " << c.cfg.zbin[1]
        << "}, {" << c.cfg.rnd[0] << ", " << c.cfg.rnd[1] << "}, {"
        << c.cfg.quant[0] << ", " << c.cfg.quant[1] << "}, {"
        << c.cfg.qshift[0] << ", " << c.cfg.qshift[1] << "}, {"
        << c.cfg.dequant[0] << ", " << c.cfg.dequant[1] << "}, kBlockCase"
        << ci << "Src, kBlockCase" << ci << "Above, kBlockCase" << ci
        << "Left, kBlockCase" << ci << "Pred, kBlockCase" << ci
        << "Coeff, kBlockCase" << ci << "QCoeff, kBlockCase" << ci
        << "DQCoeff, " << c.eob << ", kBlockCase" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlockEncodeGoldenCaseCount = "
      << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK_ENCODE_GOLDEN_H_\n";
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 composed block encode "
                "output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlockEncodeGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block_encode_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
