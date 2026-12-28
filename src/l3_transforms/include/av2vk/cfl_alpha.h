// l3_transforms: CFL least-squares alpha derivation.
// Ported from AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance
// for Open Media):
//   av2/common/cfl.c:584 cfl_derive_block_implicit_scaling_factor
//   av2/common/cfl.h:36 derive_linear_parameters_alpha
//   av2/common/warped_motion.h:50 div_lut[129], :97 resolve_divisor_32_CfL
//   av2/common/enums.h:1160-1161 DIV_LUT_PREC_BITS=9, DIV_LUT_BITS=7
//   av2/common/cfl.h:19 CFL_ADD_BITS_ALPHA=5
#ifndef AV2VK_CFL_ALPHA_H_
#define AV2VK_CFL_ALPHA_H_

#include <cstdint>

namespace av2vk {

// Computes the implicit CFL scaling factor alpha from a luma q3 buffer and a
// chroma block, matching AVM v1.0.0 cfl_derive_block_implicit_scaling_factor:
//   sum_x  = sum(luma_q3 >> 3)
//   sum_y  = sum(chroma)
//   sum_xx = sum((luma_q3 >> 3)^2)
//   sum_xy = sum((luma_q3 >> 3) * chroma)
//   der = sum_xx - sum_x^2 / count
//   nor = sum_xy - sum_x*sum_y / count
//   alpha = resolve_divisor_32_CfL(nor, der, shift = 3 + 5)
// luma_q3 holds height rows of luma_stride uint16 samples; chroma holds height
// rows of chroma_stride uint16 samples. Returns 0 for null inputs, non-positive
// dimensions, count 0, der == 0 or nor == 0.
int DeriveCflAlpha(const uint16_t *luma_q3, const uint16_t *chroma,
                    int width, int height, int luma_stride,
                    int chroma_stride);

}  // namespace av2vk

#endif  // AV2VK_CFL_ALPHA_H_
