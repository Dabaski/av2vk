#ifndef AV2VK_SEQUENCE_HEADER_H_
#define AV2VK_SEQUENCE_HEADER_H_

// l8_bitstream: AV2 sequence header OBU payload writer.
// Ported from AVM v1.0.0 av2/encoder/bitstream.c av2_write_sequence_header_obu
// and its group flag helpers. Defaults below match the pinned AVM v1.0.0
// 64x64 QP40 smoke encode (single_picture_header_flag = 1).
#include <cstdint>
#include <string>
#include <vector>

#include "av2vk/bit_writer.h"

namespace av2vk {

struct SequenceHeader {
  // sb_size enum values from AVM av2/common/enums.h (BLOCK_SIZE).
  static constexpr int kBlock64x64 = 12;
  static constexpr int kBlock128x128 = 15;
  static constexpr int kBlock256x256 = 18;

  // Leading fields (av2_write_sequence_header_obu).
  int seq_header_id = 0;
  int seq_profile_idc = 0;
  bool single_picture_header_flag = true;
  int seq_max_level_idx = 0;
  int seq_tier = 0;
  int subsampling_x = 1;
  int subsampling_y = 1;
  int monochrome = 0;
  int bit_depth = 8;
  int seq_lcr_id = 0;
  bool still_picture = true;
  int max_tlayer_id = 0;
  int max_mlayer_id = 0;
  int seq_max_mlayer_cnt = 1;
  bool monotonic_output_order_flag = true;

  int num_bits_width = 6;
  int num_bits_height = 6;
  int max_frame_width = 64;
  int max_frame_height = 64;

  bool conf_win_enabled_flag = false;
  int conf_win_left_offset = 0;
  int conf_win_right_offset = 0;
  int conf_win_top_offset = 0;
  int conf_win_bottom_offset = 0;

  bool seq_max_display_model_info_present_flag = false;
  int seq_max_initial_display_delay_minus_1 = 0;
  bool decoder_model_info_present_flag = false;
  uint32_t num_units_in_decoding_tick = 0;
  bool seq_max_decoder_model_present_flag = false;
  uint32_t seq_max_decoder_buffer_delay = 0;
  uint32_t seq_max_encoder_buffer_delay = 0;
  bool seq_max_low_delay_mode_flag = false;

  bool mlayer_dependency_present_flag = false;
  bool tlayer_dependency_present_flag = false;
  bool multi_tlayer_dependency_map_present_flag = false;

  // Partition group.
  int sb_size = kBlock64x64;
  bool enable_sdp = true;
  bool enable_extended_sdp = false;
  bool enable_ext_partitions = true;
  bool enable_uneven_4way_partitions = true;
  int max_pb_aspect_ratio_log2_m1 = 2;

  // Segment group.
  bool enable_ext_seg = false;
  bool seq_seg_info_present_flag = false;

  // Intra group.
  bool enable_intra_dip = false;
  bool enable_intra_edge_filter = true;
  bool enable_mrls = true;
  bool enable_cfl_intra = true;
  int cfl_ds_filter_index = 0;
  bool enable_mhccp = true;
  bool enable_ibp = true;

  // Inter group.
  int seq_enabled_motion_modes = 0x01;
  bool seq_frame_motion_modes_present_flag = false;
  bool enable_six_param_warp_delta = false;
  bool enable_masked_compound = false;
  bool order_hint_enable_ref_frame_mvs = false;
  int order_hint_reduced_ref_frame_mvs_mode = 0;
  int order_hint_bits_minus_1 = -1;
  bool enable_refmvbank = true;
  int enable_drl_reorder = 1;  // DRL_REORDER_CONSTRAINT
  bool enable_explicit_ref_frame_map = false;
  int ref_frames = 2;
  int number_of_bits_for_lt_frame_id = 0;
  int def_max_drl_bits = 1;
  bool allow_frame_max_drl_bits = false;
  int def_max_bvp_drl_bits = 3;
  bool allow_frame_max_bvp_drl_bits = false;
  int num_same_ref_compound = 0;
  int enable_tip = 0;
  bool enable_tip_hole_fill = false;
  bool enable_mv_traj = false;
  bool enable_bawp = true;
  bool enable_cwp = false;
  bool enable_imp_msk_bld = false;
  bool enable_lf_sub_pu = false;
  bool enable_tip_explicit_qp = false;
  int enable_opfl_refine = 0;
  bool enable_refinemv = false;
  bool enable_tip_refinemv = false;
  int enable_bru = 0;
  bool enable_adaptive_mvd = false;
  bool enable_mvd_sign_derive = false;
  bool enable_flex_mvres = false;
  bool enable_global_motion = false;
  bool enable_short_refresh_frame_flags = false;

  // SCC group (non-single only).
  int force_screen_content_tools = 2;
  int force_integer_mv = 2;

  // Transform / quant / entropy group.
  bool enable_fsc = true;
  bool enable_idtx_intra = true;
  bool enable_ist = true;
  bool enable_inter_ist = true;
  bool enable_chroma_dctonly = false;
  bool enable_inter_ddt = false;
  bool reduced_tx_part_set = false;
  bool enable_cctx = true;
  int enable_tcq = 0;  // 0 = TCQ_DISABLE
  bool enable_parity_hiding = false;
  bool enable_avg_cdf = true;
  bool avg_cdf_type = true;
  bool separate_uv_delta_q = false;
  bool equal_ac_dc_q = true;
  int base_y_dc_delta_q = 0;
  int base_uv_dc_delta_q = 0;
  int base_uv_ac_delta_q = 0;
  bool y_dc_delta_q_enabled = false;
  bool uv_dc_delta_q_enabled = false;
  bool uv_ac_delta_q_enabled = false;

  // Filter group.
  bool disable_loopfilters_across_tiles = false;
  bool enable_cdef = false;
  bool enable_gdf = false;
  bool gdf_unit_matches_sb_size = false;
  bool enable_restoration = false;
  int lr_tools_disable_mask[2] = {0, 0};
  bool enable_ccso = true;
  bool ccso_unit_matches_sb_size = false;
  int enable_cdef_on_skip_txfm = 2;  // 2 = CDEF_ON_SKIP_TXFM_ADAPTIVE
  int df_par_bits_minus2 = 1;

  // Tile / film grain / extension.
  bool seq_tile_info_present_flag = false;
  bool film_grain_params_present = false;
  bool seq_extension_present_flag = false;
};

// Writes the sequence header OBU payload (no ULEB128 size field and no OBU
// header) into writer. Returns false and fills *error when the configuration
// uses an unimplemented feature (nonzero layer dependency information, tile
// info present, segment info present) or violates AVM's single-picture
// constraints.
bool WriteSequenceHeader(const SequenceHeader &seq, BitWriter *writer,
                           std::string *error = nullptr);

// Writes a complete OBU_SEQUENCE_HEADER OBU (type 1, temporal 0, layer 0)
// into *out using AppendObu (ULEB128 size + OBU header + payload).
bool AppendSequenceHeaderObu(const SequenceHeader &seq,
                              std::vector<uint8_t> *out,
                              std::string *error = nullptr);

// Appends the temporal delimiter OBU followed by the sequence header OBU
// (the complete OBU prefix before the first frame OBU).
bool AppendStillPicturePrefix(const SequenceHeader &seq,
                               std::vector<uint8_t> *out,
                               std::string *error = nullptr);

}  // namespace av2vk

#endif  // AV2VK_SEQUENCE_HEADER_H_
