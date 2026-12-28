// Transform layer (l3_transforms): AV2 quantizer parameter derivation.
// Ported from AVM v1.0.0 av2/common/quant_common.c and
// av2/encoder/av2_quantize.c (av2_build_quantizer).
#ifndef AV2VK_QUANT_TABLES_H_
#define AV2VK_QUANT_TABLES_H_

#include <array>
#include <cstdint>

namespace av2vk {

// Per-plane quantizer parameters for one qindex. Index 0 = DC, 1 = AC.
struct PlaneQuantParams {
  std::array<int32_t, 2> quant{};
  std::array<int32_t, 2> quant_shift{};
  std::array<int32_t, 2> zbin{};
  std::array<int32_t, 2> round{};
  std::array<int32_t, 2> dequant{};
};

struct QuantizerConfig {
  int bit_depth = 8;
  int y_dc_delta_q = 0;
  int u_dc_delta_q = 0;
  int u_ac_delta_q = 0;
  int v_dc_delta_q = 0;
  int v_ac_delta_q = 0;
  int base_y_dc_delta_q = 0;
  int base_uv_dc_delta_q = 0;
  int base_uv_ac_delta_q = 0;
};

// Returns 255 (8-bit), 303 (10-bit), 351 (12-bit), or -1 for an unsupported
// bit depth.
int MaxQForBitDepth(int bit_depth);

// av2_dc_quant_QTX / av2_ac_quant_QTX (av2/common/quant_common.c).
int32_t DcQuantQtx(int qindex, int delta, int base_dc_delta_q, int bit_depth);
int32_t AcQuantQtx(int qindex, int delta, int base_ac_delta_q, int bit_depth);

// Fills the Y/U/V quantizer parameter sets for qindex exactly as
// av2_build_quantizer (av2/encoder/av2_quantize.c:300) does for that qindex,
// with QM matrices absent. Returns false for null pointers, unsupported bit
// depth, or qindex outside [0, MaxQForBitDepth(bit_depth)].
bool BuildQuantizerParams(int qindex, const QuantizerConfig &cfg,
                           PlaneQuantParams *y, PlaneQuantParams *u,
                           PlaneQuantParams *v);

}  // namespace av2vk

#endif  // AV2VK_QUANT_TABLES_H_
