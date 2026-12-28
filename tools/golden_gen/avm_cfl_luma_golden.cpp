// Golden generator for the luma-input CFL prediction primitive
// (HighbdCflPredictLuma).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   av2/common/cfl.c:646 cfl_luma_subsampling_420_hbd_c (filter_type 0)
//   av2/common/cfl.c:677 cfl_luma_subsampling_420_hbd_121_c (filter_type 1)
//   av2/common/cfl.c:661 cfl_luma_subsampling_420_hbd_colocated_c (filter_type 2)
//   av2/common/cfl.c:152 subtract_average_c (public size wrappers
//       av2_cfl_subtract_average_<W>x<H>_c / av2_cfl_get_subtract_average_fn_c)
//   av2/common/cfl.c:184 av2_cfl_predict_hbd_c
// The generator calls the real AVM function pointers:
//   av2_cfl_get_luma_subsampling_420_hbd_c(tx)
//   av2_cfl_get_luma_subsampling_420_hbd_121_c(tx)
//   av2_cfl_get_luma_subsampling_420_hbd_colocated_c(tx)
//   av2_cfl_get_subtract_average_fn_c(tx)
// followed by av2_cfl_predict_hbd_c.
#include "av2/common/cfl.h"
#include "config/av2_rtcd.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" void av2_cfl_predict_hbd_c(const int16_t *ac_buf_q3, uint16_t *dst,
                                       int dst_stride, int alpha_q3,
                                       int bit_depth, int width, int height);

namespace {

constexpr int kCflBufLine = 128;

struct CflLumaCase {
  std::string name;
  int cw = 4;
  int ch = 4;
  int filter_type = 0;
  int alpha_q3 = 0;
  int bit_depth = 8;
  int luma_stride = 10;
  int dst_stride = 5;
  std::vector<uint16_t> luma;    // (2*ch) * luma_stride
  std::vector<uint16_t> before;  // ch * dst_stride
  std::vector<uint16_t> after;   // ch * dst_stride
};

TX_SIZE TxFor(int w, int h) {
  if (w == 4 && h == 4) return TX_4X4;
  if (w == 8 && h == 8) return TX_8X8;
  if (w == 16 && h == 8) return TX_16X8;
  if (w == 32 && h == 16) return TX_32X16;
  if (w == 32 && h == 32) return TX_32X32;
  return TX_INVALID;
}

// AVM's CFL subsampling wrappers take the LUMA TX size (2x the chroma size).
TX_SIZE LumaTxFor(int cw, int ch) {
  if (cw == 4 && ch == 4) return TX_8X8;
  if (cw == 8 && ch == 8) return TX_16X16;
  if (cw == 16 && ch == 8) return TX_32X16;
  if (cw == 32 && ch == 16) return TX_64X32;
  if (cw == 32 && ch == 32) return TX_64X64;
  return TX_INVALID;
}

uint32_t Next(uint32_t *state) {
  *state = (*state) * 1664525u + 1013904223u;
  return *state;
}

std::vector<CflLumaCase> BuildCases() {
  struct Cfg { const char *name; int w, h, filter, alpha, bd, stride; uint32_t seed; };
  const Cfg cfgs[] = {
      {"cfl_luma_4x4_f0_bd8_a3", 4, 4, 0, 3, 8, 5, 0x11111111u},
      {"cfl_luma_8x8_f1_bd10_am7", 8, 8, 1, -7, 10, 10, 0x22222222u},
      {"cfl_luma_16x8_f2_bd12_a11", 16, 8, 2, 11, 12, 19, 0x33333333u},
      {"cfl_luma_32x16_f0_bd10_am15", 32, 16, 0, -15, 10, 34, 0x44444444u},
      {"cfl_luma_32x32_f1_bd8_a0", 32, 32, 1, 0, 8, 35, 0x55555555u},
  };
  std::vector<CflLumaCase> cases;
  for (const Cfg &cfg : cfgs) {
    CflLumaCase c;
    c.name = cfg.name;
    c.cw = cfg.w;
    c.ch = cfg.h;
    c.filter_type = cfg.filter;
    c.alpha_q3 = cfg.alpha;
    c.bit_depth = cfg.bd;
    c.dst_stride = cfg.stride;
    c.luma_stride = 2 * cfg.w + 2;
    uint32_t state = cfg.seed;
    const int maxval = (1 << cfg.bd) - 1;
    c.luma.resize(static_cast<size_t>(2 * cfg.h) * c.luma_stride);
    for (size_t i = 0; i < c.luma.size(); ++i) {
      c.luma[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1));
    }
    c.before.resize(static_cast<size_t>(cfg.h) * c.dst_stride);
    for (size_t i = 0; i < c.before.size(); ++i) {
      c.before[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1));
    }
    c.after = c.before;
    const TX_SIZE tx = TxFor(cfg.w, cfg.h);
    const TX_SIZE luma_tx = LumaTxFor(cfg.w, cfg.h);
    std::vector<uint16_t> recon_q3(static_cast<size_t>(cfg.h) * kCflBufLine, 0);
    if (cfg.filter == 0) {
      av2_cfl_get_luma_subsampling_420_hbd_c(luma_tx)(c.luma.data(), c.luma_stride, recon_q3.data());
    } else if (cfg.filter == 1) {
      av2_cfl_get_luma_subsampling_420_hbd_121_c(luma_tx)(c.luma.data(), c.luma_stride, recon_q3.data());
    } else {
      av2_cfl_get_luma_subsampling_420_hbd_colocated_c(luma_tx)(c.luma.data(), c.luma_stride, recon_q3.data());
    }
    std::vector<int16_t> ac_q3(static_cast<size_t>(cfg.h) * kCflBufLine, 0);
    av2_cfl_get_subtract_average_fn_c(tx)(recon_q3.data(), ac_q3.data());
    av2_cfl_predict_hbd_c(ac_q3.data(), c.after.data(), c.dst_stride, c.alpha_q3, c.bit_depth, cfg.w, cfg.h);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kCflLumaCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<CflLumaCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_cfl_luma_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Function: AVM CFL subsample (filter 0/1/2) + subtract_average + "
         "av2_cfl_predict_hbd_c.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_CFL_LUMA_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_CFL_LUMA_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmCflLumaGoldenCase {\n";
  out << "  const char *name;\n  int chroma_width;\n  int chroma_height;\n  int filter_type;\n  int alpha_q3;\n  int bit_depth;\n  int luma_stride;\n  int dst_stride;\n";
  out << "  const uint16_t *luma;\n  const uint16_t *before;\n  const uint16_t *after;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const CflLumaCase &c = cases[ci];
    out << "// " << c.name << ": " << c.cw << "x" << c.ch << " filter=" << c.filter_type
        << " alpha_q3=" << c.alpha_q3 << " bd=" << c.bit_depth
        << " luma_stride=" << c.luma_stride << " before[0]=" << c.before[0]
        << " after[0]=" << c.after[0] << " after[last]=" << c.after.back() << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Luma", c.luma);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Before", c.before);
    EmitArray<uint16_t>(out, "uint16_t", ci, "After", c.after);
    out << "\n";
  }
  out << "inline constexpr AvmCflLumaGoldenCase kCflLumaGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const CflLumaCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.cw << ", " << c.ch << ", " << c.filter_type
        << ", " << c.alpha_q3 << ", " << c.bit_depth << ", " << c.luma_stride << ", "
        << c.dst_stride << ", kCflLumaCase" << ci << "Luma, kCflLumaCase" << ci
        << "Before, kCflLumaCase" << ci << "After},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmCflLumaGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_CFL_LUMA_GOLDEN_H_\n";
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
  const std::vector<CflLumaCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 CFL luma prediction "
                "output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kCflLumaGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_cfl_luma_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
