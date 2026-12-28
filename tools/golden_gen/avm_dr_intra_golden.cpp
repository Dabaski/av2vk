// Golden generator for the AVM high-level directional intra predictor:
// av2_build_intra_predictors_high_default (with edge filtering, corner filter,
// angle->dx/dy mapping and luma IDIF / chroma plain prediction).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   av2/common/reconintra.c:1420 av2_build_intra_predictors_high_default
//   av2/common/reconintra.c:998  intra_edge_filter_strength
//   av2/common/reconintra.c:997  av2_filter_intra_edge_high_c (public)
//   av2/common/reconintra.c:1020 filter_intra_edge_corner_high
//   av2/common/reconintra.c:1616 highbd_dr_predictor_idif (luma)
//   av2/common/reconintra.c:1620 highbd_dr_predictor (non-luma)
//   av2/common/reconintra.h:189/204 av2_get_dx/av2_get_dy
//   av2/common/reconintra.h:277 av2_dr_interp_filter[32][4]
//
// The golden above/left buffers use the project layout:
//   index 0 = top-left, index 1+i = AVM above[i]/left[i].
// Minimum buffer length is width + height + 3.
#include "av2/common/reconintra.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct DrIntraCase {
  std::string name;
  int width = 0;
  int height = 0;
  int angle = 90;
  int use_idif = 1;
  int disable_edge_filter = 0;
  int filter_type = 0;
  int bit_depth = 8;
  std::vector<uint16_t> above;    // width + height + 3
  std::vector<uint16_t> left;     // width + height + 3
  std::vector<uint16_t> expected; // width * height
};

TX_SIZE TxSizeFor(int w, int h) {
  if (w == 4 && h == 4) return TX_4X4;
  if (w == 8 && h == 8) return TX_8X8;
  if (w == 16 && h == 16) return TX_16X16;
  if (w == 32 && h == 32) return TX_32X32;
  return TX_64X64;
}

PREDICTION_MODE ModeForAngle(int angle) {
  if (angle == 90) return V_PRED;
  if (angle == 180) return H_PRED;
  if (angle < 90) return D45_PRED;
  if (angle < 180) return D135_PRED;
  return D203_PRED;
}

void RunOracle(DrIntraCase *c) {
  const int w = c->width;
  const int h = c->height;
  const int ref_stride = w + h + 2;
  const int ref_rows = h + w + 1;
  std::vector<uint16_t> buf(static_cast<size_t>(ref_stride) * ref_rows, 0);
  const int maxval = (1 << c->bit_depth) - 1;
  for (size_t i = 0; i < buf.size(); ++i) {
    buf[i] = static_cast<uint16_t>((37 + static_cast<int>(i) * 17) % (maxval + 1));
  }
  // Fill above row (row 0, cols 1..) and left column (col 0, rows 1..) from
  // the project-layout edge buffers; index 0 is top-left.
  for (size_t i = 0; i < c->above.size(); ++i) {
    buf[i] = c->above[i];  // row 0: col 0 = top-left, col 1+i = above[i]
  }
  for (size_t i = 1; i < c->left.size(); ++i) {
    const size_t row = static_cast<size_t>(i);
    if (row >= static_cast<size_t>(ref_rows)) break;
    buf[row * ref_stride] = c->left[i];  // col 0: row i = left[i-1]
  }
  const uint16_t *ref = buf.data() + ref_stride + 1;

  MB_MODE_INFO mbmi;
  std::memset(&mbmi, 0, sizeof(mbmi));
  mbmi.mode = ModeForAngle(c->angle);
  mbmi.use_intra_dip = 0;
  mbmi.multi_line_mrl = false;
  MB_MODE_INFO *mi_arr[1] = {&mbmi};
  MB_MODE_INFO smooth_mi;
  std::memset(&smooth_mi, 0, sizeof(smooth_mi));
  smooth_mi.mode = SMOOTH_PRED;
  smooth_mi.uv_mode = UV_SMOOTH_PRED;

  MACROBLOCKD xd;
  std::memset(&xd, 0, sizeof(xd));
  xd.mi = mi_arr;
  xd.bd = c->bit_depth;
  xd.tree_type = SHARED_PART;
  if (c->filter_type != 0) {
    xd.above_mbmi = &smooth_mi;
    xd.chroma_above_mbmi = &smooth_mi;
  }
  xd.left_mbmi = nullptr;
  xd.chroma_left_mbmi = nullptr;

  c->expected.assign(static_cast<size_t>(w) * h, 0);
  av2_build_intra_predictors_high_default(
      &xd, ref, ref_stride, c->expected.data(), w, ModeForAngle(c->angle),
      c->angle, 0, TxSizeFor(w, h), c->disable_edge_filter, w, h, h, w,
      c->use_idif ? 0 : 1, 0, nullptr, 0);
}

std::vector<DrIntraCase> BuildCases() {
  struct Cfg { const char *name; int w, h, angle, idif, disable, ftype, bd, seed; };
  const Cfg cfgs[] = {
      {"v_4x4_bd8_luma", 4, 4, 90, 1, 0, 0, 8, 101},
      {"h_8x8_bd10_chroma", 8, 8, 180, 0, 0, 0, 10, 103},
      {"z1_a30_4x4_bd8_luma", 4, 4, 30, 1, 0, 0, 8, 107},
      {"z1_a67_16x16_bd10_luma_smooth", 16, 16, 67, 1, 0, 1, 10, 109},
      {"z1_a45_32x32_bd12_chroma", 32, 32, 45, 0, 0, 0, 12, 113},
      {"z1_a14_64x64_bd12_luma_nofilter", 64, 64, 14, 1, 1, 0, 12, 127},
      {"z2_a113_8x8_bd10_luma", 8, 8, 113, 1, 0, 0, 10, 131},
      {"z2_a135_32x32_bd8_chroma_smooth", 32, 32, 135, 0, 0, 1, 8, 137},
      {"z2_a157_64x64_bd12_luma", 64, 64, 157, 1, 0, 0, 12, 139},
      {"z2_a100_16x16_bd10_luma_nofilter", 16, 16, 100, 1, 1, 0, 10, 149},
      {"z3_a203_4x4_bd8_luma", 4, 4, 203, 1, 0, 0, 8, 151},
      {"z3_a225_16x16_bd10_chroma_smooth", 16, 16, 225, 0, 0, 1, 10, 157},
      {"z3_a250_32x32_bd12_luma", 32, 32, 250, 1, 0, 0, 12, 163},
      {"z3_a260_64x64_bd10_luma_nofilter", 64, 64, 260, 1, 1, 0, 10, 167},
  };
  std::vector<DrIntraCase> cases;
  for (const Cfg &cfg : cfgs) {
    DrIntraCase c;
    c.name = cfg.name;
    c.width = cfg.w;
    c.height = cfg.h;
    c.angle = cfg.angle;
    c.use_idif = cfg.idif;
    c.disable_edge_filter = cfg.disable;
    c.filter_type = cfg.ftype;
    c.bit_depth = cfg.bd;
    const int len = cfg.w + cfg.h + 3;
    const int maxval = (1 << cfg.bd) - 1;
    c.above.resize(static_cast<size_t>(len));
    c.left.resize(static_cast<size_t>(len));
    for (int i = 0; i < len; ++i) {
      c.above[static_cast<size_t>(i)] =
          static_cast<uint16_t>((cfg.seed + i * 13) % (maxval + 1));
      c.left[static_cast<size_t>(i)] =
          static_cast<uint16_t>((cfg.seed + 7 + i * 29) % (maxval + 1));
    }
    // AVM shares one top-left sample between the above and left edges.
    c.left[0] = c.above[0];
    RunOracle(&c);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kDrIntraCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<DrIntraCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_dr_intra_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// High-level directional intra predictor with edge filtering from "
         "av2_build_intra_predictors_high_default (av2/common/reconintra.c:1420).\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_DR_INTRA_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_DR_INTRA_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmDrIntraGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int angle;\n  int use_idif;\n  int disable_edge_filter;\n  int filter_type;\n  int bit_depth;\n";
  out << "  const uint16_t *above;\n  const uint16_t *left;\n  const uint16_t *expected;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const DrIntraCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " angle=" << c.angle
        << " idif=" << c.use_idif << " disable_edge_filter=" << c.disable_edge_filter
        << " filter_type=" << c.filter_type << " bd=" << c.bit_depth
        << " expected[0]=" << c.expected[0] << " expected[last]=" << c.expected.back() << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Above", c.above);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Left", c.left);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Expected", c.expected);
    out << "\n";
  }
  out << "inline constexpr AvmDrIntraGoldenCase kDrIntraGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const DrIntraCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.angle << ", "
        << c.use_idif << ", " << c.disable_edge_filter << ", " << c.filter_type << ", "
        << c.bit_depth << ", kDrIntraCase" << ci << "Above, kDrIntraCase" << ci
        << "Left, kDrIntraCase" << ci << "Expected},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmDrIntraGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_DR_INTRA_GOLDEN_H_\n";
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
  av2_init_intra_predictors();
  const std::vector<DrIntraCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 filtered directional intra "
                "predictor output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kDrIntraGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_dr_intra_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
