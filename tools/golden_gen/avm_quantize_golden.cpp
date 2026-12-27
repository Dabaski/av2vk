// Golden generator for AVM high-bit-depth quantization on Vulkan.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   avm_dsp/quantize.c:204
//   void avm_highbd_quantize_b_c(const tran_low_t *coeff_ptr, intptr_t n_coeffs,
//       const int32_t *zbin_ptr, const int32_t *round_ptr,
//       const int32_t *quant_ptr, const int32_t *quant_shift_ptr,
//       tran_low_t *qcoeff_ptr, tran_low_t *dqcoeff_ptr,
//       const int32_t *dequant_ptr, uint16_t *eob_ptr,
//       const int16_t *scan, const int16_t *iscan, const int log_scale)
//   implemented by avm_highbd_quantize_b_helper_c (avm_dsp/quantize.c:108).
//
// Links build/avm_ref/Release/avm.lib and calls the real AVM function.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" void avm_highbd_quantize_b_c(
    const int32_t *coeff_ptr, intptr_t n_coeffs, const int32_t *zbin_ptr,
    const int32_t *round_ptr, const int32_t *quant_ptr,
    const int32_t *quant_shift_ptr, int32_t *qcoeff_ptr,
    int32_t *dqcoeff_ptr, const int32_t *dequant_ptr, uint16_t *eob_ptr,
    const int16_t *scan, const int16_t *iscan, const int log_scale);

namespace {

struct QuantCase {
  std::string name;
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
  for (int i = 0; i < n; ++i) {
    scan[static_cast<size_t>(i)] = static_cast<int32_t>((i * multiplier) % n);
  }
  return scan;
}

void RunOracle(QuantCase *c) {
  std::vector<int16_t> scan16(c->scan.begin(), c->scan.end());
  std::vector<int16_t> iscan16(c->scan.begin(), c->scan.end());
  c->qcoeff.assign(static_cast<size_t>(c->n_coeffs), 0);
  c->dqcoeff.assign(static_cast<size_t>(c->n_coeffs), 0);
  avm_highbd_quantize_b_c(c->coeff.data(), c->n_coeffs, c->zbin, c->rnd,
                            c->quant, c->quant_shift, c->qcoeff.data(),
                            c->dqcoeff.data(), c->dequant, &c->eob,
                            scan16.data(), iscan16.data(), c->log_scale);
}

std::vector<QuantCase> BuildCases() {
  std::vector<QuantCase> cases;
  // 4x4 default zigzag scan, non-zero coefficients, log_scale 0.
  {
    QuantCase c;
    c.name = "n16_log0_rand";
    c.n_coeffs = 16;
    c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 8;
    c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.coeff = MakeCoeff(16, 0x12345678u, 20000);
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  // 4x4 all-zero block: eob must be 0 and outputs all zero.
  {
    QuantCase c;
    c.name = "n16_log0_zeros";
    c.n_coeffs = 16;
    c.log_scale = 0;
    c.zbin[0] = 16; c.zbin[1] = 8;
    c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.coeff.assign(16, 0);
    c.scan = {0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15};
    RunOracle(&c);
    cases.push_back(c);
  }
  // 8x8, permuted scan, log_scale 0.
  {
    QuantCase c;
    c.name = "n64_log0_perm";
    c.n_coeffs = 64;
    c.log_scale = 0;
    c.zbin[0] = 32; c.zbin[1] = 16;
    c.rnd[0] = 16; c.rnd[1] = 8;
    c.quant[0] = 13107; c.quant[1] = 13107;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 64; c.dequant[1] = 64;
    c.coeff = MakeCoeff(64, 0x9e3779b9u, 50000);
    c.scan = MakePermScan(64, 13);
    RunOracle(&c);
    cases.push_back(c);
  }
  // 16x16, log_scale 1.
  {
    QuantCase c;
    c.name = "n256_log1_perm";
    c.n_coeffs = 256;
    c.log_scale = 1;
    c.zbin[0] = 64; c.zbin[1] = 32;
    c.rnd[0] = 32; c.rnd[1] = 16;
    c.quant[0] = 10082; c.quant[1] = 10082;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 128; c.dequant[1] = 128;
    c.coeff = MakeCoeff(256, 0xDEADBEEFu, 100000);
    c.scan = MakePermScan(256, 97);
    RunOracle(&c);
    cases.push_back(c);
  }
  // 32x32, log_scale 2.
  {
    QuantCase c;
    c.name = "n1024_log2_perm";
    c.n_coeffs = 1024;
    c.log_scale = 2;
    c.zbin[0] = 128; c.zbin[1] = 64;
    c.rnd[0] = 64; c.rnd[1] = 32;
    c.quant[0] = 8192; c.quant[1] = 8192;
    c.quant_shift[0] = 16384; c.quant_shift[1] = 16384;
    c.dequant[0] = 256; c.dequant[1] = 256;
    c.coeff = MakeCoeff(1024, 0xC0FFEEu, 200000);
    c.scan = MakePermScan(1024, 373);
    RunOracle(&c);
    cases.push_back(c);
  }
  return cases;
}

void EmitArray(std::ostringstream &out, const char *label, size_t ci,
                const char *kind, const std::vector<int32_t> &v) {
  out << "inline constexpr int32_t kQuantCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << v[i] << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
  (void)label;
}

std::string GenerateHeader(const std::vector<QuantCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_quantize_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Function: avm_highbd_quantize_b_c (avm_dsp/quantize.c:204) via "
         "avm_highbd_quantize_b_helper_c (:108).\n";
  out << "// Expected values were computed by the pinned AVM static library "
         "(build/avm_ref/Release/avm.lib).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_QUANTIZE_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_QUANTIZE_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmQuantizeGoldenCase {\n";
  out << "  const char *name;\n";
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
    const QuantCase &c = cases[ci];
    out << "// " << c.name << ": n=" << c.n_coeffs << " log_scale=" << c.log_scale
        << " eob=" << c.eob << "\n";
    EmitArray(out, c.name.c_str(), ci, "Coeff", c.coeff);
    EmitArray(out, c.name.c_str(), ci, "Scan", c.scan);
    EmitArray(out, c.name.c_str(), ci, "QCoeff", c.qcoeff);
    EmitArray(out, c.name.c_str(), ci, "DQCoeff", c.dqcoeff);
    out << "\n";
  }
  out << "inline constexpr AvmQuantizeGoldenCase kQuantizeGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const QuantCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.n_coeffs << ", " << c.log_scale
        << ", {" << c.zbin[0] << ", " << c.zbin[1] << "}, {" << c.rnd[0]
        << ", " << c.rnd[1] << "}, {" << c.quant[0] << ", " << c.quant[1]
        << "}, {" << c.quant_shift[0] << ", " << c.quant_shift[1] << "}, {"
        << c.dequant[0] << ", " << c.dequant[1] << "}, kQuantCase" << ci
        << "Coeff, kQuantCase" << ci << "Scan, kQuantCase" << ci
        << "QCoeff, kQuantCase" << ci << "DQCoeff, " << c.eob << "},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmQuantizeGoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_QUANTIZE_GOLDEN_H_\n";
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
  const std::vector<QuantCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 quantize output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kQuantizeGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_quantize_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
