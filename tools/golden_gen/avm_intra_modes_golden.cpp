// Golden generator for additional AV2 intra predictors on Vulkan.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   avm_dsp/intrapred.c:
//     highbd_paeth_predictor (:262)
//     highbd_smooth_predictor (:283)
//     highbd_smooth_v_predictor (:318)
//     highbd_smooth_h_predictor (:350)
//   macros at :802-860 generate
//     void avm_highbd_<type>_predictor_<W>x<H>_c(uint16_t *dst,
//         ptrdiff_t stride, const uint16_t *above, const uint16_t *left,
//         int bd)
//   for 25 sizes. These four predictors ignore bd (void)bd.
//   blk_size_log2[65] table at avm_dsp/intrapred.c:277.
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

#define AV2VK_AVM_DC_LIST(X) \
  X(4, 4)  X(8, 8)  X(16, 16) X(32, 32) X(64, 64) \
  X(4, 8)  X(8, 4)  X(8, 16)  X(16, 8)  X(16, 32) \
  X(32, 16) X(32, 64) X(64, 32) X(4, 16) X(16, 4) \
  X(8, 32) X(32, 8) X(16, 64) X(64, 16) X(4, 32) \
  X(32, 4) X(8, 64) X(64, 8)  X(4, 64) X(64, 4)

#define AV2VK_DECL_INTRA(w, h)                                            \
  extern "C" void avm_highbd_paeth_predictor_##w##x##h##_c(             \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);                                     \
  extern "C" void avm_highbd_smooth_predictor_##w##x##h##_c(            \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);                                     \
  extern "C" void avm_highbd_smooth_v_predictor_##w##x##h##_c(          \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);                                     \
  extern "C" void avm_highbd_smooth_h_predictor_##w##x##h##_c(          \
      uint16_t *dst, std::ptrdiff_t stride, const uint16_t *above,       \
      const uint16_t *left, int bd);
AV2VK_AVM_DC_LIST(AV2VK_DECL_INTRA)
#undef AV2VK_DECL_INTRA

using IntraFn = void (*)(uint16_t *, std::ptrdiff_t, const uint16_t *,
                           const uint16_t *, int);

struct IntraSpec {
  const char *name;
  int mode;  // 0=paeth, 1=smooth, 2=smooth_v, 3=smooth_h
  int width;
  int height;
  IntraFn fn;
};

struct IntraCase {
  std::string name;
  int mode = 0;
  int width = 0;
  int height = 0;
  int dst_stride = 0;
  uint32_t seed = 0;
  std::vector<uint16_t> expected;  // height * width active area
};

static uint16_t EdgeInput(uint32_t seed, int index) {
  uint32_t v = seed + static_cast<uint32_t>(index) * 2654435761u;
  v ^= v >> 15;
  v *= 2246822519u;
  v ^= v >> 13;
  return static_cast<uint16_t>(v % 4096u);
}

std::vector<IntraCase> BuildCases() {
  std::vector<IntraSpec> specs;
#define AV2VK_ADD_SPEC(w, h)                                              \
  specs.push_back({"paeth_" #w "x" #h, 0, w, h,                          \
                    avm_highbd_paeth_predictor_##w##x##h##_c});          \
  specs.push_back({"smooth_" #w "x" #h, 1, w, h,                         \
                    avm_highbd_smooth_predictor_##w##x##h##_c});         \
  specs.push_back({"smooth_v_" #w "x" #h, 2, w, h,                       \
                    avm_highbd_smooth_v_predictor_##w##x##h##_c});       \
  specs.push_back({"smooth_h_" #w "x" #h, 3, w, h,                      \
                    avm_highbd_smooth_h_predictor_##w##x##h##_c});
  AV2VK_AVM_DC_LIST(AV2VK_ADD_SPEC)
#undef AV2VK_ADD_SPEC

  std::vector<IntraCase> cases;
  uint32_t size_index = 0;
  int last_w = -1, last_h = -1;
  std::vector<uint16_t> above_ext, left_ext;
  for (const IntraSpec &spec : specs) {
    if (spec.width != last_w || spec.height != last_h) {
      const uint32_t seed = 0x2468ACE1u + size_index * 0x9e3779b9u;
      ++size_index;
      above_ext.assign(static_cast<size_t>(spec.width) + 2, 0);
      left_ext.assign(static_cast<size_t>(spec.height) + 2, 0);
      for (int i = 0; i < spec.width + 2; ++i) {
        above_ext[static_cast<size_t>(i)] = EdgeInput(seed, i);
      }
      for (int i = 0; i < spec.height + 2; ++i) {
        left_ext[static_cast<size_t>(i)] = EdgeInput(seed ^ 0xA5A5A5A5u, i);
      }
      last_w = spec.width;
      last_h = spec.height;
      // Remember the seed for the cases of this size via a static map below.
    }
    // Recompute this size's seed deterministically from its position in the list.
    const uint32_t seed = 0x2468ACE1u + (size_index - 1) * 0x9e3779b9u;
    IntraCase c;
    c.name = spec.name;
    c.mode = spec.mode;
    c.width = spec.width;
    c.height = spec.height;
    c.dst_stride = spec.width + 3;
    c.seed = seed;
    std::vector<uint16_t> dst(
        static_cast<size_t>(c.height) * c.dst_stride, 0xBEEFu);
    spec.fn(dst.data(), c.dst_stride, above_ext.data() + 1, left_ext.data() + 1,
            12);
    c.expected.resize(static_cast<size_t>(c.height) * c.width);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.expected[static_cast<size_t>(y) * c.width + x] =
            dst[static_cast<size_t>(y) * c.dst_stride + x];
      }
    }
    cases.push_back(c);
  }
  return cases;
}

std::string GenerateHeader(const std::vector<IntraCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_intra_modes_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Functions: avm_highbd_paeth_predictor_<W>x<H>_c, "
         "avm_highbd_smooth_predictor_<W>x<H>_c, "
         "avm_highbd_smooth_v_predictor_<W>x<H>_c, "
         "avm_highbd_smooth_h_predictor_<W>x<H>_c (avm_dsp/intrapred.c).\n";
  out << "// Edge layout: above_ext[0]=above[-1] (top-left), "
         "above_ext[1..W]=above, above_ext[W+1]=above[W] (top-right); "
         "left_ext[0]=left[-1], left_ext[1..H]=left, left_ext[H+1]=left[H] "
         "(bottom-left).\n";
  out << "// Expected values were computed by the pinned AVM static library "
         "(build/avm_ref/Release/avm.lib).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_INTRA_MODES_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_INTRA_MODES_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmIntraModeGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int mode;\n";
  out << "  int width;\n";
  out << "  int height;\n";
  out << "  int dst_stride;\n";
  out << "  uint32_t seed;\n";
  out << "  const uint16_t *expected;\n";
  out << "};\n\n";
  out << "inline uint16_t AvmIntraEdgeInput(uint32_t seed, int index) {\n";
  out << "  uint32_t v = seed + static_cast<uint32_t>(index) * 2654435761u;\n";
  out << "  v ^= v >> 15;\n";
  out << "  v *= 2246822519u;\n";
  out << "  v ^= v >> 13;\n";
  out << "  return static_cast<uint16_t>(v % 4096u);\n";
  out << "}\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const IntraCase &c = cases[ci];
    out << "// " << c.name << " mode=" << c.mode << " " << c.width << "x"
        << c.height << " stride=" << c.dst_stride << "\n";
    out << "inline constexpr uint16_t kIntraModeCase" << ci << "Expected[] = {";
    for (size_t i = 0; i < c.expected.size(); ++i) {
      out << " " << c.expected[i] << ",";
      if (i % 16 == 15) out << "\n   ";
    }
    out << " };\n\n";
  }
  out << "inline constexpr AvmIntraModeGoldenCase kIntraModeGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const IntraCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.mode << ", " << c.width << ", "
        << c.height << ", " << c.dst_stride << ", " << c.seed
        << "u, kIntraModeCase" << ci << "Expected},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmIntraModeGoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_INTRA_MODES_GOLDEN_H_\n";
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
  const std::vector<IntraCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 intra predictor output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kIntraModeGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_intra_modes_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
