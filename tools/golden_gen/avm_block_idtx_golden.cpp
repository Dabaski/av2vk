// Golden generator for the composed IDTX block encode paths (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   1. avm_highbd_dc_predictor_<N>x<N>_c (avm_dsp/intrapred.c, square DC)
//   2. residual = src - pred (int16)
//   3. fwd_txfm_c TX_NxN IDTX (hybrid_fwd_txfm.c fwd_txfm_idtx_size4/8/16/32_c)
//   4. avm_highbd_quantize_b_c or _adaptive_c with AVM default scans
//   5. inv_txfm_c TX_NxN IDTX non-lossless add (av2/common/idct.c)
#include "avm_dsp/txfm_common.h"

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
void avm_highbd_dc_predictor_4x4_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_32x32_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void fwd_txfm_c(const int16_t *resi, int32_t *coeff, int diff_stride,
                 TxfmParam *txfm_param);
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

const int16_t kScan4[16] = {
    0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 13, 10, 7, 14, 11, 15,
};
const int16_t kScan8[64] = {
    0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 32, 25, 18, 11, 4, 40, 33, 26, 19, 12, 5, 48, 41, 34,
    27, 20, 13, 6, 56, 49, 42, 35, 28, 21, 14, 7, 57, 50, 43, 36, 29, 22, 15, 58, 51, 44, 37, 30,
    23, 59, 52, 45, 38, 31, 60, 53, 46, 39, 61, 54, 47, 62, 55, 63,
};
const int16_t kScan16[256] = {
    0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80, 65, 50, 35, 20, 5, 96, 81, 66,
    51, 36, 21, 6, 112, 97, 82, 67, 52, 37, 22, 7, 128, 113, 98, 83, 68, 53, 38, 23, 8, 144, 129, 114,
    99, 84, 69, 54, 39, 24, 9, 160, 145, 130, 115, 100, 85, 70, 55, 40, 25, 10, 176, 161, 146, 131, 116, 101,
    86, 71, 56, 41, 26, 11, 192, 177, 162, 147, 132, 117, 102, 87, 72, 57, 42, 27, 12, 208, 193, 178, 163, 148,
    133, 118, 103, 88, 73, 58, 43, 28, 13, 224, 209, 194, 179, 164, 149, 134, 119, 104, 89, 74, 59, 44, 29, 14,
    240, 225, 210, 195, 180, 165, 150, 135, 120, 105, 90, 75, 60, 45, 30, 15, 241, 226, 211, 196, 181, 166, 151, 136,
    121, 106, 91, 76, 61, 46, 31, 242, 227, 212, 197, 182, 167, 152, 137, 122, 107, 92, 77, 62, 47, 243, 228, 213,
    198, 183, 168, 153, 138, 123, 108, 93, 78, 63, 244, 229, 214, 199, 184, 169, 154, 139, 124, 109, 94, 79, 245, 230,
    215, 200, 185, 170, 155, 140, 125, 110, 95, 246, 231, 216, 201, 186, 171, 156, 141, 126, 111, 247, 232, 217, 202, 187,
    172, 157, 142, 127, 248, 233, 218, 203, 188, 173, 158, 143, 249, 234, 219, 204, 189, 174, 159, 250, 235, 220, 205, 190,
    175, 251, 236, 221, 206, 191, 252, 237, 222, 207, 253, 238, 223, 254, 239, 255,
};
const int16_t kScan32[1024] = {
    0, 32, 1, 64, 33, 2, 96, 65, 34, 3, 128, 97, 66, 35, 4, 160, 129, 98, 67, 36, 5, 192, 161, 130,
    99, 68, 37, 6, 224, 193, 162, 131, 100, 69, 38, 7, 256, 225, 194, 163, 132, 101, 70, 39, 8, 288, 257, 226,
    195, 164, 133, 102, 71, 40, 9, 320, 289, 258, 227, 196, 165, 134, 103, 72, 41, 10, 352, 321, 290, 259, 228, 197,
    166, 135, 104, 73, 42, 11, 384, 353, 322, 291, 260, 229, 198, 167, 136, 105, 74, 43, 12, 416, 385, 354, 323, 292,
    261, 230, 199, 168, 137, 106, 75, 44, 13, 448, 417, 386, 355, 324, 293, 262, 231, 200, 169, 138, 107, 76, 45, 14,
    480, 449, 418, 387, 356, 325, 294, 263, 232, 201, 170, 139, 108, 77, 46, 15, 512, 481, 450, 419, 388, 357, 326, 295,
    264, 233, 202, 171, 140, 109, 78, 47, 16, 544, 513, 482, 451, 420, 389, 358, 327, 296, 265, 234, 203, 172, 141, 110,
    79, 48, 17, 576, 545, 514, 483, 452, 421, 390, 359, 328, 297, 266, 235, 204, 173, 142, 111, 80, 49, 18, 608, 577,
    546, 515, 484, 453, 422, 391, 360, 329, 298, 267, 236, 205, 174, 143, 112, 81, 50, 19, 640, 609, 578, 547, 516, 485,
    454, 423, 392, 361, 330, 299, 268, 237, 206, 175, 144, 113, 82, 51, 20, 672, 641, 610, 579, 548, 517, 486, 455, 424,
    393, 362, 331, 300, 269, 238, 207, 176, 145, 114, 83, 52, 21, 704, 673, 642, 611, 580, 549, 518, 487, 456, 425, 394,
    363, 332, 301, 270, 239, 208, 177, 146, 115, 84, 53, 22, 736, 705, 674, 643, 612, 581, 550, 519, 488, 457, 426, 395,
    364, 333, 302, 271, 240, 209, 178, 147, 116, 85, 54, 23, 768, 737, 706, 675, 644, 613, 582, 551, 520, 489, 458, 427,
    396, 365, 334, 303, 272, 241, 210, 179, 148, 117, 86, 55, 24, 800, 769, 738, 707, 676, 645, 614, 583, 552, 521, 490,
    459, 428, 397, 366, 335, 304, 273, 242, 211, 180, 149, 118, 87, 56, 25, 832, 801, 770, 739, 708, 677, 646, 615, 584,
    553, 522, 491, 460, 429, 398, 367, 336, 305, 274, 243, 212, 181, 150, 119, 88, 57, 26, 864, 833, 802, 771, 740, 709,
    678, 647, 616, 585, 554, 523, 492, 461, 430, 399, 368, 337, 306, 275, 244, 213, 182, 151, 120, 89, 58, 27, 896, 865,
    834, 803, 772, 741, 710, 679, 648, 617, 586, 555, 524, 493, 462, 431, 400, 369, 338, 307, 276, 245, 214, 183, 152, 121,
    90, 59, 28, 928, 897, 866, 835, 804, 773, 742, 711, 680, 649, 618, 587, 556, 525, 494, 463, 432, 401, 370, 339, 308,
    277, 246, 215, 184, 153, 122, 91, 60, 29, 960, 929, 898, 867, 836, 805, 774, 743, 712, 681, 650, 619, 588, 557, 526,
    495, 464, 433, 402, 371, 340, 309, 278, 247, 216, 185, 154, 123, 92, 61, 30, 992, 961, 930, 899, 868, 837, 806, 775,
    744, 713, 682, 651, 620, 589, 558, 527, 496, 465, 434, 403, 372, 341, 310, 279, 248, 217, 186, 155, 124, 93, 62, 31,
    993, 962, 931, 900, 869, 838, 807, 776, 745, 714, 683, 652, 621, 590, 559, 528, 497, 466, 435, 404, 373, 342, 311, 280,
    249, 218, 187, 156, 125, 94, 63, 994, 963, 932, 901, 870, 839, 808, 777, 746, 715, 684, 653, 622, 591, 560, 529, 498,
    467, 436, 405, 374, 343, 312, 281, 250, 219, 188, 157, 126, 95, 995, 964, 933, 902, 871, 840, 809, 778, 747, 716, 685,
    654, 623, 592, 561, 530, 499, 468, 437, 406, 375, 344, 313, 282, 251, 220, 189, 158, 127, 996, 965, 934, 903, 872, 841,
    810, 779, 748, 717, 686, 655, 624, 593, 562, 531, 500, 469, 438, 407, 376, 345, 314, 283, 252, 221, 190, 159, 997, 966,
    935, 904, 873, 842, 811, 780, 749, 718, 687, 656, 625, 594, 563, 532, 501, 470, 439, 408, 377, 346, 315, 284, 253, 222,
    191, 998, 967, 936, 905, 874, 843, 812, 781, 750, 719, 688, 657, 626, 595, 564, 533, 502, 471, 440, 409, 378, 347, 316,
    285, 254, 223, 999, 968, 937, 906, 875, 844, 813, 782, 751, 720, 689, 658, 627, 596, 565, 534, 503, 472, 441, 410, 379,
    348, 317, 286, 255, 1000, 969, 938, 907, 876, 845, 814, 783, 752, 721, 690, 659, 628, 597, 566, 535, 504, 473, 442, 411,
    380, 349, 318, 287, 1001, 970, 939, 908, 877, 846, 815, 784, 753, 722, 691, 660, 629, 598, 567, 536, 505, 474, 443, 412,
    381, 350, 319, 1002, 971, 940, 909, 878, 847, 816, 785, 754, 723, 692, 661, 630, 599, 568, 537, 506, 475, 444, 413, 382,
    351, 1003, 972, 941, 910, 879, 848, 817, 786, 755, 724, 693, 662, 631, 600, 569, 538, 507, 476, 445, 414, 383, 1004, 973,
    942, 911, 880, 849, 818, 787, 756, 725, 694, 663, 632, 601, 570, 539, 508, 477, 446, 415, 1005, 974, 943, 912, 881, 850,
    819, 788, 757, 726, 695, 664, 633, 602, 571, 540, 509, 478, 447, 1006, 975, 944, 913, 882, 851, 820, 789, 758, 727, 696,
    665, 634, 603, 572, 541, 510, 479, 1007, 976, 945, 914, 883, 852, 821, 790, 759, 728, 697, 666, 635, 604, 573, 542, 511,
    1008, 977, 946, 915, 884, 853, 822, 791, 760, 729, 698, 667, 636, 605, 574, 543, 1009, 978, 947, 916, 885, 854, 823, 792,
    761, 730, 699, 668, 637, 606, 575, 1010, 979, 948, 917, 886, 855, 824, 793, 762, 731, 700, 669, 638, 607, 1011, 980, 949,
    918, 887, 856, 825, 794, 763, 732, 701, 670, 639, 1012, 981, 950, 919, 888, 857, 826, 795, 764, 733, 702, 671, 1013, 982,
    951, 920, 889, 858, 827, 796, 765, 734, 703, 1014, 983, 952, 921, 890, 859, 828, 797, 766, 735, 1015, 984, 953, 922, 891,
    860, 829, 798, 767, 1016, 985, 954, 923, 892, 861, 830, 799, 1017, 986, 955, 924, 893, 862, 831, 1018, 987, 956, 925, 894,
    863, 1019, 988, 957, 926, 895, 1020, 989, 958, 927, 1021, 990, 959, 1022, 991, 1023,
};

const int16_t *ScanFor(int n) {
  if (n == 4) return kScan4;
  if (n == 8) return kScan8;
  if (n == 16) return kScan16;
  return kScan32;
}

TX_SIZE TxFor(int n) {
  if (n == 4) return TX_4X4;
  if (n == 8) return TX_8X8;
  if (n == 16) return TX_16X16;
  return TX_32X32;
}

struct GoldenCase {
  std::string name;
  int size = 0;
  int bit_depth = 8;
  int log_scale = 0;
  int adaptive = 0;
  int32_t zbin[2] = {0, 0};
  int32_t rnd[2] = {0, 0};
  int32_t quant[2] = {0, 0};
  int32_t qshift[2] = {0, 0};
  int32_t dequant[2] = {0, 0};
  std::vector<uint16_t> src;
  std::vector<uint16_t> above;
  std::vector<uint16_t> left;
  std::vector<uint16_t> pred;
  std::vector<int32_t> coeff;
  std::vector<int32_t> qcoeff;
  std::vector<int32_t> dqcoeff;
  uint16_t eob = 0;
  std::vector<uint16_t> recon;
};

uint32_t Next(uint32_t *state) {
  *state = (*state) * 1664525u + 1013904223u;
  return *state;
}

void RunCase(GoldenCase *c) {
  const int n = c->size;
  const int area = n * n;
  const uint32_t maxval = (1u << c->bit_depth) - 1u;
  c->pred.assign(static_cast<size_t>(area), 0);
  if (n == 4) {
    avm_highbd_dc_predictor_4x4_c(c->pred.data(), 4, c->above.data(), c->left.data(), c->bit_depth);
  } else if (n == 8) {
    avm_highbd_dc_predictor_8x8_c(c->pred.data(), 8, c->above.data(), c->left.data(), c->bit_depth);
  } else if (n == 16) {
    avm_highbd_dc_predictor_16x16_c(c->pred.data(), 16, c->above.data(), c->left.data(), c->bit_depth);
  } else {
    avm_highbd_dc_predictor_32x32_c(c->pred.data(), 32, c->above.data(), c->left.data(), c->bit_depth);
  }
  std::vector<int16_t> residual(static_cast<size_t>(area));
  for (int i = 0; i < area; ++i) {
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(
        static_cast<int>(c->src[static_cast<size_t>(i)]) - static_cast<int>(c->pred[static_cast<size_t>(i)]));
  }
  c->coeff.assign(static_cast<size_t>(area), 0);
  TxfmParam fp;
  std::memset(&fp, 0, sizeof(fp));
  fp.tx_type = IDTX;
  fp.tx_size = TxFor(n);
  fp.lossless = 0;
  fp.use_ddt = 0;
  fp.bd = c->bit_depth;
  fp.eob = area;
  fwd_txfm_c(residual.data(), c->coeff.data(), n, &fp);

  const int16_t *scan = ScanFor(n);
  c->qcoeff.assign(static_cast<size_t>(area), 0);
  c->dqcoeff.assign(static_cast<size_t>(area), 0);
  if (c->adaptive) {
    avm_highbd_quantize_b_adaptive_c(c->coeff.data(), area, c->zbin, c->rnd,
                                      c->quant, c->qshift, c->qcoeff.data(),
                                      c->dqcoeff.data(), c->dequant, &c->eob,
                                      scan, scan);
  } else {
    avm_highbd_quantize_b_c(c->coeff.data(), area, c->zbin, c->rnd, c->quant,
                             c->qshift, c->qcoeff.data(), c->dqcoeff.data(),
                             c->dequant, &c->eob, scan, scan, c->log_scale);
  }
  c->recon = c->pred;
  TxfmParam ip;
  std::memset(&ip, 0, sizeof(ip));
  ip.tx_type = IDTX;
  ip.tx_size = TxFor(n);
  ip.lossless = 0;
  ip.bd = c->bit_depth;
  ip.use_ddt = 0;
  ip.eob = c->eob;
  inv_txfm_c(c->dqcoeff.data(), c->recon.data(), n, &ip);
  (void)maxval;
}

std::vector<GoldenCase> BuildCases() {
  struct Cfg { const char *name; int size, bd, log_scale, adaptive; uint32_t seed; };
  const Cfg cfgs[] = {
      {"block4x4_bd8_idtx_nonadaptive", 4, 8, 0, 0, 0x11111111u},
      {"block8x8_bd10_idtx_adaptive", 8, 10, 0, 1, 0x22222222u},
      {"block16x16_bd12_idtx_nonadaptive", 16, 12, 0, 0, 0x33333333u},
      {"block32x32_bd10_idtx_nonadaptive", 32, 10, 1, 0, 0x44444444u},
  };
  std::vector<GoldenCase> cases;
  for (const Cfg &cfg : cfgs) {
    GoldenCase c;
    c.name = cfg.name;
    c.size = cfg.size;
    c.bit_depth = cfg.bd;
    c.log_scale = cfg.log_scale;
    c.adaptive = cfg.adaptive;
    c.zbin[0] = 16; c.zbin[1] = 8;
    c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.qshift[0] = 16384; c.qshift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    if (cfg.bd == 12) {
      c.zbin[0] = 32; c.zbin[1] = 16;
      c.rnd[0] = 16; c.rnd[1] = 8;
    }
    uint32_t state = cfg.seed;
    const int n = cfg.size;
    const int area = n * n;
    const uint32_t maxval = (1u << cfg.bd) - 1u;
    c.above.resize(static_cast<size_t>(n));
    c.left.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
      c.above[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
      c.left[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
    }
    c.src.resize(static_cast<size_t>(area));
    for (int i = 0; i < area; ++i) {
      c.src[static_cast<size_t>(i)] = static_cast<uint16_t>(Next(&state) % (maxval + 1u));
    }
    RunCase(&c);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlockIdtxCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block_idtx_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Composition: square DC prediction -> residual -> fwd_txfm_c IDTX -> "
         "quantize -> inv_txfm_c IDTX add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK_IDTX_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK_IDTX_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmBlockIdtxGoldenCase {\n";
  out << "  const char *name;\n  int size;\n  int bit_depth;\n  int log_scale;\n  int adaptive;\n";
  out << "  int32_t zbin[2];\n  int32_t rnd[2];\n  int32_t quant[2];\n  int32_t quant_shift[2];\n  int32_t dequant[2];\n";
  out << "  const uint16_t *src;\n  const uint16_t *above;\n  const uint16_t *left;\n  const uint16_t *pred;\n  const int32_t *coeff;\n  const int32_t *qcoeff;\n  const int32_t *dqcoeff;\n  uint16_t eob;\n  const uint16_t *recon;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "// " << c.name << ": size=" << c.size << " bd=" << c.bit_depth
        << " adaptive=" << c.adaptive << " log_scale=" << c.log_scale
        << " eob=" << c.eob << " pred[0]=" << c.pred[0]
        << " recon[last]=" << c.recon.back() << "\n";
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
  out << "inline constexpr AvmBlockIdtxGoldenCase kBlockIdtxGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.size << ", " << c.bit_depth << ", "
        << c.log_scale << ", " << c.adaptive << ", {" << c.zbin[0] << ", " << c.zbin[1]
        << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {" << c.quant[0] << ", "
        << c.quant[1] << "}, {" << c.qshift[0] << ", " << c.qshift[1] << "}, {"
        << c.dequant[0] << ", " << c.dequant[1] << "}, kBlockIdtxCase" << ci
        << "Src, kBlockIdtxCase" << ci << "Above, kBlockIdtxCase" << ci
        << "Left, kBlockIdtxCase" << ci << "Pred, kBlockIdtxCase" << ci
        << "Coeff, kBlockIdtxCase" << ci << "QCoeff, kBlockIdtxCase" << ci
        << "DQCoeff, " << c.eob << ", kBlockIdtxCase" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlockIdtxGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK_IDTX_GOLDEN_H_\n";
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 IDTX block composition "
                "output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlockIdtxGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block_idtx_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
