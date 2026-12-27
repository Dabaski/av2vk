// Golden generator for AVM's availability-aware DC intra predictors:
//   avm_highbd_dc_128_predictor_<W>x<H>_c   (avm_dsp/intrapred.c:382)
//   avm_highbd_dc_left_predictor_<W>x<H>_c  (avm_dsp/intrapred.c:396)
//   avm_highbd_dc_top_predictor_<W>x<H>_c   (avm_dsp/intrapred.c:410)
// Generated for all 25 sizes by intra_pred_allsizes at avm_dsp/intrapred.c:802+.
// Used by reconintra.c:dc_pred_high[have_left][have_top] (:340-343), with
// dc_pred_high[0][0] = highbd_dc_128, [0][1] = dc_top, [1][0] = dc_left.
//
// Each output is constant over the active block, so the golden stores one
// expected scalar per case.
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

#define AV2VK_DC_SIZES(X) \
  X(4, 4)  X(8, 8)  X(16, 16) X(32, 32) X(64, 64) \
  X(4, 8)  X(8, 4)  X(8, 16)  X(16, 8)  X(16, 32) \
  X(32, 16) X(32, 64) X(64, 32) X(4, 16) X(16, 4) \
  X(8, 32) X(32, 8) X(16, 64) X(64, 16) X(4, 32) \
  X(32, 4) X(8, 64) X(64, 8)  X(4, 64) X(64, 4)

#define AV2VK_DECL_DCEDGE(w, h)                                            \
  extern "C" void avm_highbd_dc_128_predictor_##w##x##h##_c(            \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);                                     \
  extern "C" void avm_highbd_dc_left_predictor_##w##x##h##_c(           \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);                                     \
  extern "C" void avm_highbd_dc_top_predictor_##w##x##h##_c(            \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);
AV2VK_DC_SIZES(AV2VK_DECL_DCEDGE)
#undef AV2VK_DECL_DCEDGE

using DcFn = void (*)(uint16_t *, std::ptrdiff_t, const uint16_t *,
                        const uint16_t *, int);

struct EdgeSpec {
  const char *name;
  int mode;  // 4=dc_128, 5=dc_left, 6=dc_top
  int width;
  int height;
  DcFn fn;
};

struct EdgeCase {
  std::string name;
  int mode = 0;
  int bit_depth = 12;
  int width = 0;
  int height = 0;
  int stride = 0;
  uint32_t seed = 0;
  uint16_t expected = 0;
};

static uint16_t EdgeInput(uint32_t seed, int index) {
  uint32_t v = seed + static_cast<uint32_t>(index) * 2654435761u;
  v ^= v >> 15;
  v *= 2246822519u;
  v ^= v >> 13;
  return static_cast<uint16_t>(v % 4096u);
}

std::vector<EdgeCase> BuildCases() {
  std::vector<EdgeSpec> specs;
#define AV2VK_ADD_EDGE(w, h)                                              \
  specs.push_back({"dc_128_" #w "x" #h, 4, w, h,                        \
                    avm_highbd_dc_128_predictor_##w##x##h##_c});        \
  specs.push_back({"dc_left_" #w "x" #h, 5, w, h,                       \
                    avm_highbd_dc_left_predictor_##w##x##h##_c});       \
  specs.push_back({"dc_top_" #w "x" #h, 6, w, h,                        \
                    avm_highbd_dc_top_predictor_##w##x##h##_c});
  AV2VK_DC_SIZES(AV2VK_ADD_EDGE)
#undef AV2VK_ADD_EDGE

  std::vector<EdgeCase> cases;
  uint32_t size_index = 0;
  for (size_t si = 0; si < specs.size(); si += 3) {
    const EdgeSpec &spec128 = specs[si];
    const uint32_t seed = 0x13579BDFu + size_index * 0x9e3779b9u;
    ++size_index;
    std::vector<uint16_t> above_ext(static_cast<size_t>(spec128.width) + 2);
    std::vector<uint16_t> left_ext(static_cast<size_t>(spec128.height) + 2);
    for (int i = 0; i < spec128.width + 2; ++i) {
      above_ext[static_cast<size_t>(i)] = EdgeInput(seed, i);
    }
    for (int i = 0; i < spec128.height + 2; ++i) {
      left_ext[static_cast<size_t>(i)] = EdgeInput(seed ^ 0xA5A5A5A5u, i);
    }
    for (size_t k = 0; k < 3; ++k) {
      const EdgeSpec &spec = specs[si + k];
      const int bd_list[3] = {8, 10, 12};
      const int n_bd = (spec.mode == 4) ? 3 : 1;
      for (int bi = 0; bi < n_bd; ++bi) {
        const int bd = n_bd == 3 ? bd_list[bi] : 12;
        EdgeCase c;
        c.name = std::string(spec.name) + "_bd" + std::to_string(bd);
        c.mode = spec.mode;
        c.bit_depth = bd;
        c.width = spec.width;
        c.height = spec.height;
        c.stride = spec.width + 3;
        c.seed = seed;
        std::vector<uint16_t> dst(
            static_cast<size_t>(c.height) * c.stride, 0xBEEFu);
        spec.fn(dst.data(), c.stride, above_ext.data() + 1, left_ext.data() + 1,
                 bd);
        const uint16_t expected =
            dst[static_cast<size_t>(c.height / 2) * c.stride + c.width / 2];
        for (int y = 0; y < c.height; ++y) {
          for (int x = 0; x < c.width; ++x) {
            if (dst[static_cast<size_t>(y) * c.stride + x] != expected) {
              std::fprintf(stderr, "oracle output not constant for %s\n",
                           c.name.c_str());
              std::exit(3);
            }
          }
          for (int x = c.width; x < c.stride; ++x) {
            if (dst[static_cast<size_t>(y) * c.stride + x] != 0xBEEFu) {
              std::fprintf(stderr, "oracle wrote padding for %s\n", c.name.c_str());
              std::exit(3);
            }
          }
        }
        c.expected = expected;
        cases.push_back(c);
      }
    }
  }
  return cases;
}

std::string GenerateHeader(const std::vector<EdgeCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_dc_edge_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Functions: avm_highbd_dc_128_predictor / _dc_left_predictor / "
         "_dc_top_predictor (avm_dsp/intrapred.c:382-428).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_DC_EDGE_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_DC_EDGE_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmDcEdgeGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int mode;\n";
  out << "  int bit_depth;\n";
  out << "  int width;\n";
  out << "  int height;\n";
  out << "  int stride;\n";
  out << "  uint32_t seed;\n";
  out << "  uint16_t expected;\n";
  out << "};\n\n";
  out << "inline uint16_t AvmDcEdgeInput(uint32_t seed, int index) {\n";
  out << "  uint32_t v = seed + static_cast<uint32_t>(index) * 2654435761u;\n";
  out << "  v ^= v >> 15;\n";
  out << "  v *= 2246822519u;\n";
  out << "  v ^= v >> 13;\n";
  out << "  return static_cast<uint16_t>(v % 4096u);\n";
  out << "}\n\n";
  out << "inline constexpr AvmDcEdgeGoldenCase kDcEdgeGoldenCases[] = {\n";
  for (const EdgeCase &c : cases) {
    out << "    {\"" << c.name << "\", " << c.mode << ", " << c.bit_depth
        << ", " << c.width << ", " << c.height << ", " << c.stride << ", "
        << c.seed << "u, " << c.expected << "},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmDcEdgeGoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_DC_EDGE_GOLDEN_H_\n";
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

int main(int argc, char **argv) {
  const std::vector<EdgeCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 DC edge predictor output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kDcEdgeGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_dc_edge_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
