// Pipeline layer (l6_pipeline) for the AV2 Vulkan encoder.
// First composed encoder path: intra DC prediction -> residual -> FDCT4x4 ->
// quantization -> inverse transform reconstruction for one 4x4 block.
#ifndef AV2VK_BLOCK_ENCODE_H_
#define AV2VK_BLOCK_ENCODE_H_

#include <array>
#include <cstdint>
#include <vector>

#include "av2vk/vk_compute.h"

namespace av2vk {

enum class IntraTransformType : int32_t {
  kDctDct = 0,
  kIdtx = 1,
};

struct IntraBlock4x4Params {
  int bit_depth = 8;
  int log_scale = 0;
  std::array<int32_t, 2> zbin = {0, 0};
  std::array<int32_t, 2> rnd = {0, 0};
  std::array<int32_t, 2> quant = {0, 0};
  std::array<int32_t, 2> quant_shift = {0, 0};
  std::array<int32_t, 2> dequant = {0, 0};
  std::vector<int32_t> scan;  // at least 16 entries
  // true: lossless inverse (IWHT4x4); false: general inverse DCT_DCT.
  bool lossless = true;
  // true: use AVM adaptive quantization (qm_ptr/iqm_ptr are still NULL).
  bool adaptive_quant = false;
  // DCT_DCT (default) or IDTX. IDTX is available for square block sizes 4..32;
  // AVM has no IDTX kernel for 64x64. Lossless 4x4 uses FWHT regardless.
  IntraTransformType transform_type = IntraTransformType::kDctDct;
  // DC-family predictor for the block. Interior blocks use kDc; the frame
  // loop selects kDc128/kDcLeft/kDcTop at frame boundaries.
  IntraPredictorMode predictor_mode = IntraPredictorMode::kDc;
};

struct IntraBlock4x4Result {
  std::vector<uint16_t> prediction;  // 16, stride 4
  std::vector<int32_t> coeff;        // 16
  std::vector<int32_t> qcoeff;       // 16
  std::vector<int32_t> dqcoeff;      // 16
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 16, stride 4
};

struct IntraBlock8x8Result {
  std::vector<uint16_t> prediction;  // 64, stride 8
  std::vector<int32_t> coeff;        // 64
  std::vector<int32_t> qcoeff;       // 64
  std::vector<int32_t> dqcoeff;      // 64
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 64, stride 8
};

struct IntraBlock16x16Result {
  std::vector<uint16_t> prediction;  // 256, stride 16
  std::vector<int32_t> coeff;        // 256
  std::vector<int32_t> qcoeff;       // 256
  std::vector<int32_t> dqcoeff;      // 256
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 256, stride 16
};

struct IntraBlock32x32Result {
  std::vector<uint16_t> prediction;  // 1024, stride 32
  std::vector<int32_t> coeff;        // 1024
  std::vector<int32_t> qcoeff;       // 1024
  std::vector<int32_t> dqcoeff;      // 1024
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 1024, stride 32
};

struct IntraBlock64x64Result {
  std::vector<uint16_t> prediction;  // 4096, stride 64
  std::vector<int32_t> coeff;        // 1024 packed low-frequency coefficients
  std::vector<int32_t> qcoeff;       // 1024
  std::vector<int32_t> dqcoeff;      // 1024
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // 4096, stride 64
};

struct IntraBlockDrResult {
  int width = 0;
  int height = 0;
  std::vector<uint16_t> prediction;  // width * height
  std::vector<int32_t> coeff;        // ncoeff (area, or 1024 for 64x64)
  std::vector<int32_t> qcoeff;       // ncoeff
  std::vector<int32_t> dqcoeff;      // ncoeff
  uint16_t eob = 0;
  std::vector<uint16_t> recon;       // width * height
};

// Runs the composed 4x4 intra encode path on Vulkan:
//   1. HighbdDcPredictor(4x4) -> prediction
//   2. residual = src - prediction
//   3. Fdct4x4(residual, stride 4) -> coeff
//   4. HighbdQuantizeB(coeff, scan, 16, ..., adaptive_quant) -> qcoeff,
//      dqcoeff, eob
//   5. reconstruction starting from prediction:
//      lossless=true  -> HighbdIwht4x4(dqcoeff, eob, bit_depth, 4)
//      lossless=false -> HighbdIdct4x4Add(dqcoeff, bit_depth, 4)
// Every stage is bit-exact with the pinned AVM v1.0.0 CPU functions named in
// docs/avm_block_encode_2026-12-27.md. Returns false with compute->last_error()
// set on failure.
bool EncodeIntraBlock4x4(VulkanCompute *compute,
                           const std::vector<uint16_t> &src,
                           const std::vector<uint16_t> &above,
                           const std::vector<uint16_t> &left,
                           const IntraBlock4x4Params &params,
                           IntraBlock4x4Result *result);

// Runs the composed 8x8 intra encode path on Vulkan (non-lossless only):
//   1. HighbdIntraPredictor(8x8) with params.predictor_mode (kDc default)
//   2. residual = src - prediction (64 int16)
//   3. HighbdFdct8x8(residual, stride 8) -> coeff
//   4. HighbdQuantizeB(coeff, params.scan, 64, ..., params.adaptive_quant)
//   5. HighbdIdct8x8Add(dqcoeff, bit_depth, 8, recon=prediction)
// src, above, left must have at least 64, 8 and 8 samples; params.scan must
// have at least 64 entries. params.lossless must be false (8x8 lossless IWHT
// is not part of the port). Smooth modes need extra edge samples and are not
// supported by this 8-sample-edge entry point.
bool EncodeIntraBlock8x8(VulkanCompute *compute,
                           const std::vector<uint16_t> &src,
                           const std::vector<uint16_t> &above,
                           const std::vector<uint16_t> &left,
                           const IntraBlock4x4Params &params,
                           IntraBlock8x8Result *result);

// Runs the composed 16x16 intra encode path on Vulkan (non-lossless only):
//   1. HighbdIntraPredictor(16x16) with params.predictor_mode (kDc default)
//   2. residual = src - prediction (256 int16)
//   3. HighbdFdct16x16(residual, stride 16) -> coeff
//   4. HighbdQuantizeB(coeff, params.scan, 256, ..., params.adaptive_quant)
//   5. HighbdIdct16x16Add(dqcoeff, bit_depth, 16, recon=prediction)
// src, above, left must have at least 256, 16 and 16 samples; params.scan must
// have at least 256 entries. params.lossless must be false.
bool EncodeIntraBlock16x16(VulkanCompute *compute,
                            const std::vector<uint16_t> &src,
                            const std::vector<uint16_t> &above,
                            const std::vector<uint16_t> &left,
                            const IntraBlock4x4Params &params,
                            IntraBlock16x16Result *result);

// Runs the composed 32x32 intra encode path on Vulkan (non-lossless only):
//   1. HighbdIntraPredictor(32x32) with params.predictor_mode (kDc default)
//   2. residual = src - prediction (1024 int16)
//   3. HighbdFdct32x32(residual, stride 32) -> coeff
//   4. HighbdQuantizeB(coeff, params.scan, 1024, ..., params.adaptive_quant)
//   5. HighbdIdct32x32Add(dqcoeff, bit_depth, 32) on the prediction -> recon
// src needs at least 1024 entries, above and left at least 32, params.scan at
// least 1024 entries. params.lossless must be false.
bool EncodeIntraBlock32x32(VulkanCompute *compute,
                            const std::vector<uint16_t> &src,
                            const std::vector<uint16_t> &above,
                            const std::vector<uint16_t> &left,
                            const IntraBlock4x4Params &params,
                            IntraBlock32x32Result *result);

// Runs the composed 64x64 intra encode path on Vulkan (non-lossless only):
//   1. HighbdIntraPredictor(64x64) with params.predictor_mode (kDc default)
//   2. residual = src - prediction (4096 int16)
//   3. HighbdFdct64x64(residual, stride 64) -> 1024 packed coefficients
//   4. HighbdQuantizeB(coeff, params.scan, 1024, ..., params.adaptive_quant)
//   5. HighbdIdct64x64Add(dqcoeff, bit_depth, 64) on the prediction -> recon
// src needs at least 4096 entries, above and left at least 64, params.scan at
// least 1024 entries. params.lossless must be false.
bool EncodeIntraBlock64x64(VulkanCompute *compute,
                            const std::vector<uint16_t> &src,
                            const std::vector<uint16_t> &above,
                            const std::vector<uint16_t> &left,
                            const IntraBlock4x4Params &params,
                            IntraBlock64x64Result *result);

// Runs the composed directional intra block encode path on Vulkan for a square
// block of size 4, 8, 16, 32 or 64. Prediction uses HighbdDrIntraPredictor
// (AVM filtered directional prediction, including IDIF when use_idif is true,
// and V/H at angles 90/180). above_ext/left_ext use the HighbdIntraPredictor
// edge layout and must hold at least width + height + 3 samples. angle is
// 1..269; filter_type is 0 or 1; disable_edge_filter disables AVM edge
// filtering. params.scan must hold at least ncoeff entries (area, or 1024 for
// block size 64). params.lossless is supported only for width == 4.
bool EncodeIntraBlockDr(VulkanCompute *compute,
                          const std::vector<uint16_t> &src,
                          const std::vector<uint16_t> &above_ext,
                          const std::vector<uint16_t> &left_ext, int width,
                          int height, int angle, bool use_idif,
                          bool disable_edge_filter, int filter_type,
                          const IntraBlock4x4Params &params,
                          IntraBlockDrResult *result);

struct IntraFrameEncodeResult {
  std::vector<uint16_t> recon;  // width * height
  std::vector<int32_t> qcoeff;  // num_blocks * 16
  std::vector<uint16_t> eob;    // num_blocks
};

// Raster-order frame-level intra encode core (first working loop).
// width and height must be positive multiples of 4; src holds width * height
// luma samples. Each 4x4 block uses the DC family according to availability
// (no top/left -> dc_128, top only -> dc_top, left only -> dc_left, both ->
// dc), FDCT4x4, HighbdQuantizeB (params.adaptive_quant), and reconstruction
// (HighbdIwht4x4 if params.lossless else HighbdIdct4x4Add). Reconstructed
// pixels feed subsequent blocks' prediction. params.predictor_mode is ignored
// here (availability selects the mode). Returns false on failure.
bool EncodeIntraFrameDc4x4(VulkanCompute *compute,
                             const std::vector<uint16_t> &src, int width,
                             int height, const IntraBlock4x4Params &params,
                             IntraFrameEncodeResult *result);

struct IntraFrameMultiBlockResult {
  int block_size = 0;
  int blocks_x = 0;
  int blocks_y = 0;
  int coeffs_per_block = 0;  // block_size^2, or 1024 for block_size 64
  std::vector<uint16_t> recon;  // width * height
  std::vector<int32_t> qcoeff;  // num_blocks * coeffs_per_block
  std::vector<uint16_t> eob;    // num_blocks
  // Filled by EncodeIntraFrameSearch: chosen IntraPredictorMode per block in
  // raster order. Empty for the fixed-mode frame entry points.
  std::vector<int32_t> predictor_modes;
  // Filled by EncodeIntraFrameSearch: chosen directional angle per block
  // (0 when a non-directional mode was selected).
  std::vector<int32_t> predictor_angles;
};

// Multi-size raster-order frame-level intra encode core. width and height
// must be positive multiples of block_size, where block_size is 4, 8, 16,
// 32 or 64; src holds width * height luma samples. Each block uses the DC family
// according to availability (no top/left -> dc_128, top only -> dc_top, left
// only -> dc_left, both -> dc), the block's forward/inverse transform and
// HighbdQuantizeB with params.adaptive_quant. Reconstructed pixels feed later
// blocks' predictions. params.predictor_mode is ignored here (availability
// selects the mode). block_size == 4 supports params.lossless; larger block
// sizes require params.lossless == false. params.scan must hold at least
// coeffs_per_block entries (block_size * block_size, or 1024 for block_size
// 64 because TX_64X64 packs only the 32x32 low-frequency coefficients).
bool EncodeIntraFrameDc(VulkanCompute *compute,
                          const std::vector<uint16_t> &src, int width,
                          int height, int block_size,
                          const IntraBlock4x4Params &params,
                          IntraFrameMultiBlockResult *result);

// Directional raster-order frame-level intra encode core. width and height
// must be positive multiples of block_size (4, 8, 16, 32 or 64); src holds
// width * height luma samples. Every block is predicted with
// HighbdDrIntraPredictor using the same angle (1..269), use_idif,
// disable_edge_filter and filter_type, then transformed, quantized and
// reconstructed by EncodeIntraBlockDr. Edges are taken from the reconstructed
// frame in raster order:
//   - above pixels come from the reconstructed row above; when the block has
//     no top row, above is repeated from the first reconstructed left pixel
//     (or the AVM base-1 default when neither top nor left exists);
//   - top-right pixels are used when the reconstructed row above extends to
//     the right, otherwise the last available above pixel is repeated;
//   - left pixels come from the reconstructed column to the left; bottom-left
//     pixels are not yet reconstructed in raster order, so the last available
//     left pixel is repeated (AVM n_bottomleft_px = 0 behavior);
//   - the top-left sample is shared by both edges.
// Reconstructed pixels feed later blocks. The result metadata and qcoeff
// layout match EncodeIntraFrameDc (coeffs_per_block is area, or 1024 for
// block_size 64). params.lossless is supported only for block_size 4 and is
// incompatible with transform_type kIdtx; kIdtx is not supported for block_size
// 64. params.predictor_mode is ignored (angle selects the predictor).
bool EncodeIntraFrameDr(VulkanCompute *compute,
                          const std::vector<uint16_t> &src, int width,
                          int height, int block_size, int angle,
                          bool use_idif, bool disable_edge_filter,
                          int filter_type, const IntraBlock4x4Params &params,
                          IntraFrameMultiBlockResult *result);

// Fixed-mode raster-order frame-level intra encode core. Uses the same square
// block layout as EncodeIntraFrameDc, but predicts every block with the given
// fixed non-directional predictor:
//   IntraPredictorMode::kPaeth, kSmooth, kSmoothV, kSmoothH, kVertical, kHorizontal.
// Missing top/left edges are filled exactly as AVM's
// av2_build_intra_predictors_high_default does for the mode: when only one
// edge exists it is repeated across the missing edge; when neither exists the
// AVM base defaults are used (base=128<<(bd-8), above=base-1, left=base+1,
// top-left=base). Top-right comes from the already reconstructed row above when
// the row extends right, otherwise the last above sample is repeated;
// bottom-left is not available in raster order and repeats the last left
// sample. Reconstructed pixels feed later blocks. Non-lossless only; square
// block sizes 4/8/16/32/64; transform_type kDctDct or kIdtx (kIdtx up to 32).
// params.predictor_mode is ignored (the predictor_mode argument is used).
bool EncodeIntraFrameMode(VulkanCompute *compute,
                           const std::vector<uint16_t> &src, int width,
                           int height, int block_size,
                           IntraPredictorMode predictor_mode,
                           const IntraBlock4x4Params &params,
                           IntraFrameMultiBlockResult *result);

// Heuristic mode selection over caller-provided AVM-parity predictors.
// Predicts the block with each candidate through HighbdIntraPredictor and
// returns the candidate with minimum sum of absolute differences against src.
// Ties keep the earliest candidate. src holds width*height samples;
// above_ext/left_ext use the HighbdIntraPredictor layout and must hold at
// least width+2 / height+2 samples; bit_depth must be 8, 10 or 12.
bool SelectIntraMode(VulkanCompute *compute,
                       const std::vector<uint16_t> &src,
                       const std::vector<uint16_t> &above_ext,
                       const std::vector<uint16_t> &left_ext, int width,
                       int height, int bit_depth,
                       const std::vector<IntraPredictorMode> &candidates,
                       IntraPredictorMode *best_mode, int64_t *best_sad);

// Heuristic directional angle selection using HighbdDrIntraPredictor.
// above_ext/left_ext must hold at least width + height + 3 samples.
// use_idif selects luma IDIF vs chroma plain prediction, disable_edge_filter
// and filter_type are passed through, and angles must be in 1..269.
// Returns the minimum-SAD angle; ties keep the earliest candidate.
bool SelectDirectionalAngle(VulkanCompute *compute,
                              const std::vector<uint16_t> &src,
                              const std::vector<uint16_t> &above_ext,
                              const std::vector<uint16_t> &left_ext, int width,
                              int height, int bit_depth, bool use_idif,
                              bool disable_edge_filter, int filter_type,
                              const std::vector<int> &angles,
                              int *best_angle, int64_t *best_sad);

// Heuristic-search frame-level intra encode core. For every block it builds the
// same availability edge buffers as EncodeIntraFrameMode and selects the best
// predictor by minimum SAD among:
//   - the availability DC mode (kDc128/kDcLeft/kDcTop/kDc),
//   - kVertical when a reconstructed row above exists,
//   - kHorizontal when a reconstructed column to the left exists,
//   - kPaeth/kSmooth/kSmoothV/kSmoothH when both top and left exist,
//   - directional base angles: 45/67 when top exists, 113/135/157 when both
//     exist, and 203 when left exists (luma IDIF, edge filtering enabled,
//     filter_type 0), compared only when strictly better than the best
//     non-directional SAD.
// Selected modes are stored in result->predictor_modes; a chosen directional
// angle is stored in result->predictor_angles (0 for non-directional).
// The block is then reconstructed with that prediction and params.transform_type
// (DCT_DCT, or IDTX for sizes up to 32); non-lossless only; square block sizes
// 4/8/16/32/64. This is a heuristic SAD selection, not AVM's RD-based mode decision.
bool EncodeIntraFrameSearch(VulkanCompute *compute,
                              const std::vector<uint16_t> &src, int width,
                              int height, int block_size,
                              const IntraBlock4x4Params &params,
                              IntraFrameMultiBlockResult *result);

struct IntraYuv420FrameResult {
  IntraFrameMultiBlockResult y;
  IntraFrameMultiBlockResult u;
  IntraFrameMultiBlockResult v;
};

// Optional CFL parameters for the U/V planes of EncodeIntraFrameDcYuv420.
// When use_cfl_u/v is true, each chroma block first gets the DC-family
// prediction and then applies HighbdCflPredictLuma using the collocated
// reconstructed luma region (2*block_size square) and the constant alpha_q3.
struct IntraCflParams {
  bool use_cfl_u = false;
  bool use_cfl_v = false;
  // If true, derive alpha per chroma block from AVM's least-squares formula
  // (DeriveCflAlpha in l3_transforms) using the reconstructed luma q3 and the
  // source chroma block; alpha_u_q3/alpha_v_q3 are then ignored.
  bool auto_alpha_u = false;
  bool auto_alpha_v = false;
  int alpha_u_q3 = 0;
  int alpha_v_q3 = 0;
  int filter_type = 0;  // 0 = 2x2 average, 1 = 1-2-1, 2 = colocated
};

// 4:2:0 Y/U/V frame-level intra encode using the DC-family raster loop
// (EncodeIntraFrameDc) independently on each plane. width and height must be
// positive multiples of 2 * block_size; chroma dimensions are width/2 and
// height/2 and must be multiples of block_size. y holds width*height samples,
// u and v hold (width/2)*(height/2) samples. The same block_size, scan and
// quantization params are used for all three planes. If cfl is non-null and
// use_cfl_u/v is set, the selected chroma planes use DC prediction followed by
// the luma-input CFL predictor with the supplied alpha (constant per plane).
// The CFL block path currently supports non-lossless DCT_DCT only.
bool EncodeIntraFrameDcYuv420(VulkanCompute *compute,
                               const std::vector<uint16_t> &y,
                               const std::vector<uint16_t> &u,
                               const std::vector<uint16_t> &v, int width,
                               int height, int block_size,
                               const IntraBlock4x4Params &params,
                               IntraYuv420FrameResult *result,
                               const IntraCflParams *cfl = nullptr);

}  // namespace av2vk

#endif  // AV2VK_BLOCK_ENCODE_H_
