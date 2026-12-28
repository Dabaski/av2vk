// Golden generator for directional intra predictors z1/z2/z3, with and
// without the IDIF 4-tap interpolation filter.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d, av2/common/reconintra.c:
//   526 av2_highbd_dr_prediction_z1_c
//   566 av2_highbd_dr_prediction_z2_c
//   606 av2_highbd_dr_prediction_z3_c
//   639 av2_highbd_dr_prediction_z1_idif_c
//   693 av2_highbd_dr_prediction_z2_idif_c
//   758 av2_highbd_dr_prediction_z3_idif_c
// mrl_index is fixed at 0. The golden above/left buffers use the project edge
// layout: index 0 is the top-left sample, index 1+i is AVM's above[i]/left[i].
// Before calling AVM the generator supplies the same one-sample guard before
// top-left and the same end padding used by AVM highbd_dr_predictor_idif
// (reconintra.c:804-846).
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
void av2_highbd_dr_prediction_z1_c(uint16_t *dst, std::ptrdiff_t stride, int bw,
    int bh, const uint16_t *above, const uint16_t *left, int dx, int dy, int bd,
    int mrl_index);
void av2_highbd_dr_prediction_z2_c(uint16_t *dst, std::ptrdiff_t stride, int bw,
    int bh, const uint16_t *above, const uint16_t *left, int dx, int dy, int bd,
    int mrl_index);
void av2_highbd_dr_prediction_z3_c(uint16_t *dst, std::ptrdiff_t stride, int bw,
    int bh, const uint16_t *above, const uint16_t *left, int dx, int dy, int bd,
    int mrl_index);
void av2_highbd_dr_prediction_z1_idif_c(uint16_t *dst, std::ptrdiff_t stride,
    int bw, int bh, const uint16_t *above, const uint16_t *left, int dx, int dy,
    int bd, int mrl_index);
void av2_highbd_dr_prediction_z2_idif_c(uint16_t *dst, std::ptrdiff_t stride,
    int bw, int bh, const uint16_t *above, const uint16_t *left, int dx, int dy,
    int bd, int mrl_index);
void av2_highbd_dr_prediction_z3_idif_c(uint16_t *dst, std::ptrdiff_t stride,
    int bw, int bh, const uint16_t *above, const uint16_t *left, int dx, int dy,
    int bd, int mrl_index);
}

namespace {

struct DrCase {
  std::string name;
  int width = 0;
  int height = 0;
  int zone = 0;
  int idif = 0;
  int dx = 0;
  int dy = 0;
  int bit_depth = 8;
  std::vector<uint16_t> above;   // width + height + 3, project ext layout
  std::vector<uint16_t> left;    // width + height + 3, project ext layout
  std::vector<uint16_t> expected; // width * height
};

void FillEdge(std::vector<uint16_t> *edge, int seed, int maxval, int step) {
  for (size_t i = 0; i < edge->size(); ++i) {
    (*edge)[i] = static_cast<uint16_t>((seed + static_cast<int>(i) * step) % (maxval + 1));
  }
}

void RunOracle(DrCase *c) {
  const int w = c->width;
  const int h = c->height;
  const int max_base = w + h - 1;
  // AVM edge layout: guard before top-left, top-left at index 0, then above[0..].
  std::vector<uint16_t> avm_above(c->above.size() + 2, c->above[0]);
  std::vector<uint16_t> avm_left(c->left.size() + 2, c->left[0]);
  for (size_t i = 1; i < c->above.size(); ++i) avm_above[1 + i] = c->above[i];
  for (size_t i = 1; i < c->left.size(); ++i) avm_left[1 + i] = c->left[i];
  uint16_t *above = avm_above.data() + 2;  // above[-1] == top-left, above[-2] == top-left
  uint16_t *left = avm_left.data() + 2;
  // End padding applied by AVM's wrapper / highbd_dr_predictor_idif for
  // mrl_index = 0. Only the zone that reads each padded entry is padded.
  if (c->zone == 1) {
    above[max_base + 1] = above[max_base];
    above[max_base + 2] = above[max_base];
  } else if (c->zone == 2 && c->idif) {
    above[w] = above[w - 1];
    left[h] = left[h - 1];
  } else if (c->zone == 3) {
    left[max_base + 1] = left[max_base];
    left[max_base + 2] = left[max_base];
  }
  c->expected.assign(static_cast<size_t>(w) * h, 0);
  if (c->zone == 1) {
    if (c->idif) {
      av2_highbd_dr_prediction_z1_idif_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    } else {
      av2_highbd_dr_prediction_z1_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    }
  } else if (c->zone == 2) {
    if (c->idif) {
      av2_highbd_dr_prediction_z2_idif_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    } else {
      av2_highbd_dr_prediction_z2_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    }
  } else {
    if (c->idif) {
      av2_highbd_dr_prediction_z3_idif_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    } else {
      av2_highbd_dr_prediction_z3_c(c->expected.data(), w, w, h, above, left, c->dx, c->dy, c->bit_depth, 0);
    }
  }
}

std::vector<DrCase> BuildCases() {
  struct Cfg { const char *name; int w, h, zone, idif, dx, dy, bd, seed; };
  const Cfg cfgs[] = {
      {"z1_4x4_dx14_nonidif", 4, 4, 1, 0, 14, 1, 8, 11},
      {"z1_8x8_dx64_nonidif", 8, 8, 1, 0, 64, 1, 10, 23},
      {"z1_16x16_dx409_nonidif", 16, 16, 1, 0, 409, 1, 12, 37},
      {"z1_16x16_dx14_idif", 16, 16, 1, 1, 14, 1, 10, 41},
      {"z1_32x32_dx64_idif", 32, 32, 1, 1, 64, 1, 8, 53},
      {"z1_64x64_dx32_idif", 64, 64, 1, 1, 32, 1, 12, 59},
      {"z2_4x4_dx32_dy32_nonidif", 4, 4, 2, 0, 32, 32, 8, 61},
      {"z2_16x16_dx64_dy32_nonidif", 16, 16, 2, 0, 64, 32, 12, 67},
      {"z2_16x16_dx32_dy64_idif", 16, 16, 2, 1, 32, 64, 10, 71},
      {"z2_32x32_dx64_dy64_idif", 32, 32, 2, 1, 64, 64, 8, 73},
      {"z3_8x4_dy14_nonidif", 8, 4, 3, 0, 1, 14, 10, 79},
      {"z3_32x32_dy64_idif", 32, 32, 3, 1, 1, 64, 10, 83},
      {"z3_64x64_dy32_idif", 64, 64, 3, 1, 1, 32, 12, 89},
  };
  std::vector<DrCase> cases;
  for (const Cfg &cfg : cfgs) {
    DrCase c;
    c.name = cfg.name;
    c.width = cfg.w;
    c.height = cfg.h;
    c.zone = cfg.zone;
    c.idif = cfg.idif;
    c.dx = cfg.dx;
    c.dy = cfg.dy;
    c.bit_depth = cfg.bd;
    const int len = cfg.w + cfg.h + 3;
    const int maxval = (1 << cfg.bd) - 1;
    c.above.resize(static_cast<size_t>(len));
    c.left.resize(static_cast<size_t>(len));
    FillEdge(&c.above, cfg.seed, maxval, 13);
    FillEdge(&c.left, cfg.seed + 7, maxval, 29);
    RunOracle(&c);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kDrCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<DrCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_dr_prediction_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Functions: av2_highbd_dr_prediction_z1/z2/z3_c and _z1/z2/z3_idif_c "
         "(av2/common/reconintra.c), mrl_index=0.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_DR_PREDICTION_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_DR_PREDICTION_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmDrPredictionGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int zone;\n  int idif;\n  int dx;\n  int dy;\n  int bit_depth;\n";
  out << "  const uint16_t *above;\n  const uint16_t *left;\n  const uint16_t *expected;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const DrCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " zone=" << c.zone
        << " idif=" << c.idif << " dx=" << c.dx << " dy=" << c.dy << " bd=" << c.bit_depth
        << " expected[0]=" << c.expected[0] << " expected[last]=" << c.expected.back() << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Above", c.above);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Left", c.left);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Expected", c.expected);
    out << "\n";
  }
  out << "inline constexpr AvmDrPredictionGoldenCase kDrPredictionGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const DrCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.zone << ", "
        << c.idif << ", " << c.dx << ", " << c.dy << ", " << c.bit_depth << ", kDrCase" << ci
        << "Above, kDrCase" << ci << "Left, kDrCase" << ci << "Expected},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmDrPredictionGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_DR_PREDICTION_GOLDEN_H_\n";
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
  const std::vector<DrCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 directional predictor "
                "output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kDrPredictionGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_dr_prediction_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
