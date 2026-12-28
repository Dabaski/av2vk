// Golden generator for the rectangular directional DCT composed block encoder
// (l6_pipeline EncodeIntraBlockDr with transform_type=kDctDct, 8x16 and 16x8).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   1. av2/common/reconintra.c:1420 av2_build_intra_predictors_high_default
//   2. residual = src - pred (int16)
//   3. fwd_txfm_c with tx_type=DCT_DCT for TX_8X16/TX_16X8
//   4. avm_highbd_quantize_b_c or _adaptive_c with the AVM default scan
//   5. inv_txfm_c with tx_type=DCT_DCT add
#include "av2/common/reconintra.h"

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
}

namespace {

// AVM av2/common/scan.c default scans.
const int16_t kScan4x16[64] = {
    0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 16, 13, 10, 7, 20, 17, 14, 11, 24, 21, 18, 15, 28, 25,
    22, 19, 32, 29, 26, 23, 36, 33, 30, 27, 40, 37, 34, 31, 44, 41, 38, 35, 48, 45, 42, 39, 52, 49,
    46, 43, 56, 53, 50, 47, 60, 57, 54, 51, 61, 58, 55, 62, 59, 63,
};
const int16_t kScan16x4[64] = {
    0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 49, 34, 19, 4, 50, 35, 20, 5, 51, 36, 21, 6, 52, 37,
    22, 7, 53, 38, 23, 8, 54, 39, 24, 9, 55, 40, 25, 10, 56, 41, 26, 11, 57, 42, 27, 12, 58, 43,
    28, 13, 59, 44, 29, 14, 60, 45, 30, 15, 61, 46, 31, 62, 47, 63,
};
const int16_t kScan8x16[128] = {
    0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 32, 25, 18, 11, 4, 40, 33, 26, 19, 12, 5, 48, 41, 34,
    27, 20, 13, 6, 56, 49, 42, 35, 28, 21, 14, 7, 64, 57, 50, 43, 36, 29, 22, 15, 72, 65, 58, 51,
    44, 37, 30, 23, 80, 73, 66, 59, 52, 45, 38, 31, 88, 81, 74, 67, 60, 53, 46, 39, 96, 89, 82, 75,
    68, 61, 54, 47, 104, 97, 90, 83, 76, 69, 62, 55, 112, 105, 98, 91, 84, 77, 70, 63, 120, 113, 106, 99,
    92, 85, 78, 71, 121, 114, 107, 100, 93, 86, 79, 122, 115, 108, 101, 94, 87, 123, 116, 109, 102, 95, 124, 117,
    110, 103, 125, 118, 111, 126, 119, 127,
};
const int16_t kScan16x8[128] = {
    0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80, 65, 50, 35, 20, 5, 96, 81, 66,
    51, 36, 21, 6, 112, 97, 82, 67, 52, 37, 22, 7, 113, 98, 83, 68, 53, 38, 23, 8, 114, 99, 84, 69,
    54, 39, 24, 9, 115, 100, 85, 70, 55, 40, 25, 10, 116, 101, 86, 71, 56, 41, 26, 11, 117, 102, 87, 72,
    57, 42, 27, 12, 118, 103, 88, 73, 58, 43, 28, 13, 119, 104, 89, 74, 59, 44, 29, 14, 120, 105, 90, 75,
    60, 45, 30, 15, 121, 106, 91, 76, 61, 46, 31, 122, 107, 92, 77, 62, 47, 123, 108, 93, 78, 63, 124, 109,
    94, 79, 125, 110, 95, 126, 111, 127,
};

const int16_t kScan4x8[] = { 0, 4, 1, 8, 5, 2, 12, 9, 6, 3, 16, 13, 10, 7, 20, 17, 14, 11, 24, 21, 18, 15, 28, 25, 22, 19, 29, 26, 23, 30, 27, 31 };
const int16_t kScan8x4[] = { 0, 8, 1, 16, 9, 2, 24, 17, 10, 3, 25, 18, 11, 4, 26, 19, 12, 5, 27, 20, 13, 6, 28, 21, 14, 7, 29, 22, 15, 30, 23, 31 };
const int16_t kScan16x32[] = { 0, 16, 1, 32, 17, 2, 48, 33, 18, 3, 64, 49, 34, 19, 4, 80, 65, 50, 35, 20, 5, 96, 81, 66, 51, 36, 21, 6, 112, 97, 82, 67, 52, 37, 22, 7, 128, 113, 98, 83, 68, 53, 38, 23, 8, 144, 129, 114, 99, 84, 69, 54, 39, 24, 9, 160, 145, 130, 115, 100, 85, 70, 55, 40, 25, 10, 176, 161, 146, 131, 116, 101, 86, 71, 56, 41, 26, 11, 192, 177, 162, 147, 132, 117, 102, 87, 72, 57, 42, 27, 12, 208, 193, 178, 163, 148, 133, 118, 103, 88, 73, 58, 43, 28, 13, 224, 209, 194, 179, 164, 149, 134, 119, 104, 89, 74, 59, 44, 29, 14, 240, 225, 210, 195, 180, 165, 150, 135, 120, 105, 90, 75, 60, 45, 30, 15, 256, 241, 226, 211, 196, 181, 166, 151, 136, 121, 106, 91, 76, 61, 46, 31, 272, 257, 242, 227, 212, 197, 182, 167, 152, 137, 122, 107, 92, 77, 62, 47, 288, 273, 258, 243, 228, 213, 198, 183, 168, 153, 138, 123, 108, 93, 78, 63, 304, 289, 274, 259, 244, 229, 214, 199, 184, 169, 154, 139, 124, 109, 94, 79, 320, 305, 290, 275, 260, 245, 230, 215, 200, 185, 170, 155, 140, 125, 110, 95, 336, 321, 306, 291, 276, 261, 246, 231, 216, 201, 186, 171, 156, 141, 126, 111, 352, 337, 322, 307, 292, 277, 262, 247, 232, 217, 202, 187, 172, 157, 142, 127, 368, 353, 338, 323, 308, 293, 278, 263, 248, 233, 218, 203, 188, 173, 158, 143, 384, 369, 354, 339, 324, 309, 294, 279, 264, 249, 234, 219, 204, 189, 174, 159, 400, 385, 370, 355, 340, 325, 310, 295, 280, 265, 250, 235, 220, 205, 190, 175, 416, 401, 386, 371, 356, 341, 326, 311, 296, 281, 266, 251, 236, 221, 206, 191, 432, 417, 402, 387, 372, 357, 342, 327, 312, 297, 282, 267, 252, 237, 222, 207, 448, 433, 418, 403, 388, 373, 358, 343, 328, 313, 298, 283, 268, 253, 238, 223, 464, 449, 434, 419, 404, 389, 374, 359, 344, 329, 314, 299, 284, 269, 254, 239, 480, 465, 450, 435, 420, 405, 390, 375, 360, 345, 330, 315, 300, 285, 270, 255, 496, 481, 466, 451, 436, 421, 406, 391, 376, 361, 346, 331, 316, 301, 286, 271, 497, 482, 467, 452, 437, 422, 407, 392, 377, 362, 347, 332, 317, 302, 287, 498, 483, 468, 453, 438, 423, 408, 393, 378, 363, 348, 333, 318, 303, 499, 484, 469, 454, 439, 424, 409, 394, 379, 364, 349, 334, 319, 500, 485, 470, 455, 440, 425, 410, 395, 380, 365, 350, 335, 501, 486, 471, 456, 441, 426, 411, 396, 381, 366, 351, 502, 487, 472, 457, 442, 427, 412, 397, 382, 367, 503, 488, 473, 458, 443, 428, 413, 398, 383, 504, 489, 474, 459, 444, 429, 414, 399, 505, 490, 475, 460, 445, 430, 415, 506, 491, 476, 461, 446, 431, 507, 492, 477, 462, 447, 508, 493, 478, 463, 509, 494, 479, 510, 495, 511 };
const int16_t kScan32x16[] = { 0, 32, 1, 64, 33, 2, 96, 65, 34, 3, 128, 97, 66, 35, 4, 160, 129, 98, 67, 36, 5, 192, 161, 130, 99, 68, 37, 6, 224, 193, 162, 131, 100, 69, 38, 7, 256, 225, 194, 163, 132, 101, 70, 39, 8, 288, 257, 226, 195, 164, 133, 102, 71, 40, 9, 320, 289, 258, 227, 196, 165, 134, 103, 72, 41, 10, 352, 321, 290, 259, 228, 197, 166, 135, 104, 73, 42, 11, 384, 353, 322, 291, 260, 229, 198, 167, 136, 105, 74, 43, 12, 416, 385, 354, 323, 292, 261, 230, 199, 168, 137, 106, 75, 44, 13, 448, 417, 386, 355, 324, 293, 262, 231, 200, 169, 138, 107, 76, 45, 14, 480, 449, 418, 387, 356, 325, 294, 263, 232, 201, 170, 139, 108, 77, 46, 15, 481, 450, 419, 388, 357, 326, 295, 264, 233, 202, 171, 140, 109, 78, 47, 16, 482, 451, 420, 389, 358, 327, 296, 265, 234, 203, 172, 141, 110, 79, 48, 17, 483, 452, 421, 390, 359, 328, 297, 266, 235, 204, 173, 142, 111, 80, 49, 18, 484, 453, 422, 391, 360, 329, 298, 267, 236, 205, 174, 143, 112, 81, 50, 19, 485, 454, 423, 392, 361, 330, 299, 268, 237, 206, 175, 144, 113, 82, 51, 20, 486, 455, 424, 393, 362, 331, 300, 269, 238, 207, 176, 145, 114, 83, 52, 21, 487, 456, 425, 394, 363, 332, 301, 270, 239, 208, 177, 146, 115, 84, 53, 22, 488, 457, 426, 395, 364, 333, 302, 271, 240, 209, 178, 147, 116, 85, 54, 23, 489, 458, 427, 396, 365, 334, 303, 272, 241, 210, 179, 148, 117, 86, 55, 24, 490, 459, 428, 397, 366, 335, 304, 273, 242, 211, 180, 149, 118, 87, 56, 25, 491, 460, 429, 398, 367, 336, 305, 274, 243, 212, 181, 150, 119, 88, 57, 26, 492, 461, 430, 399, 368, 337, 306, 275, 244, 213, 182, 151, 120, 89, 58, 27, 493, 462, 431, 400, 369, 338, 307, 276, 245, 214, 183, 152, 121, 90, 59, 28, 494, 463, 432, 401, 370, 339, 308, 277, 246, 215, 184, 153, 122, 91, 60, 29, 495, 464, 433, 402, 371, 340, 309, 278, 247, 216, 185, 154, 123, 92, 61, 30, 496, 465, 434, 403, 372, 341, 310, 279, 248, 217, 186, 155, 124, 93, 62, 31, 497, 466, 435, 404, 373, 342, 311, 280, 249, 218, 187, 156, 125, 94, 63, 498, 467, 436, 405, 374, 343, 312, 281, 250, 219, 188, 157, 126, 95, 499, 468, 437, 406, 375, 344, 313, 282, 251, 220, 189, 158, 127, 500, 469, 438, 407, 376, 345, 314, 283, 252, 221, 190, 159, 501, 470, 439, 408, 377, 346, 315, 284, 253, 222, 191, 502, 471, 440, 409, 378, 347, 316, 285, 254, 223, 503, 472, 441, 410, 379, 348, 317, 286, 255, 504, 473, 442, 411, 380, 349, 318, 287, 505, 474, 443, 412, 381, 350, 319, 506, 475, 444, 413, 382, 351, 507, 476, 445, 414, 383, 508, 477, 446, 415, 509, 478, 447, 510, 479, 511 };

const int16_t *ScanFor(int w, int h) {
  if (w == 4 && h == 8) return kScan4x8;
  if (w == 8 && h == 4) return kScan8x4;
  if (w == 4 && h == 16) return kScan4x16;
  if (w == 16 && h == 4) return kScan16x4;
  if (w == 8 && h == 16) return kScan8x16;
  if (w == 16 && h == 8) return kScan16x8;
  if (w == 16 && h == 32) return kScan16x32;
  if (w == 32 && h == 16) return kScan32x16;
  return kScan16x8;
}

TX_SIZE TxSizeFor(int w, int h) {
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
  return TX_32X4;
}

PREDICTION_MODE ModeForAngle(int angle) {
  if (angle == 90) return V_PRED;
  if (angle == 180) return H_PRED;
  if (angle < 90) return D45_PRED;
  if (angle < 180) return D135_PRED;
  return D203_PRED;
}

struct BlockDrRectCase {
  std::string name;
  int width = 0;
  int height = 0;
  int angle = 90;
  int use_idif = 1;
  int disable_edge_filter = 0;
  int filter_type = 0;
  int bit_depth = 8;
  int log_scale = 0;
  int adaptive = 0;
  int32_t zbin[2] = {0, 0};
  int32_t rnd[2] = {0, 0};
  int32_t quant[2] = {0, 0};
  int32_t qshift[2] = {0, 0};
  int32_t dequant[2] = {0, 0};
  int ncoeff = 0;
  std::vector<uint16_t> src;
  std::vector<uint16_t> above;  // width + height + 3
  std::vector<uint16_t> left;   // width + height + 3
  std::vector<uint16_t> pred;
  std::vector<int32_t> coeff;
  std::vector<int32_t> qcoeff;
  std::vector<int32_t> dqcoeff;
  uint16_t eob = 0;
  std::vector<uint16_t> recon;
};

void EncodeOracle(BlockDrRectCase *c) {
  const int w = c->width;
  const int h = c->height;
  const int area = w * h;
  const int ncoeff = area;
  c->ncoeff = ncoeff;
  const int ref_stride = w + h + 2;
  const int ref_rows = h + w + 1;
  std::vector<uint16_t> buf(static_cast<size_t>(ref_stride) * ref_rows, 0);
  const int maxval = (1 << c->bit_depth) - 1;
  for (size_t i = 0; i < buf.size(); ++i) {
    buf[i] = static_cast<uint16_t>((37 + static_cast<int>(i) * 17) % (maxval + 1));
  }
  for (size_t i = 0; i < c->above.size(); ++i) buf[i] = c->above[i];
  for (size_t i = 1; i < c->left.size(); ++i) {
    const size_t row = static_cast<size_t>(i);
    if (row >= static_cast<size_t>(ref_rows)) break;
    buf[row * ref_stride] = c->left[i];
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

  c->pred.assign(static_cast<size_t>(area), 0);
  av2_build_intra_predictors_high_default(
      &xd, ref, ref_stride, c->pred.data(), w, ModeForAngle(c->angle),
      c->angle, 0, TxSizeFor(w, h), c->disable_edge_filter, w, h, h, w,
      c->use_idif ? 0 : 1, 0, nullptr, 0);

  std::vector<int16_t> residual(area);
  for (int i = 0; i < area; ++i) {
    residual[static_cast<size_t>(i)] = static_cast<int16_t>(
        static_cast<int>(c->src[static_cast<size_t>(i)]) -
        static_cast<int>(c->pred[static_cast<size_t>(i)]));
  }
  std::vector<int32_t> coeff(static_cast<size_t>(area), 0);
  TxfmParam fp;
  std::memset(&fp, 0, sizeof(fp));
  fp.tx_type = DCT_DCT;
  fp.tx_size = TxSizeFor(w, h);
  fp.lossless = 0;
  fp.use_ddt = 0;
  fp.eob = ncoeff;
  fwd_txfm_c(residual.data(), coeff.data(), w, &fp);
  const int16_t *scan = ScanFor(w, h);
  c->qcoeff.assign(static_cast<size_t>(ncoeff), 0);
  c->dqcoeff.assign(static_cast<size_t>(ncoeff), 0);
  if (c->adaptive) {
    avm_highbd_quantize_b_adaptive_c(
        coeff.data(), ncoeff, c->zbin, c->rnd, c->quant, c->qshift,
        c->qcoeff.data(), c->dqcoeff.data(), c->dequant, &c->eob, scan, scan);
  } else {
    avm_highbd_quantize_b_c(
        coeff.data(), ncoeff, c->zbin, c->rnd, c->quant, c->qshift,
        c->qcoeff.data(), c->dqcoeff.data(), c->dequant, &c->eob, scan, scan,
        c->log_scale);
  }
  c->coeff.assign(coeff.begin(), coeff.begin() + ncoeff);

  c->recon = c->pred;
  TxfmParam p;
  std::memset(&p, 0, sizeof(p));
  p.tx_type = DCT_DCT;
  p.tx_size = TxSizeFor(w, h);
  p.lossless = 0;
  p.bd = c->bit_depth;
  p.use_ddt = 0;
  p.eob = c->eob;
  inv_txfm_c(c->dqcoeff.data(), c->recon.data(), w, &p);
}

std::vector<BlockDrRectCase> BuildCases() {
  struct Cfg { const char *name; int w, h, angle, idif, disable, ftype, bd, adaptive, log_scale, seed;
                int32_t zbin0, zbin1, rnd0, rnd1, q0, q1, sh0, sh1, dq0, dq1; };
  const Cfg cfgs[] = {
      {"block4x8_bd8_angle203_luma_adaptive", 4, 8, 203, 1, 0, 0, 8, 1, 0, 227,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
      {"block8x4_bd10_angle113_luma_nonadaptive", 8, 4, 113, 1, 0, 0, 10, 0, 0, 229,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
      {"block8x16_bd10_angle45_luma_nonadaptive", 8, 16, 45, 1, 0, 0, 10, 0, 0, 211,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
      {"block16x8_bd12_angle135_luma_nonadaptive", 16, 8, 135, 1, 0, 0, 12, 0, 0, 223,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
      {"block16x32_bd12_angle67_luma_nonadaptive", 16, 32, 67, 1, 0, 0, 12, 0, 0, 233,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
      {"block32x16_bd8_angle157_luma_nonadaptive", 32, 16, 157, 1, 0, 0, 8, 0, 0, 239,
       16, 8, 8, 4, 16384, 16384, 16384, 16384, 32, 32},
  }; std::vector<BlockDrRectCase> cases;
  for (const Cfg &cfg : cfgs) {
    BlockDrRectCase c;
    c.name = cfg.name;
    c.width = cfg.w;
    c.height = cfg.h;
    c.angle = cfg.angle;
    c.use_idif = cfg.idif;
    c.disable_edge_filter = cfg.disable;
    c.filter_type = cfg.ftype;
    c.bit_depth = cfg.bd;
    c.adaptive = cfg.adaptive;
    c.log_scale = cfg.log_scale;
    c.zbin[0] = cfg.zbin0; c.zbin[1] = cfg.zbin1;
    c.rnd[0] = cfg.rnd0; c.rnd[1] = cfg.rnd1;
    c.quant[0] = cfg.q0; c.quant[1] = cfg.q1;
    c.qshift[0] = cfg.sh0; c.qshift[1] = cfg.sh1;
    c.dequant[0] = cfg.dq0; c.dequant[1] = cfg.dq1;
    const int area = cfg.w * cfg.h;
    const int maxval = (1 << cfg.bd) - 1;
    const int len = cfg.w + cfg.h + 3;
    c.above.resize(static_cast<size_t>(len));
    c.left.resize(static_cast<size_t>(len));
    for (int i = 0; i < len; ++i) {
      c.above[static_cast<size_t>(i)] = static_cast<uint16_t>((cfg.seed + i * 13) % (maxval + 1));
      c.left[static_cast<size_t>(i)] = static_cast<uint16_t>((cfg.seed + 7 + i * 29) % (maxval + 1));
    }
    c.left[0] = c.above[0];
    c.src.resize(static_cast<size_t>(area));
    for (int y = 0; y < cfg.h; ++y) {
      for (int x = 0; x < cfg.w; ++x) {
        c.src[static_cast<size_t>(y * cfg.w + x)] = static_cast<uint16_t>(
            (x * 11 + y * 7 + ((x * y) >> 1) + cfg.seed) % (maxval + 1));
      }
    }
    EncodeOracle(&c);
    cases.push_back(c);
  }
  return cases;
}

template <typename T>
void EmitArray(std::ostringstream &out, const char *type, size_t ci,
                const char *kind, const std::vector<T> &v) {
  out << "inline constexpr " << type << " kBlockDrRectDctCase" << ci << kind << "[] = {";
  for (size_t i = 0; i < v.size(); ++i) {
    out << " " << static_cast<long long>(v[i]) << ",";
    if (i % 16 == 15) out << "\n   ";
  }
  out << " };\n";
}

std::string GenerateHeader(const std::vector<BlockDrRectCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_block_dr_rect_dct_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Filtered directional prediction (av2_build_intra_predictors_high_default) "
         "-> DCT_DCT/quantize/DCT_DCT for rectangular 8x16 and 16x8.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BLOCK_DR_RECT_DCT_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BLOCK_DR_RECT_DCT_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "inline constexpr int32_t kBlockDrRectScan4x8[] = {";
  for (int v : kScan4x8) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan8x4[] = {";
  for (int v : kScan8x4) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan4x16[] = {";
  for (int v : kScan4x16) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan16x4[] = {";
  for (int v : kScan16x4) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan8x16[] = {";
  for (int v : kScan8x16) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan16x8[] = {";
  for (int v : kScan16x8) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan16x32[] = {";
  for (int v : kScan16x32) out << " " << v << ",";
  out << " };\n";
  out << "inline constexpr int32_t kBlockDrRectScan32x16[] = {";
  for (int v : kScan32x16) out << " " << v << ",";
  out << " };\n";
  out << "\n";
  out << "struct AvmBlockDrRectDctGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int width;\n  int height;\n  int angle;\n  int use_idif;\n  int disable_edge_filter;\n  int filter_type;\n  int bit_depth;\n  int log_scale;\n  int adaptive;\n  int ncoeff;\n";
  out << "  int32_t zbin[2];\n  int32_t rnd[2];\n  int32_t quant[2];\n  int32_t quant_shift[2];\n  int32_t dequant[2];\n";
  out << "  const uint16_t *src;\n  const uint16_t *above;\n  const uint16_t *left;\n  const uint16_t *pred;\n  const int32_t *coeff;\n  const int32_t *qcoeff;\n  const int32_t *dqcoeff;\n  uint16_t eob;\n  const uint16_t *recon;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const BlockDrRectCase &c = cases[ci];
    out << "// " << c.name << ": " << c.width << "x" << c.height << " angle=" << c.angle
        << " idif=" << c.use_idif << " disable_edge_filter=" << c.disable_edge_filter
        << " filter_type=" << c.filter_type << " bd=" << c.bit_depth
        << " adaptive=" << c.adaptive << " ncoeff=" << c.ncoeff
        << " eob=" << c.eob << " pred[0]=" << c.pred[0] << " recon[last]=" << c.recon.back() << "\n";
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
  out << "inline constexpr AvmBlockDrRectDctGoldenCase kBlockDrRectDctGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const BlockDrRectCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.width << ", " << c.height << ", " << c.angle << ", "
        << c.use_idif << ", " << c.disable_edge_filter << ", " << c.filter_type << ", "
        << c.bit_depth << ", " << c.log_scale << ", " << c.adaptive << ", " << c.ncoeff << ", {"
        << c.zbin[0] << ", " << c.zbin[1] << "}, {" << c.rnd[0] << ", " << c.rnd[1] << "}, {"
        << c.quant[0] << ", " << c.quant[1] << "}, {" << c.qshift[0] << ", " << c.qshift[1] << "}, {"
        << c.dequant[0] << ", " << c.dequant[1] << "}, kBlockDrRectDctCase" << ci << "Src, kBlockDrRectDctCase"
        << ci << "Above, kBlockDrRectDctCase" << ci << "Left, kBlockDrRectDctCase" << ci
        << "Pred, kBlockDrRectDctCase" << ci << "Coeff, kBlockDrRectDctCase" << ci << "QCoeff, kBlockDrRectDctCase"
        << ci << "DQCoeff, " << c.eob << ", kBlockDrRectDctCase" << ci << "Recon},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBlockDrRectDctGoldenCaseCount = " << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BLOCK_DR_RECT_DCT_GOLDEN_H_\n";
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
  const std::vector<BlockDrRectCase> cases = BuildCases();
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 directional block "
                "composition output (%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBlockDrRectDctGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_block_dr_rect_dct_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
