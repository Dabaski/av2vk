// Golden generator for AVM adaptive quantization variants on Vulkan.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   avm_dsp/quantize.c:17   avm_highbd_quantize_b_adaptive_helper_c
//   avm_dsp/quantize.c:168  avm_highbd_quantize_b_adaptive_c (log_scale 0)
//   avm_dsp/quantize.c:180  avm_highbd_quantize_b_32x32_adaptive_c (log_scale 1)
//   avm_dsp/quantize.c:192  avm_highbd_quantize_b_64x64_adaptive_c (log_scale 2)
//   avm_dsp/quantize.c:204  avm_highbd_quantize_b_c (non-adaptive, for the
//                             rounded-zbin cross-check)
//   av2/encoder/av2_quantize.h:26-27 EOB_FACTOR=325, SKIP_EOB_FACTOR_ADJUST=200
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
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
void avm_highbd_quantize_b_32x32_adaptive_c(
    const int32_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan);
void avm_highbd_quantize_b_64x64_adaptive_c(
    const int32_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan);
}

namespace {

struct AdaptiveCase {
  std::string name;
  int adaptive = 1;
  int n_coeffs = 0;
  int log_scale = 0;
  int32_t zbin[2] = {0, 0};
  int32_t rnd[2] = {0, 0};
  int32_t quant[2] = {0, 0};
  int32_t quant_shift[2] = {0, 0};
  int32_t dequant[2] = {0, 0};
  std::vector<int32_t> coeff;
  std::vector<int32_t> scan;
  std::vector<int32_t> qcoeff;
  std::vector<int32_t> dqcoeff;
  uint16_t eob = 0;
};

int32_t LcgSigned(uint32_t *state, int amplitude) {
  *state = (*state) * 1664525u + 1013904223u;
  const uint32_t span = static_cast<uint32_t>(2 * amplitude + 1);
  return static_cast<int32_t>((*state >> 8) % span) - amplitude;
}

std::vector<int32_t> MakeCoeff(int n, uint32_t seed, int amplitude) {
  std::vector<int32_t> out(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) out[static_cast<size_t>(i)] = LcgSigned(&seed, amplitude);
  return out;
}

std::vector<int32_t> MakePermScan(int n, int multiplier) {
  std::vector<int32_t> scan(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) scan[static_cast<size_t>(i)] = static_cast<int32_t>((i * multiplier) % n);
  return scan;
}

void RunOracle(AdaptiveCase *c) {
  std::vector<int16_t> scan16(c->scan.begin(), c->scan.end());
  std::vector<int16_t> iscan16(c->scan.begin(), c->scan.end());
  c->qcoeff.assign(static_cast<size_t>(c->n_coeffs), 0);
  c->dqcoeff.assign(static_cast<size_t>(c->n_coeffs), 0);
  if (!c->adaptive) {
    avm_highbd_quantize_b_c(c->coeff.data(), c->n_coeffs, c->zbin, c->rnd,
                              c->quant, c->quant_shift, c->qcoeff.data(),
                              c->dqcoeff.data(), c->dequant, &c->eob,
                              scan16.data(), iscan16.data(), c->log_scale);
  } else if (c->log_scale == 0) {
    avm_highbd_quantize_b_adaptive_c(
        c->coeff.data(), c->n_coeffs, c->zbin, c->rnd, c->quant,
        c->quant_shift, c->qcoeff.data(), c->dqcoeff.data(), c->dequant,
        &c->eob, scan16.data(), iscan16.data());
  } else if (c->log_scale == 1) {
    avm_highbd_quantize_b_32x32_adaptive_c(
        c->coeff.data(), c->n_coeffs, c->zbin, c->rnd, c->quant,
        c->quant_shift, c->qcoeff.data(), c->dqcoeff.data(), c->dequant,
        &c->eob, scan16.data(), iscan16.data());
  } else {
    avm_highbd_quantize_b_64x64_adaptive_c(
        c->coeff.data(), c->n_coeffs, c->zbin, c->rnd, c->quant,
        c->quant_shift, c->qcoeff.data(), c->dqcoeff.data(), c->dequant,
        &c->eob, scan16.data(), iscan16.data());
  }
}

std::vector<AdaptiveCase> BuildCases() {
  std::vector<AdaptiveCase> cases;
  {
    AdaptiveCase c;
    c.name = "adaptive_n16_log0";
    c.adaptive = 1; c.n_coeffs = 16; c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 8; c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.coeff = MakeCoeff(16, 0x11112222u, 20000);
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  {
    AdaptiveCase c;
    c.name = "adaptive_n64_log0";
    c.adaptive = 1; c.n_coeffs = 64; c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 8; c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 13107; c.quant[1] = 13107;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 64; c.dequant[1] = 64;
    c.coeff = MakeCoeff(64, 0x33334444u, 50000);
    c.scan = MakePermScan(64, 13);
    RunOracle(&c);
    cases.push_back(c);
  }
  {
    AdaptiveCase c;
    c.name = "adaptive_n1024_log1_odd_zbin";
    c.adaptive = 1; c.n_coeffs = 1024; c.log_scale = 1;
    c.zbin[0] = 65; c.zbin[1] = 33; c.rnd[0] = 32; c.rnd[1] = 16;
    c.quant[0] = 10082; c.quant[1] = 10082;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 128; c.dequant[1] = 128;
    c.coeff = MakeCoeff(1024, 0x55556666u, 100000);
    c.scan = MakePermScan(1024, 373);
    RunOracle(&c);
    cases.push_back(c);
  }
  {
    AdaptiveCase c;
    c.name = "adaptive_n4096_log2_odd_zbin";
    c.adaptive = 1; c.n_coeffs = 4096; c.log_scale = 2;
    c.zbin[0] = 129; c.zbin[1] = 65; c.rnd[0] = 64; c.rnd[1] = 32;
    c.quant[0] = 8192; c.quant[1] = 8192;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 256; c.dequant[1] = 256;
    c.coeff = MakeCoeff(4096, 0x77778888u, 200000);
    c.scan = MakePermScan(4096, 373);
    RunOracle(&c);
    cases.push_back(c);
  }
  {
    AdaptiveCase c;
    c.name = "nonadaptive_n16_log1_odd_zbin";
    c.adaptive = 0; c.n_coeffs = 16; c.log_scale = 1;
    c.zbin[0] = 33; c.zbin[1] = 17; c.rnd[0] = 16; c.rnd[1] = 8;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.coeff = MakeCoeff(16, 0x9999AAAAu, 20000);
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  // Adaptive all-zero block: eob must be 0.
  {
    AdaptiveCase c;
    c.name = "adaptive_n16_zeros";
    c.adaptive = 1; c.n_coeffs = 16; c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 8; c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.coeff.assign(16, 0);
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  // Crafted to exercise the adaptive SKIP_EOB_FACTOR_ADJUST branch: the only
  // nonzero coefficient is at scan position 15 (rc=15, |c|=19), which is
  // outside the eob_factor=325 prescan window (512+79=591 < 19*32=608) but
  // inside the adjusted factor=525 window (512+131=643), and quantizes to
  // |q|=1. The adjustment must zero qcoeff/dqcoeff and set eob to 0.
  {
    AdaptiveCase c;
    c.name = "adaptive_n16_eob_adjust";
    c.adaptive = 1; c.n_coeffs = 16; c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 16; c.rnd[0] = 8; c.rnd[1] = 8;
    c.quant[0] = 4096; c.quant[1] = 4096;
    c.quant_shift[0] = 4096; c.quant_shift[1] = 4096;
    c.dequant[0] = 256; c.dequant[1] = 256;
    c.coeff.assign(16, 0);
    c.coeff[15] = 19;
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  return cases;
}

void EmitArray(std::ostringstream &out, size_t ci, const char *kind,
                const std::vector<int32_t> &v) {
  out << "inline constexpr int32_t kQACase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << v[i] << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<AdaptiveCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_quantize_adaptive_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Functions: avm_highbd_quantize_b_adaptive_c, "
         "avm_highbd_quantize_b_32x32_adaptive_c, "
         "avm_highbd_quantize_b_64x64_adaptive_c, avm_highbd_quantize_b_c "
         "(avm_dsp/quantize.c).\n";
  out << "// Expected values were computed by the pinned AVM static library "
         "(build/avm_ref/Release/avm.lib).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_QUANTIZE_ADAPTIVE_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_QUANTIZE_ADAPTIVE_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmQuantizeAdaptiveGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int adaptive;\n";
  out << "  int n_coeffs;\n";
  out << "  int log_scale;\n";
  out << "  int32_t zbin[2];\n";
  out << "  int32_t rnd[2];\n";
  out << "  int32_t quant[2];\n";
  out << "  int32_t quant_shift[2];\n";
  out << "  int32_t dequant[2];\n";
  out << "  const int32_t *coeff;\n";
  out << "  const int32_t *scan;\n";
  out << "  const int32_t *qcoeff;\n";
  out << "  const int32_t *dqcoeff;\n";
  out << "  uint16_t eob;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const AdaptiveCase &c = cases[ci];
    out << "// " << c.name << ": adaptive=" << c.adaptive << " n=" << c.n_coeffs
        << " log_scale=" << c.log_scale << " eob=" << c.eob << " coeff[0]="
        << c.coeff[0] << "\n";
    EmitArray(out, ci, "Coeff", c.coeff);
    EmitArray(out, ci, "Scan", c.scan);
    EmitArray(out, ci, "QCoeff", c.qcoeff);
    EmitArray(out, ci, "DQCoeff", c.dqcoeff);
    out << "\n";
  }
  out << "inline constexpr AvmQuantizeAdaptiveGoldenCase kQuantizeAdaptiveGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const AdaptiveCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.adaptive << ", " << c.n_coeffs
        << ", " << c.log_scale << ", {" << c.zbin[0] << ", " << c.zbin[1]
        << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {" << c.quant[0]
        << ", " << c.quant[1] << "}, {" << c.quant_shift[0] << ", "
        << c.quant_shift[1] << "}, {" << c.dequant[0] << ", " << c.dequant[1]
        << "}, kQACase" << ci << "Coeff, kQACase" << ci << "Scan, kQACase"
        << ci << "QCoeff, kQACase" << ci << "DQCoeff, " << c.eob << "},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmQuantizeAdaptiveGoldenCaseCount = "
      << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_QUANTIZE_ADAPTIVE_GOLDEN_H_\n";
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
  const std::vector<AdaptiveCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 adaptive quantize output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kQuantizeAdaptiveGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_quantize_adaptive_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
