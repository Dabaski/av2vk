// Golden generator for the 64x64 composed encode path (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   1. avm_highbd_dc_predictor_64x64_c   (avm_dsp/intrapred.c, square DC)
//   2. residual = src - pred (int16)
//   3. fwd_txfm_c             (av2/encoder/hybrid_fwd_txfm.c:948)
//   4. avm_highbd_quantize_b_c or _adaptive_c (avm_dsp/quantize.c), n=1024,
//      scan = default_scan_32x32 (av2/common/scan.c:829; TX_64X64 uses the TX_32X32 scan)
//   5. inv_txfm_c TX_64X64 DCT_DCT non-lossless add (av2/common/idct.c:643)
#include "avm_dsp/txfm_common.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
void avm_highbd_dc_predictor_64x64_c(uint16_t *dst, std::ptrdiff_t stride,
                                     const uint16_t *above,
                                     const uint16_t *left, int bd);
void fwd_txfm_c(const int16_t *resi, int32_t *coeff, int diff_stride, TxfmParam *txfm_param);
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

// AVM av2/common/scan.c:829 default_scan_64x64[1024]
const int16_t kScan64x64[1024] = {
    0, 32, 1, 64, 33, 2, 96, 65, 34, 3, 128, 97, 66, 35, 4, 160, 129, 98, 67, 36, 5, 192, 161, 130, 99, 68, 37, 6, 224, 193, 162, 131, 100, 69, 38, 7, 256, 225, 194, 163, 132, 101, 70, 39, 8, 288, 257, 226, 195, 164, 133, 102, 71, 40, 9, 320, 289, 258, 227, 196, 165, 134, 103, 72, 41, 10, 352, 321, 290, 259, 228, 197, 166, 135, 104, 73, 42, 11, 384, 353, 322, 291, 260, 229, 198, 167, 136, 105, 74, 43, 12, 416, 385, 354, 323, 292, 261, 230, 199, 168, 137, 106, 75, 44, 13, 448, 417, 386, 355, 324, 293, 262, 231, 200, 169, 138, 107, 76, 45, 14, 480, 449, 418, 387, 356, 325, 294, 263, 232, 201, 170, 139, 108, 77, 46, 15, 512, 481, 450, 419, 388, 357, 326, 295, 264, 233, 202, 171, 140, 109, 78, 47, 16, 544, 513, 482, 451, 420, 389, 358, 327, 296, 265, 234, 203, 172, 141, 110, 79, 48, 17, 576, 545, 514, 483, 452, 421, 390, 359, 328, 297, 266, 235, 204, 173, 142, 111, 80, 49, 18, 608, 577, 546, 515, 484, 453, 422, 391, 360, 329, 298, 267, 236, 205, 174, 143, 112, 81, 50, 19, 640, 609, 578, 547, 516, 485, 454, 423, 392, 361, 330, 299, 268, 237, 206, 175, 144, 113, 82, 51, 20, 672, 641, 610, 579, 548, 517, 486, 455, 424, 393, 362, 331, 300, 269, 238, 207, 176, 145, 114, 83, 52, 21, 704, 673, 642, 611, 580, 549, 518, 487, 456, 425, 394, 363, 332, 301, 270, 239, 208, 177, 146, 115, 84, 53, 22, 736, 705, 674, 643, 612, 581, 550, 519, 488, 457, 426, 395, 364, 333, 302, 271, 240, 209, 178, 147, 116, 85, 54, 23, 768, 737, 706, 675, 644, 613, 582, 551, 520, 489, 458, 427, 396, 365, 334, 303, 272, 241, 210, 179, 148, 117, 86, 55, 24, 800, 769, 738, 707, 676, 645, 614, 583, 552, 521, 490, 459, 428, 397, 366, 335, 304, 273, 242, 211, 180, 149, 118, 87, 56, 25, 832, 801, 770, 739, 708, 677, 646, 615, 584, 553, 522, 491, 460, 429, 398, 367, 336, 305, 274, 243, 212, 181, 150, 119, 88, 57, 26, 864, 833, 802, 771, 740, 709, 678, 647, 616, 585, 554, 523, 492, 461, 430, 399, 368, 337, 306, 275, 244, 213, 182, 151, 120, 89, 58, 27, 896, 865, 834, 803, 772, 741, 710, 679, 648, 617, 586, 555, 524, 493, 462, 431, 400, 369, 338, 307, 276, 245, 214, 183, 152, 121, 90, 59, 28, 928, 897, 866, 835, 804, 773, 742, 711, 680, 649, 618, 587, 556, 525, 494, 463, 432, 401, 370, 339, 308, 277, 246, 215, 184, 153, 122, 91, 60, 29, 960, 929, 898, 867, 836, 805, 774, 743, 712, 681, 650, 619, 588, 557, 526, 495, 464, 433, 402, 371, 340, 309, 278, 247, 216, 185, 154, 123, 92, 61, 30, 992, 961, 930, 899, 868, 837, 806, 775, 744, 713, 682, 651, 620, 589, 558, 527, 496, 465, 434, 403, 372, 341, 310, 279, 248, 217, 186, 155, 124, 93, 62, 31, 993, 962, 931, 900, 869, 838, 807, 776, 745, 714, 683, 652, 621, 590, 559, 528, 497, 466, 435, 404, 373, 342, 311, 280, 249, 218, 187, 156, 125, 94, 63, 994, 963, 932, 901, 870, 839, 808, 777, 746, 715, 684, 653, 622, 591, 560, 529, 498, 467, 436, 405, 374, 343, 312, 281, 250, 219, 188, 157, 126, 95, 995, 964, 933, 902, 871, 840, 809, 778, 747, 716, 685, 654, 623, 592, 561, 530, 499, 468, 437, 406, 375, 344, 313, 282, 251, 220, 189, 158, 127, 996, 965, 934, 903, 872, 841, 810, 779, 748, 717, 686, 655, 624, 593, 562, 531, 500, 469, 438, 407, 376, 345, 314, 283, 252, 221, 190, 159, 997, 966, 935, 904, 873, 842, 811, 780, 749, 718, 687, 656, 625, 594, 563, 532, 501, 470, 439, 408, 377, 346, 315, 284, 253, 222, 191, 998, 967, 936, 905, 874, 843, 812, 781, 750, 719, 688, 657, 626, 595, 564, 533, 502, 471, 440, 409, 378, 347, 316, 285, 254, 223, 999, 968, 937, 906, 875, 844, 813, 782, 751, 720, 689, 658, 627, 596, 565, 534, 503, 472, 441, 410, 379, 348, 317, 286, 255, 1000, 969, 938, 907, 876, 845, 814, 783, 752, 721, 690, 659, 628, 597, 566, 535, 504, 473, 442, 411, 380, 349, 318, 287, 1001, 970, 939, 908, 877, 846, 815, 784, 753, 722, 691, 660, 629, 598, 567, 536, 505, 474, 443, 412, 381, 350, 319, 1002, 971, 940, 909, 878, 847, 816, 785, 754, 723, 692, 661, 630, 599, 568, 537, 506, 475, 444, 413, 382, 351, 1003, 972, 941, 910, 879, 848, 817, 786, 755, 724, 693, 662, 631, 600, 569, 538, 507, 476, 445, 414, 383, 1004, 973, 942, 911, 880, 849, 818, 787, 756, 725, 694, 663, 632, 601, 570, 539, 508, 477, 446, 415, 1005, 974, 943, 912, 881, 850, 819, 788, 757, 726, 695, 664, 633, 602, 571, 540, 509, 478, 447, 1006, 975, 944, 913, 882, 851, 820, 789, 758, 727, 696, 665, 634, 603, 572, 541, 510, 479, 1007, 976, 945, 914, 883, 852, 821, 790, 759, 728, 697, 666, 635, 604, 573, 542, 511, 1008, 977, 946, 915, 884, 853, 822, 791, 760, 729, 698, 667, 636, 605, 574, 543, 1009, 978, 947, 916, 885, 854, 823, 792, 761, 730, 699, 668, 637, 606, 575, 1010, 979, 948, 917, 886, 855, 824, 793, 762, 731, 700, 669, 638, 607, 1011, 980, 949, 918, 887, 856, 825, 794, 763, 732, 701, 670, 639, 1012, 981, 950, 919, 888, 857, 826, 795, 764, 733, 702, 671, 1013, 982, 951, 920, 889, 858, 827, 796, 765, 734, 703, 1014, 983, 952, 921, 890, 859, 828, 797, 766, 735, 1015, 984, 953, 922, 891, 860, 829, 798, 767, 1016, 985, 954, 923, 892, 861, 830, 799, 1017, 986, 955, 924, 893, 862, 831, 1018, 987, 956, 925, 894, 863, 1019, 988, 957, 926, 895, 1020, 989, 958, 927, 1021, 990, 959, 1022, 991, 1023};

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
  std::vector<uint16_t> src;     // 4096
  std::vector<uint16_t> above;   // 64
  std::vector<uint16_t> left;    // 64
  std::vector<uint16_t> pred;    // 4096
  std::vector<int32_t> coeff;    // 1024 (packed low frequencies)
  std::vector<int32_t> qcoeff;   // 1024
  std::vector<int32_t> dqcoeff;  // 1024
  uint16_t eob = 0;
  std::vector<uint16_t> recon;   // 4096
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
    c.above.resize(64);
    c.left.resize(64);
    c.src.resize(4096);
    for (int i = 0; i < 64; ++i) {
      c.above[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      c.left[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
    }
    c.pred.assign(4096, 0);
    avm_highbd_dc_predictor_64x64_c(c.pred.data(), 64, c.above.data(), c.left.data(), cfg.bit_depth);
    if (cfg.kind == 0) {
      for (int i = 0; i < 4096; ++i) {
        c.src[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      }
    } else {
      c.src = c.pred;
    }
    std::vector<int16_t> residual(4096);
    for (int i = 0; i < 4096; ++i) {
      residual[static_cast<size_t>(i)] = static_cast<int16_t>(
          static_cast<int>(c.src[static_cast<size_t>(i)]) -
          static_cast<int>(c.pred[static_cast<size_t>(i)]));
    }
    c.coeff.assign(4096, 0);
    TxfmParam fp;
    std::memset(&fp, 0, sizeof(fp));
    fp.tx_type = DCT_DCT;
    fp.tx_size = TX_64X64;
    fp.lossless = 0;
    fp.use_ddt = 0;
    fp.eob = 1024;
    fwd_txfm_c(residual.data(), c.coeff.data(), 64, &fp);
    for (int i = 1024; i < 4096; ++i) {
      if (c.coeff[static_cast<size_t>(i)] != 0) {
        std::fprintf(stderr, "FAIL: nonzero TX_64X64 coefficient at %d\n", i);
        std::exit(1);
      }
    }
    c.coeff.resize(1024);
    c.qcoeff.assign(1024, 0);
    c.dqcoeff.assign(1024, 0);
    if (cfg.adaptive) {
      avm_highbd_quantize_b_adaptive_c(
          c.coeff.data(), 1024, cfg.zbin, cfg.rnd, cfg.quant, cfg.qshift,
          c.qcoeff.data(), c.dqcoeff.data(), cfg.dequant, &c.eob, kScan64x64, kScan64x64);
    } else {
      avm_highbd_quantize_b_c(c.coeff.data(), 1024, cfg.zbin, cfg.rnd, cfg.quant,
                                cfg.qshift, c.qcoeff.data(), c.dqcoeff.data(),
                                cfg.dequant, &c.eob, kScan64x64, kScan64x64,
                                cfg.log_scale);
    }
    c.recon = c.pred;
    TxfmParam p;
    std::memset(&p, 0, sizeof(p));
    p.tx_type = DCT_DCT;
    p.tx_size = TX_64X64;
    p.lossless = 0;
    p.bd = cfg.bit_depth;
    p.use_ddt = 0;
    p.eob = c.eob;
    inv_txfm_c(c.dqcoeff.data(), c.recon.data(), 64, &p);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlock64Case" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block64x64_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Composition: highbd DC 64x64 -> residual -> highbd FDCT64x64 -> "
         "quantize (non-adaptive/adaptive) -> inv_txfm TX_64X64 DCT_DCT add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK64X64_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK64X64_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kBlock64x64Scan[] = {";
  for (int i = 0; i < 1024; ++i) out << " " << kScan64x64[i] << ",";
  out << " };\n\n";
  out << "struct AvmBlock64x64GoldenCase {\n";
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
  out << "inline constexpr AvmBlock64x64GoldenCase kBlock64x64GoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.cfg.name << "\", " << c.cfg.bit_depth << ", "
        << c.cfg.log_scale << ", " << c.cfg.adaptive << ", {"
        << c.cfg.zbin[0] << ", " << c.cfg.zbin[1] << "}, {" << c.cfg.rnd[0]
        << ", " << c.cfg.rnd[1] << "}, {" << c.cfg.quant[0] << ", "
        << c.cfg.quant[1] << "}, {" << c.cfg.qshift[0] << ", "
        << c.cfg.qshift[1] << "}, {" << c.cfg.dequant[0] << ", "
        << c.cfg.dequant[1] << "}, kBlock64Case" << ci << "Src, kBlock64Case"
        << ci << "Above, kBlock64Case" << ci << "Left, kBlock64Case" << ci
        << "Pred, kBlock64Case" << ci << "Coeff, kBlock64Case" << ci
        << "QCoeff, kBlock64Case" << ci << "DQCoeff, " << c.eob
        << ", kBlock64Case" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlock64x64GoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK64X64_GOLDEN_H_\n";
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 64x64 block composition output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlock64x64GoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block64x64_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
