// Golden generator for the AV2 IDTX (identity) transform family on Vulkan,
// covering all square and rectangular sizes with width and height in
// {4, 8, 16, 32} (TX_4X4 through TX_32X32).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   av2/encoder/hybrid_fwd_txfm.c:363/386/409/432
//     fwd_txfm_idtx_size4/8/16/32_c (scale 128/181/256/362)
//   av2/common/idct.c:207/225/243/261 inv_txfm_idtx_size4/8/16/32_c
//   av2/common/common_data.h fwd_tx_shift/inv_tx_shift for all 16 TX sizes
//     up to TX_32X32
// TX_64X64 has no IDTX kernel in AVM (fwd_transform_1d_c case 4 handles only
// DCT2).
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
void fwd_txfm_c(const int16_t *resi, int32_t *coeff, int diff_stride,
                 TxfmParam *txfm_param);
void inv_txfm_c(const int32_t *input, uint16_t *dest, int stride,
                 const TxfmParam *txfm_param);
}

namespace {

struct IdtxCase {
  std::string name;
  int width = 4;
  int height = 4;
  int stride = 5;
  int bit_depth = 8;
  std::vector<int16_t> input;    // height * stride
  std::vector<int32_t> fwd_expected; // width * height
  std::vector<int32_t> inv_input;    // width * height
  std::vector<uint16_t> before;  // height * stride
  std::vector<uint16_t> after;   // height * stride
};

TX_SIZE TxForRect(int w, int h) {
  if (w == 4 && h == 4) return TX_4X4;
  if (w == 8 && h == 8) return TX_8X8;
  if (w == 16 && h == 16) return TX_16X16;
  if (w == 32 && h == 32) return TX_32X32;
  if (w == 4 && h == 8) return TX_4X8;
  if (w == 8 && h == 4) return TX_8X4;
  if (w == 8 && h == 16) return TX_8X16;
  if (w == 16 && h == 8) return TX_16X8;
  if (w == 16 && h == 32) return TX_16X32;
  if (w == 32 && h == 16) return TX_32X16;
  if (w == 4 && h == 16) return TX_4X16;
  if (w == 16 && h == 4) return TX_16X4;
  if (w == 8 && h == 32) return TX_8X32;
  if (w == 32 && h == 8) return TX_32X8;
  if (w == 4 && h == 32) return TX_4X32;
  if (w == 32 && h == 4) return TX_32X4;
  return TX_INVALID;
}

uint32_t Next(uint32_t *state) {
  *state = (*state) * 1664525u + 1013904223u;
  return *state;
}

std::vector<IdtxCase> BuildCases() {
  struct Cfg { const char *name; int w, h, stride, bd; uint32_t seed; };
  const Cfg cfgs[] = {
      {"idtx_4x4_bd8", 4, 4, 5, 8, 0x10101010u},
      {"idtx_8x8_bd10", 8, 8, 9, 10, 0x20202020u},
      {"idtx_16x16_bd12", 16, 16, 17, 12, 0x30303030u},
      {"idtx_32x32_bd8", 32, 32, 33, 8, 0x40404040u},
      {"idtx_4x8_bd10", 4, 8, 6, 10, 0x50505050u},
      {"idtx_8x4_bd12", 8, 4, 11, 12, 0x60606060u},
      {"idtx_8x16_bd8", 8, 16, 11, 8, 0x70707070u},
      {"idtx_16x8_bd10", 16, 8, 19, 10, 0x80808080u},
      {"idtx_16x32_bd12", 16, 32, 19, 12, 0x90909090u},
      {"idtx_32x16_bd8", 32, 16, 36, 8, 0xa0a0a0a0u},
      {"idtx_4x16_bd10", 4, 16, 7, 10, 0xb0b0b0b0u},
      {"idtx_16x4_bd12", 16, 4, 19, 12, 0xc0c0c0c0u},
      {"idtx_8x32_bd8", 8, 32, 11, 8, 0xd0d0d0d0u},
      {"idtx_32x8_bd10", 32, 8, 36, 10, 0xe0e0e0e0u},
      {"idtx_4x32_bd12", 4, 32, 7, 12, 0xf0f0f0f0u},
      {"idtx_32x4_bd8", 32, 4, 36, 8, 0x0f0f0f0fu},
  };
  std::vector<IdtxCase> cases;
  for (const Cfg &cfg : cfgs) {
    IdtxCase c;
    c.name = cfg.name;
    c.width = cfg.w;
    c.height = cfg.h;
    c.stride = cfg.stride;
    c.bit_depth = cfg.bd;
    uint32_t state = cfg.seed;
    const int n = cfg.w * cfg.h;
    const int maxval = (1 << cfg.bd) - 1;
    c.input.resize(static_cast<size_t>(cfg.h) * cfg.stride);
    const int amp = 1 << (cfg.bd - 1);
    for (size_t i = 0; i < c.input.size(); ++i) {
      const uint32_t span = static_cast<uint32_t>(2 * amp + 1);
      c.input[i] = static_cast<int16_t>(static_cast<int>(Next(&state) % span) - amp);
    }
    c.fwd_expected.assign(static_cast<size_t>(n), 0);
    TxfmParam fp;
    std::memset(&fp, 0, sizeof(fp));
    fp.tx_type = IDTX;
    fp.tx_size = TxForRect(cfg.w, cfg.h);
    fp.lossless = 0;
    fp.use_ddt = 0;
    fp.bd = cfg.bd;
    fp.eob = n;
    fwd_txfm_c(c.input.data(), c.fwd_expected.data(), cfg.stride, &fp);

    c.inv_input.resize(static_cast<size_t>(n));
    const int inv_amp = 300 << (cfg.bd - 8);
    for (int i = 0; i < n; ++i) {
      const uint32_t span = static_cast<uint32_t>(2 * inv_amp + 1);
      c.inv_input[static_cast<size_t>(i)] = static_cast<int32_t>(Next(&state) % span) - inv_amp;
    }
    c.before.resize(static_cast<size_t>(cfg.h) * cfg.stride);
    for (size_t i = 0; i < c.before.size(); ++i) {
      c.before[i] = static_cast<uint16_t>(Next(&state) % (maxval + 1));
    }
    c.after = c.before;
    TxfmParam ip;
    std::memset(&ip, 0, sizeof(ip));
    ip.tx_type = IDTX;
    ip.tx_size = TxForRect(cfg.w, cfg.h);
    ip.lossless = 0;
    ip.bd = cfg.bd;
    ip.use_ddt = 0;
    ip.eob = n;
    inv_txfm_c(c.inv_input.data(), c.after.data(), cfg.stride, &ip);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kIdtxRectCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<IdtxCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_idtx_rect_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Functions: fwd_txfm_c/inv_txfm_c with tx_type=IDTX for "
         "all width/height combinations in {4,8,16,32}.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_IDTX_RECT_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_IDTX_RECT_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmIdtxRectGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int stride;\n  int bit_depth;\n";
  out << "  const int16_t *input;\n  const int32_t *fwd_expected;\n  const int32_t *inv_input;\n  const uint16_t *before;\n  const uint16_t *after;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const IdtxCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " stride=" << c.stride
        << " bd=" << c.bit_depth << " fwd[0]=" << c.fwd_expected[0]
        << " fwd[last]=" << c.fwd_expected.back() << " after[0]=" << c.after[0]
        << " after[last]=" << c.after.back() << "\n";
    EmitArray<int16_t>(out, "int16_t", ci, "Input", c.input);
    EmitArray<int32_t>(out, "int32_t", ci, "FwdExpected", c.fwd_expected);
    EmitArray<int32_t>(out, "int32_t", ci, "InvInput", c.inv_input);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Before", c.before);
    EmitArray<uint16_t>(out, "uint16_t", ci, "After", c.after);
    out << "\n";
  }
  out << "inline constexpr AvmIdtxRectGoldenCase kIdtxRectGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const IdtxCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.stride << ", " << c.bit_depth
        << ", kIdtxRectCase" << ci << "Input, kIdtxRectCase" << ci << "FwdExpected, kIdtxRectCase"
        << ci << "InvInput, kIdtxRectCase" << ci << "Before, kIdtxRectCase" << ci << "After},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmIdtxRectGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_IDTX_RECT_GOLDEN_H_\n";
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
  const std::vector<IdtxCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 IDTX output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kIdtxRectGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_idtx_rect_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
