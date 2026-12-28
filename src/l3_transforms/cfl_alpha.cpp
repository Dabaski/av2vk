// l3_transforms: CFL least-squares alpha derivation.
// Ported from AVM v1.0.0 av2/common/cfl.c and av2/common/warped_motion.h.
#include "av2vk/cfl_alpha.h"

#include <cstdint>

namespace av2vk {
namespace {

constexpr int kDivLutBits = 7;
constexpr int kDivLutPrecBits = 9;
constexpr int kDivLutNum = 1 << kDivLutBits;

// AVM av2/common/warped_motion.h:50 div_lut[DIV_LUT_NUM + 1].
const uint16_t kDivLut[kDivLutNum + 1] = {
    512, 508, 504, 500, 496, 493, 489, 485, 482, 478, 475, 471, 468, 465, 462,
    458, 455, 452, 449, 446, 443, 440, 437, 434, 431, 428, 426, 423, 420, 417,
    415, 412, 410, 407, 405, 402, 400, 397, 395, 392, 390, 388, 386, 383, 381,
    379, 377, 374, 372, 370, 368, 366, 364, 362, 360, 358, 356, 354, 352, 350,
    349, 347, 345, 343, 341, 340, 338, 336, 334, 333, 331, 329, 328, 326, 324,
    323, 321, 320, 318, 317, 315, 314, 312, 311, 309, 308, 306, 305, 303, 302,
    301, 299, 298, 297, 295, 294, 293, 291, 290, 289, 287, 286, 285, 284, 282,
    281, 280, 279, 278, 277, 275, 274, 273, 272, 271, 270, 269, 267, 266, 265,
    264, 263, 262, 261, 260, 259, 258, 257, 256
};

int GetMsb(uint32_t n) {
  int bits = 0;
  while (n != 0) {
    n >>= 1;
    ++bits;
  }
  return bits - 1;
}

int RoundPowerOfTwo(int value, int n) {
  return (value + ((1 << n) >> 1)) >> n;
}

// AVM av2/common/warped_motion.h:97 resolve_divisor_32_CfL.
int ResolveDivisor32Cfl(int32_t N, int32_t D, int shift) {
  int32_t f_n, f_d;
  int ret;
  const int sign_N = N >= 0 ? 0 : 1;
  if (sign_N) N = -N;
  if (N == 0 || D == 0) {
    return 0;
  }
  const int16_t shift_n = static_cast<int16_t>(GetMsb(static_cast<uint32_t>(N)));
  const int16_t shift_d = static_cast<int16_t>(GetMsb(static_cast<uint32_t>(D)));
  const int32_t e_d = D - (static_cast<uint32_t>(1) << shift_d);
  if (shift_d > kDivLutBits) {
    f_d = RoundPowerOfTwo(e_d, shift_d - kDivLutBits);
  } else {
    f_d = e_d << (kDivLutBits - shift_d);
  }
  if (shift_n > kDivLutBits) {
    f_n = RoundPowerOfTwo(N, shift_n - kDivLutBits);
  } else {
    f_n = N << (kDivLutBits - shift_n);
  }
  const int shift_add = shift_d - shift_n - shift;
  if (shift_add <= 1) {
    const int shift0 = kDivLutPrecBits + kDivLutBits + shift_add;
    if (shift0 >= 0) {
      ret = (kDivLut[f_d] * f_n) >> shift0;
    } else {
      ret = (2 << shift) - 1;
    }
  } else {
    ret = 0;
  }
  if (ret >= (2 << shift) - 1) ret = (2 << shift) - 1;
  if (sign_N) ret = -ret;
  return ret;
}

}  // namespace

int DeriveCflAlpha(const uint16_t *luma_q3, const uint16_t *chroma,
                    int width, int height, int luma_stride,
                    int chroma_stride) {
  if (luma_q3 == nullptr || chroma == nullptr || width <= 0 || height <= 0 ||
      luma_stride < width || chroma_stride < width) {
    return 0;
  }
  int count = 0;
  int sum_x = 0, sum_y = 0, sum_xy = 0, sum_xx = 0;
  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      const int l = static_cast<int>(luma_q3[i + j * luma_stride]) >> 3;
      const int c = static_cast<int>(chroma[i + j * chroma_stride]);
      sum_x += l;
      sum_y += c;
      sum_xy += l * c;
      sum_xx += l * l;
    }
    count += width;
  }
  if (count == 0) return 0;
  const int32_t der =
      sum_xx - static_cast<int32_t>((static_cast<int64_t>(sum_x) * sum_x) / count);
  const int32_t nor =
      sum_xy - static_cast<int32_t>((static_cast<int64_t>(sum_x) * sum_y) / count);
  if (der == 0 || nor == 0) return 0;
  return ResolveDivisor32Cfl(nor, der, 3 + 5);
}

}  // namespace av2vk
