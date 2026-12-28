// Vulkan compute execution (l2_gpurt) for the AV2 Vulkan encoder.
// First compute slice: create a logical device and run the build-time-compiled
// SPIR-V fill shader over an int32 buffer.
#ifndef AV2VK_VK_COMPUTE_H_
#define AV2VK_VK_COMPUTE_H_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "av2vk/vk_runtime.h"

namespace av2vk {

// Intra prediction modes implemented by HighbdIntraPredictor.
enum class IntraPredictorMode : int32_t {
  kPaeth = 0,    // avm_highbd_paeth_predictor_<W>x<H>_c
  kSmooth = 1,   // avm_highbd_smooth_predictor_<W>x<H>_c
  kSmoothV = 2,  // avm_highbd_smooth_v_predictor_<W>x<H>_c
  kSmoothH = 3,  // avm_highbd_smooth_h_predictor_<W>x<H>_c
  kDc128 = 4,    // avm_highbd_dc_128_predictor_<W>x<H>_c
  kDcLeft = 5,   // avm_highbd_dc_left_predictor_<W>x<H>_c
  kDcTop = 6,    // avm_highbd_dc_top_predictor_<W>x<H>_c
  kDc = 7,       // avm_highbd_dc_predictor_<W>x<H>_c (square sizes)
  kVertical = 8, // highbd_v_predictor (avm_dsp/intrapred.c:238)
  kHorizontal = 9, // highbd_h_predictor (avm_dsp/intrapred.c:250)
};

class VulkanCompute {
 public:
  VulkanCompute();
  ~VulkanCompute();

  VulkanCompute(const VulkanCompute &) = delete;
  VulkanCompute &operator=(const VulkanCompute &) = delete;

  // Creates a Vulkan instance, selects the first suitable compute device
  // (preferring a discrete GPU), and creates a logical device and queue.
  // Returns false with last_error() set when Vulkan is unavailable or fails.
  bool Initialize();

  bool is_initialized() const;

  // Valid after Initialize() returns true.
  const VulkanDeviceInfo &device() const;

  const std::string &last_error() const;

  // Dispatches the build-time SPIR-V shader shaders/fill.comp.spv over
  // values->size() int32 elements. On success values[i] == base + i.
  // Returns false with last_error() set on any failure.
  bool FillInt32(int32_t base, std::vector<int32_t> *values);

  // Dispatches the build-time SPIR-V shader shaders/satd.comp.spv over coeff
  // and writes sum(abs(coeff[i])) to *result. coeff must be non-empty and
  // *result must be non-null. Mirrors AVM v1.0.0 avm_satd_c. Returns false
  // with last_error() set on any failure.
  bool Satd(const std::vector<int32_t> &coeff, int32_t *result);

  // Dispatches the build-time SPIR-V shader shaders/sad.comp.spv over a
  // width x height block. src and ref are 16-bit samples with src_stride and
  // ref_stride in samples; both vectors must hold at least height * stride
  // samples. Writes sum(abs(src - ref)) to *result. Mirrors AVM v1.0.0
  // avm_highbd_sad<W>x<H>_c. Returns false with last_error() set on failure.
  bool Sad(const std::vector<uint16_t> &src, int src_stride,
            const std::vector<uint16_t> &ref, int ref_stride, int width,
            int height, uint32_t *result);

  // Dispatches the build-time SPIR-V shader shaders/fdct4x4.comp.spv over a
  // 4x4 int16 residual block. input must hold at least 3 * stride + 4
  // samples; output is resized to 16 int32 coefficients. Mirrors AVM v1.0.0
  // avm_fdct4x4_c (avm_dsp/fwd_txfm.c). Returns false on failure.
  bool Fdct4x4(const std::vector<int16_t> &input, int stride,
                std::vector<int32_t> *output);

  // Dispatches shaders/fwht4x4.comp.spv. 4x4 forward Walsh-Hadamard transform
  // matching AVM v1.0.0 av2_highbd_fwht4x4_c (av2/encoder/hybrid_fwd_txfm.c:847,
  // calls av2_fwht4x4_c at :793). input must hold at least 3 * stride + 4
  // samples; output is resized to 16 int32 coefficients.
  bool HighbdFwht4x4(const std::vector<int16_t> &input, int stride,
                       std::vector<int32_t> *output);

  // Dispatches shaders/idtx.comp.spv. Forward IDTX (identity) transform for
  // square size 4, 8, 16 or 32, matching AVM v1.0.0 fwd_txfm_c with
  // tx_type=IDTX (fwd_txfm_idtx_size{4,8,16,32}_c,
  // av2/encoder/hybrid_fwd_txfm.c:363-453). input must hold at least
  // (size - 1) * stride + size samples; output is resized to size * size
  // int32 coefficients. TX_64X64 has no IDTX kernel in AVM.
  bool HighbdIdtxForward(const std::vector<int16_t> &input, int stride,
                          int size, std::vector<int32_t> *output);

  // Dispatches shaders/idtx.comp.spv. Inverse IDTX + pixel add for square size
  // 4, 8, 16 or 32, matching AVM v1.0.0 inv_txfm_c with tx_type=IDTX
  // (inv_txfm_idtx_size{4,8,16,32}_c, av2/common/idct.c:207-277). input must
  // hold size * size coefficients; dest holds size * dst_stride samples and is
  // resized if smaller. Active pixels are overwritten, padding is preserved.
  bool HighbdIdtxInverseAdd(const std::vector<int32_t> &input, int size,
                              int bit_depth, int dst_stride,
                              std::vector<uint16_t> *dest);

  // Dispatches shaders/idtx_rect.comp.spv. Forward IDTX for all square and
  // rectangular combinations of width,height in {4, 8, 16, 32} (TX_4X4 through
  // TX_32X32), matching AVM v1.0.0 fwd_txfm_c with tx_type=IDTX. input must
  // hold at least (height - 1) * stride + width samples; output is resized to
  // width * height int32 coefficients. AVM has no IDTX kernel for size 64.
  bool HighbdIdtxForward2D(const std::vector<int16_t> &input, int stride,
                             int width, int height,
                             std::vector<int32_t> *output);

  // Dispatches shaders/idtx_rect.comp.spv. Inverse IDTX + pixel add for all
  // width,height in {4, 8, 16, 32}, matching AVM v1.0.0 inv_txfm_c with
  // tx_type=IDTX. input must hold width * height coefficients; dest holds
  // height * dst_stride samples and is resized if smaller. Active pixels are
  // overwritten and padding is preserved.
  bool HighbdIdtxInverseAdd2D(const std::vector<int32_t> &input, int width,
                                 int height, int bit_depth, int dst_stride,
                                 std::vector<uint16_t> *dest);

  // Dispatches shaders/dct_rect.comp.spv. Forward DCT_DCT for rectangular
  // 8x16 and 16x8 blocks, matching AVM v1.0.0 fwd_txfm_c (kernel-based
  // fwd_txfm_dct2_size8/16_c, TX_8X16/TX_16X8 shifts, sqrt2 scaling).
  // input must hold at least (height - 1) * stride + width samples; output is
  // resized to width * height int32 coefficients.
  bool HighbdFdctRect(const std::vector<int16_t> &input, int stride,
                       int width, int height, std::vector<int32_t> *output);

  // Dispatches shaders/dct_rect.comp.spv. Inverse DCT_DCT + pixel add for
  // rectangular 8x16 and 16x8 blocks, matching AVM v1.0.0 inv_txfm_c.
  // input must hold width * height coefficients; dest holds height * dst_stride
  // samples and is resized if smaller; active pixels are overwritten and
  // padding is preserved.
  bool HighbdIdctRectAdd(const std::vector<int32_t> &input, int width,
                           int height, int bit_depth, int dst_stride,
                           std::vector<uint16_t> *dest);

  // Dispatches shaders/fdct8x8.comp.spv. 8x8 forward DCT matching AVM v1.0.0
  // avm_highbd_fdct8x8_c (avm_dsp/fwd_txfm.c:141). input must hold at least
  // 7 * stride + 8 samples; output is resized to 64 int32 coefficients.
  bool HighbdFdct8x8(const std::vector<int16_t> &input, int stride,
                      std::vector<int32_t> *output);

  // Dispatches shaders/fdct16x16.comp.spv. 16x16 forward DCT matching AVM v1.0.0
  // fwd_txfm_c (av2/encoder/hybrid_fwd_txfm.c:948) for TX_16X16 DCT_DCT.
  // input must hold at least 15 * stride + 16 samples; output is resized to
  // 256 int32 coefficients.
  bool HighbdFdct16x16(const std::vector<int16_t> &input, int stride,
                        std::vector<int32_t> *output);

  // Dispatches shaders/fdct32x32.comp.spv. 32x32 forward DCT matching AVM v1.0.0
  // fwd_txfm_c (av2/encoder/hybrid_fwd_txfm.c:948) for TX_32X32 DCT_DCT.
  // input must hold at least 31 * stride + 32 samples; output is resized to
  // 1024 int32 coefficients.
  bool HighbdFdct32x32(const std::vector<int16_t> &input, int stride,
                        std::vector<int32_t> *output);

  // Dispatches shaders/fdct64x64.comp.spv. 64x64 forward DCT matching AVM v1.0.0
  // fwd_txfm_c (av2/encoder/hybrid_fwd_txfm.c:948) for TX_64X64 DCT_DCT.
  // input must hold at least 63 * stride + 64 samples; output is resized to
  // the 1024 packed low-frequency int32 coefficients (AVM max eob for TX_64X64).
  bool HighbdFdct64x64(const std::vector<int16_t> &input, int stride,
                        std::vector<int32_t> *output);

  // Dispatches the build-time SPIR-V shader shaders/iwht4x4.comp.spv.
  // Lossless 4x4 inverse Walsh-Hadamard transform + pixel add, mirroring
  // AVM v1.0.0 av2_highbd_iwht4x4_16_add_c when eob > 1, else
  // av2_highbd_iwht4x4_1_add_c (av2/common/av2_inv_txfm2d.c; dispatch in
  // av2/common/idct.c:817). input must hold 16 coefficients; dest holds
  // 4 * dst_stride samples (active 4x4 overwritten via add+clip). Returns
  // false with last_error() set on failure.
  bool HighbdIwht4x4(const std::vector<int32_t> &input, int eob, int bit_depth,
                      int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches the build-time SPIR-V shader shaders/idct4x4.comp.spv.
  // General non-lossless TX_4X4 DCT_DCT inverse transform + add, mirroring
  // AVM v1.0.0 inv_txfm_c (av2/common/idct.c:643) with the 4x4
  // inv_txfm_dct2_size4_c kernel (idct.c:30), shift_1st=7, shift_2nd=10,
  // intermediate clamp to bd+8 bits, and highbd_clip_pixel_add into dest.
  // input must hold 16 coefficients; dest holds 4 * dst_stride samples and is
  // resized if smaller. Returns false with last_error() set on failure.
  bool HighbdIdct4x4Add(const std::vector<int32_t> &input, int bit_depth,
                          int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches shaders/idct8x8.comp.spv. General non-lossless TX_8X8
  // DCT_DCT inverse transform + add, mirroring AVM v1.0.0 inv_txfm_c
  // (av2/common/idct.c:643) with inv_txfm_dct2_size8_c (idct.c:57),
  // shift_1st=7, shift_2nd=11. input must hold 64 coefficients; dest holds
  // 8 * dst_stride samples and is resized if smaller.
  bool HighbdIdct8x8Add(const std::vector<int32_t> &input, int bit_depth,
                          int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches shaders/idct16x16.comp.spv. General non-lossless TX_16X16
  // DCT_DCT inverse transform + add, mirroring AVM v1.0.0 inv_txfm_c
  // (av2/common/idct.c:643) with inv_txfm_dct2_size16_c (idct.c:95),
  // shift_1st=6, shift_2nd=13. input must hold 256 coefficients; dest holds
  // 16 * dst_stride samples and is resized if smaller.
  bool HighbdIdct16x16Add(const std::vector<int32_t> &input, int bit_depth,
                            int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches shaders/idct32x32.comp.spv. General non-lossless TX_32X32
  // DCT_DCT inverse transform + add, mirroring AVM v1.0.0 inv_txfm_c
  // (av2/common/idct.c:643) with inv_txfm_dct2_size32_c (idct.c:142),
  // shift_1st=6, shift_2nd=13. input must hold 1024 coefficients; dest holds
  // 32 * dst_stride samples and is resized if smaller.
  bool HighbdIdct32x32Add(const std::vector<int32_t> &input, int bit_depth,
                            int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches shaders/idct64x64.comp.spv. General non-lossless TX_64X64
  // DCT_DCT inverse transform + add, mirroring AVM v1.0.0 inv_txfm_c
  // (av2/common/idct.c:643): a 32x32 inverse core (shift_1st=6, shift_2nd=13)
  // whose output is duplicated 2x in both dimensions before add+clip.
  // input must hold 1024 packed coefficients; dest holds 64 * dst_stride
  // samples and is resized if smaller.
  bool HighbdIdct64x64Add(const std::vector<int32_t> &input, int bit_depth,
                            int dst_stride, std::vector<uint16_t> *dest);

  // Dispatches the build-time SPIR-V shader shaders/intra_modes.comp.spv.
  // above_ext layout (at least width + 2 samples):
  //   above_ext[0] = top-left (above[-1]),
  //   above_ext[1..width] = above[0..width-1],
  //   above_ext[width+1] = top-right (above[width], used by Smooth/Smooth-H).
  // left_ext layout (at least height + 2 samples):
  //   left_ext[0] = top-left (left[-1]),
  //   left_ext[1..height] = left[0..height-1],
  //   left_ext[height+1] = bottom-left (left[height], used by Smooth/Smooth-V).
  // dst holds height * dst_stride samples; active width x height
  // pixels are overwritten, padding is preserved. Mirrors AVM v1.0.0
  // avm_dsp/intrapred.c highbd Paeth/Smooth/Smooth-V/Smooth-H/dc_128/dc_left/
  // dc_top predictors. bit_depth is used only by kDc128 and must be 8/10/12.
  bool HighbdIntraPredictor(IntraPredictorMode mode,
                              const std::vector<uint16_t> &above_ext,
                              const std::vector<uint16_t> &left_ext, int width,
                              int height, int dst_stride,
                              std::vector<uint16_t> *dst, int bit_depth = 12);

  // Dispatches shaders/dr_prediction.comp.spv. Directional intra prediction
  // for zone 1 (0 < angle < 90), zone 2 (90 < angle < 180) or zone 3
  // (180 < angle < 270), with AVM v1.0.0 av2/common/reconintra.c
  // av2_highbd_dr_prediction_z{1,2,3}_c (use_idif=false) or
  // _z{1,2,3}_idif_c (use_idif=true), mrl_index = 0. zone 0 selects vertical
  // prediction (angle 90) and zone 4 selects horizontal prediction (angle 180).
  // above_ext/left_ext use the HighbdIntraPredictor edge layout and must hold
  // at least width + height + 3 samples. dx/dy are the AVM 6-bit fractional
  // derivatives (av2_get_dx/av2_get_dy); zone 1 requires dy == 1, zone 3
  // requires dx == 1, zone 2 requires dx > 0 and dy > 0. bit_depth is 8/10/12.
  // Optional edge filtering mirrors av2_filter_intra_edge_high_c: strengths are
  // 0 (off) to 3 and apply to the same edge ranges as AVM; filter_corner applies
  // the 5/6/5 corner average before edge filtering.
  // dst holds height * dst_stride samples; active pixels are overwritten and
  // padding is preserved.
  bool HighbdDirectionalPredictor(int zone, bool use_idif,
                                   const std::vector<uint16_t> &above_ext,
                                   const std::vector<uint16_t> &left_ext,
                                   int width, int height, int dst_stride,
                                   int dx, int dy, int bit_depth,
                                   std::vector<uint16_t> *dst,
                                   int edge_filter_above = 0,
                                   int edge_filter_left = 0,
                                   bool filter_corner = false);

  // High-level directional intra prediction matching AVM v1.0.0
  // av2_build_intra_predictors_high_default (av2/common/reconintra.c:1420)
  // for a caller-supplied prediction angle 1..269 and mrl_index = 0.
  // Derivative mapping uses AVM's dr_intra_derivative table (av2_get_dx/dy);
  // filter_type is the AVM get_filt_type() result (0 or 1). disable_edge_filter
  // mirrors the sequence enable_intra_edge_filter toggle. use_idif should be
  // true for luma (plane 0) and false for chroma (plane 1/2). AVM's edge
  // filtering (strength from angle and block size), corner filtering for
  // w + h >= 24, V_PRED/H_PRED at 90/180, and luma IDIF/chroma plain prediction
  // are all applied inside this call.
  bool HighbdDrIntraPredictor(int angle, bool use_idif,
                               bool disable_edge_filter, int filter_type,
                               const std::vector<uint16_t> &above_ext,
                               const std::vector<uint16_t> &left_ext,
                               int width, int height, int dst_stride,
                               int bit_depth, std::vector<uint16_t> *dst);

  // Dispatches shaders/cfl_predict.comp.spv. Applies the chroma-from-luma
  // prediction core to dst: for each pixel, delta =
  // ROUND_POWER_OF_TWO_SIGNED(alpha_q3 * ac_q3[r*ac_stride+c], 11) and
  // dst = clip(dst + delta, 0, (1<<bit_depth)-1). Mirrors AVM v1.0.0
  // av2_cfl_predict_hbd_c (av2/common/cfl.c:184) and get_scaled_luma_q0
  // (av2/common/cfl.h:185, CFL_ADD_BITS_ALPHA=5).
  // ac_q3 must hold (height-1)*ac_stride + width samples; width, height > 0;
  // ac_stride >= width; bit_depth is 8/10/12; dst_stride >= width.
  // dest holds height * dst_stride samples and is resized if smaller.
  bool HighbdCflPredict(const std::vector<int16_t> &ac_q3, int ac_stride,
                         int width, int height, int alpha_q3, int bit_depth,
                         int dst_stride, std::vector<uint16_t> *dst);

  // Dispatches shaders/cfl_predict.comp.spv in luma-input mode. Computes the
  // CFL AC from a 4:2:0 luma block (2*chroma_width x 2*chroma_height) and
  // applies it to dst in one dispatch:
  //   filter_type 0: 2x2 average, q3 = (p00+p01+p10+p11) << 1
  //                  (av2/common/cfl.c:646 cfl_luma_subsampling_420_hbd_c)
  //   filter_type 1: 1-2-1 filter (cfl.c:677)
  //   filter_type 2: colocated filter (cfl.c:661)
  //   then avg = (sum + 1<<(num_pel_log2-1)) >> num_pel_log2,
  //   ac = q3 - avg, delta = ROUND_POWER_OF_TWO_SIGNED(alpha_q3 * ac, 11),
  //   dst = clip(dst + delta, 0, (1<<bit_depth)-1).
  // chroma_width/chroma_height must be in {4,8,16,32,64}; luma_stride >=
  // 2*chroma_width and luma.size() >= (2*chroma_height-1)*luma_stride +
  // 2*chroma_width. filter_type is 0, 1 or 2. bit_depth is 8/10/12 and
  // dst_stride >= chroma_width.
  bool HighbdCflPredictLuma(const std::vector<uint16_t> &luma, int luma_stride,
                             int chroma_width, int chroma_height,
                             int filter_type, int alpha_q3, int bit_depth,
                             int dst_stride, std::vector<uint16_t> *dst);

  // Dispatches the build-time SPIR-V shader shaders/quantize.comp.spv.
  // Mirrors AVM v1.0.0 avm_highbd_quantize_b_c (avm_dsp/quantize.c:204) with
  // qm_ptr/iqm_ptr = NULL. coeff and scan must hold at least n_coeffs entries;
  // n_coeffs must be in [1, 4096], log_scale in [0, 2], and scan must be a
  // permutation of [0, n_coeffs). qcoeff and dqcoeff are resized to n_coeffs.
  // Returns false with last_error() set on failure.
  bool HighbdQuantizeB(const std::vector<int32_t> &coeff,
                         const std::vector<int32_t> &scan, int n_coeffs,
                         const std::array<int32_t, 2> &zbin,
                         const std::array<int32_t, 2> &rnd,
                         const std::array<int32_t, 2> &quant,
                         const std::array<int32_t, 2> &quant_shift,
                         const std::array<int32_t, 2> &dequant,
                         int log_scale, std::vector<int32_t> *qcoeff,
                         std::vector<int32_t> *dqcoeff, uint16_t *eob,
                         bool adaptive = false);

  // Dispatches the build-time SPIR-V shader shaders/dc_pred.comp.spv.
  // above must hold at least width samples, left at least height samples,
  // dst_stride >= width, bit_depth in {8, 10, 12}, and dst at least
  // height * dst_stride samples (it is grown if smaller). Active pixels are
  // overwritten; padding columns are preserved. Mirrors AVM v1.0.0
  // avm_highbd_dc_predictor_<W>x<H>_c (avm_dsp/intrapred.c).
  bool HighbdDcPredictor(const std::vector<uint16_t> &above,
                          const std::vector<uint16_t> &left, int width,
                          int height, int bit_depth, int dst_stride,
                          std::vector<uint16_t> *dst);

 private:
  struct Impl;
  Impl *impl_;

  bool DispatchIdtx(const std::vector<int32_t> &input, int in_stride,
                      int size, int bit_depth, bool inverse, int out_stride,
                      std::vector<int32_t> *output);

  bool DispatchIdtxRect(const std::vector<int32_t> &input, int in_stride,
                          int width, int height, int bit_depth, bool inverse,
                          int out_stride, int scale_w, int scale_h, int shift1,
                          int shift2, std::vector<int32_t> *output);

  bool DispatchDctRect(const std::vector<int32_t> &input, int in_stride,
                         int width, int height, int bit_depth, bool inverse,
                         int out_stride, std::vector<int32_t> *output);

  bool DispatchCfl(const std::vector<int32_t> &input, int in_stride,
                     int width, int height, int alpha_q3, int bit_depth,
                     bool is_luma, int filter_type, int out_stride,
                     std::vector<int32_t> *output);
};

}  // namespace av2vk

#endif  // AV2VK_VK_COMPUTE_H_
