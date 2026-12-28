// Golden generator for the multi-size frame-level intra encode core (l6_pipeline).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d. Raster-order intra frame loop with
// block sizes 8, 16 and 32, DC-family prediction chosen by availability:
//   !top && !left: avm_highbd_dc_128_predictor_<N>x<N>_c  (avm_dsp/intrapred.c)
//   !top &&  left: avm_highbd_dc_left_predictor_<N>x<N>_c
//    top && !left: avm_highbd_dc_top_predictor_<N>x<N>_c
//    top &&  left: avm_highbd_dc_predictor_<N>x<N>_c
// then FDCT (avm_highbd_fdct8x8_c for 8x8, fwd_txfm_c for 16x16/32x32),
// avm_highbd_quantize_b_c or _adaptive_c with the AVM default scan, and
// inv_txfm_c TX_8X8/16X16/32X32 DCT_DCT non-lossless add. Reconstructed
// pixels feed later blocks' predictions. This mirrors the composition in
// tools/golden_gen/avm_frame_encode_golden.cpp for 4x4 blocks.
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
void avm_highbd_dc_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_8x8_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_16x16_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_predictor_32x32_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_128_predictor_32x32_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_left_predictor_32x32_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_dc_top_predictor_32x32_c(uint16_t *dst, std::ptrdiff_t stride,
    const uint16_t *above, const uint16_t *left, int bd);
void avm_highbd_fdct8x8_c(const int16_t *input, int32_t *output, int stride);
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

// AVM av2/common/scan.c default_scan_8x8, default_scan_16x16, default_scan_32x32.
const int16_t kScan8x8[64] = {
    0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 32, 25, 18, 11, 4, 40, 33, 26, 19, 12, 5, 48, 41, 34,
    27, 20, 13, 6, 56, 49, 42, 35, 28, 21, 14, 7, 57, 50, 43, 36, 29, 22, 15, 58, 51, 44, 37, 30,
    23, 59, 52, 45, 38, 31, 60, 53, 46, 39, 61, 54, 47, 62, 55, 63,
};
const int16_t kScan16x16[256] = {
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
const int16_t kScan32x32[1024] = {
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

const int16_t *ScanFor(int bs) {
  if (bs == 8) return kScan8x8;
  if (bs == 16) return kScan16x16;
  return kScan32x32;
}

TX_SIZE TxSizeFor(int bs) {
  if (bs == 8) return TX_8X8;
  if (bs == 16) return TX_16X16;
  return TX_32X32;
}

void DcPredict(int bs, uint16_t *dst, int stride, const uint16_t *above,
                 const uint16_t *left, int bd, bool have_top, bool have_left) {
  if (!have_top && !have_left) {
    switch (bs) {
      case 8: avm_highbd_dc_128_predictor_8x8_c(dst, stride, above, left, bd); break;
      case 16: avm_highbd_dc_128_predictor_16x16_c(dst, stride, above, left, bd); break;
      case 32: avm_highbd_dc_128_predictor_32x32_c(dst, stride, above, left, bd); break;
    }
  } else if (!have_top && have_left) {
    switch (bs) {
      case 8: avm_highbd_dc_left_predictor_8x8_c(dst, stride, above, left, bd); break;
      case 16: avm_highbd_dc_left_predictor_16x16_c(dst, stride, above, left, bd); break;
      case 32: avm_highbd_dc_left_predictor_32x32_c(dst, stride, above, left, bd); break;
    }
  } else if (have_top && !have_left) {
    switch (bs) {
      case 8: avm_highbd_dc_top_predictor_8x8_c(dst, stride, above, left, bd); break;
      case 16: avm_highbd_dc_top_predictor_16x16_c(dst, stride, above, left, bd); break;
      case 32: avm_highbd_dc_top_predictor_32x32_c(dst, stride, above, left, bd); break;
    }
  } else {
    switch (bs) {
      case 8: avm_highbd_dc_predictor_8x8_c(dst, stride, above, left, bd); break;
      case 16: avm_highbd_dc_predictor_16x16_c(dst, stride, above, left, bd); break;
      case 32: avm_highbd_dc_predictor_32x32_c(dst, stride, above, left, bd); break;
    }
  }
}

struct FrameCase {
  std::string name;
  int width = 0;
  int height = 0;
  int block_size = 0;
  int bit_depth = 8;
  int log_scale = 0;
  int adaptive = 0;
  int32_t zbin[2] = {0, 0};
  int32_t rnd[2] = {0, 0};
  int32_t quant[2] = {0, 0};
  int32_t qshift[2] = {0, 0};
  int32_t dequant[2] = {0, 0};
  int num_blocks = 0;
  std::vector<uint16_t> src;
  std::vector<uint16_t> recon;
  std::vector<int32_t> qcoeff;
  std::vector<uint16_t> eob;
};

void EncodeOracle(FrameCase *c) {
  const int bs = c->block_size;
  const int bw = c->width / bs;
  const int bh = c->height / bs;
  const int area = bs * bs;
  c->num_blocks = bw * bh;
  c->recon.assign(static_cast<size_t>(c->width) * c->height, 0);
  c->qcoeff.assign(static_cast<size_t>(c->num_blocks) * area, 0);
  c->eob.assign(static_cast<size_t>(c->num_blocks), 0);
  const int maxval = (1 << c->bit_depth) - 1;
  const int16_t *scan = ScanFor(bs);
  for (int by = 0; by < bh; ++by) {
    for (int bx = 0; bx < bw; ++bx) {
      const bool have_top = by > 0;
      const bool have_left = bx > 0;
      std::vector<uint16_t> above(static_cast<size_t>(bs), 0);
      std::vector<uint16_t> left(static_cast<size_t>(bs), 0);
      if (have_top) {
        const int row = by * bs - 1;
        for (int x = 0; x < bs; ++x) {
          above[static_cast<size_t>(x)] =
              c->recon[static_cast<size_t>(row) * c->width + bx * bs + x];
        }
      }
      if (have_left) {
        const int col = bx * bs - 1;
        for (int y = 0; y < bs; ++y) {
          left[static_cast<size_t>(y)] =
              c->recon[static_cast<size_t>(by * bs + y) * c->width + col];
        }
      }
      std::vector<uint16_t> pred(static_cast<size_t>(area), 0);
      DcPredict(bs, pred.data(), bs, above.data(), left.data(), c->bit_depth,
                 have_top, have_left);
      std::vector<int16_t> residual(static_cast<size_t>(area), 0);
      for (int y = 0; y < bs; ++y) {
        for (int x = 0; x < bs; ++x) {
          const int idx = y * bs + x;
          residual[static_cast<size_t>(idx)] = static_cast<int16_t>(
              static_cast<int>(c->src[static_cast<size_t>(by * bs + y) * c->width + bx * bs + x]) -
              static_cast<int>(pred[static_cast<size_t>(idx)]));
        }
      }
      std::vector<int32_t> coeff(static_cast<size_t>(area), 0);
      if (bs == 8) {
        avm_highbd_fdct8x8_c(residual.data(), coeff.data(), 8);
      } else {
        TxfmParam fp;
        std::memset(&fp, 0, sizeof(fp));
        fp.tx_type = DCT_DCT;
        fp.tx_size = TxSizeFor(bs);
        fp.lossless = 0;
        fp.use_ddt = 0;
        fp.eob = area;
        fwd_txfm_c(residual.data(), coeff.data(), bs, &fp);
      }
      std::vector<int32_t> qcoeff(static_cast<size_t>(area), 0);
      std::vector<int32_t> dqcoeff(static_cast<size_t>(area), 0);
      uint16_t eob = 0;
      if (c->adaptive) {
        avm_highbd_quantize_b_adaptive_c(
            coeff.data(), area, c->zbin, c->rnd, c->quant, c->qshift,
            qcoeff.data(), dqcoeff.data(), c->dequant, &eob, scan, scan);
      } else {
        avm_highbd_quantize_b_c(
            coeff.data(), area, c->zbin, c->rnd, c->quant, c->qshift,
            qcoeff.data(), dqcoeff.data(), c->dequant, &eob, scan, scan,
            c->log_scale);
      }
      std::vector<uint16_t> recon_blk = pred;
      TxfmParam p;
      std::memset(&p, 0, sizeof(p));
      p.tx_type = DCT_DCT;
      p.tx_size = TxSizeFor(bs);
      p.lossless = 0;
      p.bd = c->bit_depth;
      p.use_ddt = 0;
      p.eob = eob;
      inv_txfm_c(dqcoeff.data(), recon_blk.data(), bs, &p);
      for (int y = 0; y < bs; ++y) {
        for (int x = 0; x < bs; ++x) {
          const int idx = y * bs + x;
          int v = recon_blk[static_cast<size_t>(idx)];
          if (v > maxval) v = maxval;
          c->recon[static_cast<size_t>(by * bs + y) * c->width + bx * bs + x] =
              static_cast<uint16_t>(v);
        }
      }
      const size_t bi = static_cast<size_t>(by) * bw + bx;
      for (int k = 0; k < area; ++k) {
        c->qcoeff[bi * area + k] = qcoeff[static_cast<size_t>(k)];
      }
      c->eob[bi] = eob;
    }
  }
}

std::vector<FrameCase> BuildCases() {
  std::vector<FrameCase> cases;
  {
    FrameCase c;
    c.name = "frame64x64_bd8_bs32";
    c.width = 64;
    c.height = 64;
    c.block_size = 32;
    c.bit_depth = 8;
    c.log_scale = 0;
    c.adaptive = 0;
    c.zbin[0] = 16; c.zbin[1] = 8;
    c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.qshift[0] = 16384; c.qshift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.src.resize(static_cast<size_t>(c.width) * c.height);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.src[static_cast<size_t>(y) * c.width + x] =
            static_cast<uint16_t>((x * 5 + y * 9 + ((x * y) >> 2)) & 255);
      }
    }
    cases.push_back(c);
  }
  {
    FrameCase c;
    c.name = "frame64x64_bd10_bs16_adaptive";
    c.width = 64;
    c.height = 64;
    c.block_size = 16;
    c.bit_depth = 10;
    c.log_scale = 0;
    c.adaptive = 1;
    c.zbin[0] = 16; c.zbin[1] = 8;
    c.rnd[0] = 8; c.rnd[1] = 4;
    c.quant[0] = 16384; c.quant[1] = 16384;
    c.qshift[0] = 16384; c.qshift[1] = 16384;
    c.dequant[0] = 32; c.dequant[1] = 32;
    c.src.resize(static_cast<size_t>(c.width) * c.height);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.src[static_cast<size_t>(y) * c.width + x] =
            static_cast<uint16_t>((x * 31 + y * 17 + 100) & 1023);
      }
    }
    cases.push_back(c);
  }
  {
    FrameCase c;
    c.name = "frame32x32_bd10_bs8_log1";
    c.width = 32;
    c.height = 32;
    c.block_size = 8;
    c.bit_depth = 10;
    c.log_scale = 1;
    c.adaptive = 0;
    c.zbin[0] = 32; c.zbin[1] = 16;
    c.rnd[0] = 16; c.rnd[1] = 8;
    c.quant[0] = 13107; c.quant[1] = 13107;
    c.qshift[0] = 16384; c.qshift[1] = 16384;
    c.dequant[0] = 64; c.dequant[1] = 64;
    c.src.resize(static_cast<size_t>(c.width) * c.height);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.width; ++x) {
        c.src[static_cast<size_t>(y) * c.width + x] =
            static_cast<uint16_t>((x * 23 + y * 29 + 7) & 1023);
      }
    }
    cases.push_back(c);
  }
  for (FrameCase &c : cases) EncodeOracle(&c);
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kFrameMultiCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<FrameCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_frame_multiblock_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Multi-size raster intra frame composition (block sizes 8/16/32): "
         "DC family by availability -> FDCT -> quantize -> inv_txfm add.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_FRAME_MULTIBLOCK_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_FRAME_MULTIBLOCK_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kFrameMultiScan8x8[] = {";
  for (int i = 0; i < 64; ++i) out << " " << kScan8x8[i] << ",";
  out << " };\n";
  out << "inline constexpr int32_t kFrameMultiScan16x16[] = {";
  for (int i = 0; i < 256; ++i) out << " " << kScan16x16[i] << ",";
  out << " };\n";
  out << "inline constexpr int32_t kFrameMultiScan32x32[] = {";
  for (int i = 0; i < 1024; ++i) out << " " << kScan32x32[i] << ",";
  out << " };\n\n";
  out << "struct AvmFrameMultiBlockGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int block_size;\n  int bit_depth;\n  int log_scale;\n  int adaptive;\n  int num_blocks;\n";
  out << "  int32_t zbin[2];\n  int32_t rnd[2];\n  int32_t quant[2];\n  int32_t quant_shift[2];\n  int32_t dequant[2];\n";
  out << "  const uint16_t *src;\n  const uint16_t *recon;\n  const int32_t *qcoeff;\n  const uint16_t *eob;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const FrameCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " bs=" << c.block_size
        << " bd=" << c.bit_depth << " log_scale=" << c.log_scale << " adaptive=" << c.adaptive
        << " blocks=" << c.num_blocks << " eob[0]=" << c.eob[0] << "\n";
    EmitArray<uint16_t>(out, "uint16_t", ci, "Src", c.src);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Recon", c.recon);
    EmitArray<int32_t>(out, "int32_t", ci, "QCoeff", c.qcoeff);
    EmitArray<uint16_t>(out, "uint16_t", ci, "Eob", c.eob);
    out << "\n";
  }
  out << "inline constexpr AvmFrameMultiBlockGoldenCase kFrameMultiBlockGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const FrameCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.block_size << ", "
        << c.bit_depth << ", " << c.log_scale << ", " << c.adaptive << ", " << c.num_blocks << ", {"
        << c.zbin[0] << ", " << c.zbin[1] << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {"
        << c.quant[0] << ", " << c.quant[1] << "}, {" << c.qshift[0] << ", " << c.qshift[1] << "}, {"
        << c.dequant[0] << ", " << c.dequant[1] << "}, kFrameMultiCase" << ci << "Src, kFrameMultiCase"
        << ci << "Recon, kFrameMultiCase" << ci << "QCoeff, kFrameMultiCase" << ci << "Eob},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmFrameMultiBlockGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_FRAME_MULTIBLOCK_GOLDEN_H_\n";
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
  const std::vector<FrameCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 multi-block frame "
                "composition output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kFrameMultiBlockGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_frame_multiblock_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
