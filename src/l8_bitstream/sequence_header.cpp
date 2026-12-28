// l8_bitstream: AV2 sequence header OBU payload writer.
//
// Ported from AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance for
// Open Media):
//   av2/encoder/bitstream.c
//     av2_write_sequence_header_obu          (line 5992)
//     write_profile / write_seq_chroma_format / write_bitdepth
//     write_chroma_format_bitdepth / av2_write_conformance_window
//     write_sequence_header                  (line 4898)
//     write_sequence_partition_group_tool_flags / write_sb_size
//     write_sequence_segment_tool_flags
//     write_sequence_intra_group_tool_flags
//     write_sequence_inter_group_tool_flags
//     write_sequence_scc_group_tool_flags
//     write_sequence_transform_quant_entropy_group_tool_flags
//     write_sequence_filter_group_tool_flags
//     write_sequence_tile_config
//   av2/common/blockd.h CHROMA_FORMAT_* enum
//   av2/common/enums.h constants (BLOCK_* enum, PROFILE_BITS, LEVEL_BITS,
//     TLAYER_BITS, MLAYER_BITS, SEQ_LEVEL_4_0, MIN/MAX DRL bits)
//   av2/common/av2_common_int.h DELTA_DCQUANT_* and CDEF_ON_SKIP_TXFM_*
//   av2/common/restoration.h DEF_UV_LR_TOOLS_DISABLE_MASK
//   av2/encoder/bitstream.c uses avm_wb_* bit writer functions, mapped to
//   av2vk::BitWriter.
#include "av2vk/sequence_header.h"

#include <cstdint>
#include <string>

namespace av2vk {
namespace {

constexpr int kProfileBits = 5;
constexpr int kLevelBits = 5;
constexpr int kTlayerBits = 2;
constexpr int kMlayerBits = 3;
constexpr int kSeqLevel4_0 = 4;

constexpr int kMinMaxDrlBits = 1;
constexpr int kMaxMaxDrlBits = 5;      // MAX_REF_MV_STACK_SIZE - 1
constexpr int kMinMaxIbcDrlBits = 1;
constexpr int kMaxMaxIbcDrlBits = 3;   // MAX_REF_BV_STACK_SIZE - 1

constexpr int kDeltaDcquantBits = 5;
constexpr int kDeltaDcquantMin = -23;  // DELTA_DCQUANT_MAX - (1<<5) + 1

constexpr int kInterIntra = 1;
constexpr int kWarpDelta = 3;
constexpr int kMotionModes = 5;

constexpr int kDrlReorderDisabled = 0;
constexpr int kDrlReorderConstraint = 1;

constexpr int kRestorePcWiener = 1;
constexpr int kRestoreSwitchableTypes = 3;
constexpr int kDefUvLrToolsDisableMask = (1 << kRestorePcWiener);

constexpr int kTcqDisable = 0;
constexpr int kCdefOnSkipTxfmAlwaysOn = 1;

bool Fail(std::string *error, const char *message) {
  if (error != nullptr) *error = message;
  return false;
}

int ChromaFormatIdc(const SequenceHeader &seq, bool *ok) {
  *ok = true;
  if (seq.monochrome) return 1;             // CHROMA_FORMAT_400
  if (seq.subsampling_x == 1 && seq.subsampling_y == 1) return 0;  // 420
  if (seq.subsampling_x == 1 && seq.subsampling_y == 0) return 3;  // 422
  if (seq.subsampling_x == 0 && seq.subsampling_y == 0) return 2;  // 444
  *ok = false;
  return -1;
}

int BitDepthIndex(int bit_depth) {
  // av2_get_index_from_bitdepth: 10 -> 0, 8 -> 1, 12 -> 2.
  if (bit_depth == 10) return 0;
  if (bit_depth == 8) return 1;
  if (bit_depth == 12) return 2;
  return -1;
}

int CeilLog2(unsigned int x) {
  int log = 0;
  if (x > 1) {
    --x;
    while (x != 0) {
      x >>= 1;
      ++log;
    }
  }
  return log;
}

bool WriteGroupToolFlags(const SequenceHeader &seq, BitWriter *w,
                           std::string *error) {
  const bool single = seq.single_picture_header_flag;

  // ---- Partition group: write_sequence_partition_group_tool_flags ----
  // write_sb_size
  if (seq.sb_size != SequenceHeader::kBlock256x256 &&
      seq.sb_size != SequenceHeader::kBlock128x128 &&
      seq.sb_size != SequenceHeader::kBlock64x64) {
    return Fail(error, "sb_size must be 12 (64x64), 15 (128x128) or 18 (256x256)");
  }
  const bool is_256 = seq.sb_size == SequenceHeader::kBlock256x256;
  w->WriteBit(is_256);
  if (!is_256) {
    w->WriteBit(seq.sb_size == SequenceHeader::kBlock128x128);
  }
  if (!seq.monochrome) w->WriteBit(seq.enable_sdp);
  if (seq.enable_sdp) {
    if (single) {
      if (seq.enable_extended_sdp) {
        return Fail(error, "single_picture_header_flag requires enable_extended_sdp == 0");
      }
    } else {
      w->WriteBit(seq.enable_extended_sdp);
    }
  }
  w->WriteBit(seq.enable_ext_partitions);
  if (seq.enable_ext_partitions) w->WriteBit(seq.enable_uneven_4way_partitions);
  const bool aspect_lt2 = seq.max_pb_aspect_ratio_log2_m1 < 2;
  w->WriteBit(aspect_lt2);
  if (aspect_lt2) w->WriteBit(seq.max_pb_aspect_ratio_log2_m1);

  // ---- Segment group: write_sequence_segment_tool_flags ----
  w->WriteBit(seq.enable_ext_seg);
  w->WriteBit(seq.seq_seg_info_present_flag);
  if (seq.seq_seg_info_present_flag) {
    return Fail(error, "sequence segment info is not implemented");
  }

  // ---- Intra group: write_sequence_intra_group_tool_flags ----
  w->WriteBit(seq.enable_intra_dip);
  w->WriteBit(seq.enable_intra_edge_filter);
  w->WriteBit(seq.enable_mrls);
  w->WriteBit(seq.enable_cfl_intra);
  if (!seq.monochrome) w->WriteLiteral(seq.cfl_ds_filter_index, 2);
  w->WriteBit(seq.enable_mhccp);
  w->WriteBit(seq.enable_ibp);

  // ---- Inter group: write_sequence_inter_group_tool_flags ----
  if (!single) {
    if ((seq.seq_enabled_motion_modes & 1) == 0) {
      return Fail(error, "seq_enabled_motion_modes must include SIMPLE_TRANSLATION");
    }
    bool motion_mode_enabled = false;
    bool warp_delta_enabled = false;
    for (int motion_mode = kInterIntra; motion_mode < kMotionModes; ++motion_mode) {
      const int enabled =
          (seq.seq_enabled_motion_modes & (1 << motion_mode)) != 0 ? 1 : 0;
      w->WriteBit(enabled);
      motion_mode_enabled = motion_mode_enabled || enabled != 0;
      if (motion_mode == kWarpDelta && enabled) warp_delta_enabled = true;
    }
    if (motion_mode_enabled) w->WriteBit(seq.seq_frame_motion_modes_present_flag);
    if (warp_delta_enabled) w->WriteBit(seq.enable_six_param_warp_delta);
    w->WriteBit(seq.enable_masked_compound);
    w->WriteBit(seq.order_hint_enable_ref_frame_mvs);
    if (seq.order_hint_enable_ref_frame_mvs) {
      w->WriteBit(seq.order_hint_reduced_ref_frame_mvs_mode);
    }
    w->WriteLiteral(seq.order_hint_bits_minus_1, 4);
  }
  w->WriteBit(seq.enable_refmvbank);
  const bool is_drl_reorder_disable =
      seq.enable_drl_reorder == kDrlReorderDisabled;
  w->WriteBit(is_drl_reorder_disable);
  if (!is_drl_reorder_disable) {
    w->WriteBit(seq.enable_drl_reorder == kDrlReorderConstraint);
  }
  if (single) {
    if (seq.enable_explicit_ref_frame_map || seq.ref_frames != 2 ||
        seq.number_of_bits_for_lt_frame_id != 0 ||
        seq.def_max_drl_bits != kMinMaxDrlBits ||
        seq.allow_frame_max_drl_bits) {
      return Fail(error, "single_picture_header_flag constraints not met (explicit ref map / ref_frames / lt frame id / max DRL bits)");
    }
  } else {
    w->WriteBit(seq.enable_explicit_ref_frame_map);
    const bool signal_dpb_explicit = seq.ref_frames != 8;
    w->WriteBit(signal_dpb_explicit);
    if (signal_dpb_explicit) w->WriteLiteral(seq.ref_frames - 1, 4);
    w->WriteLiteral(seq.number_of_bits_for_lt_frame_id, 3);
    w->WritePrimitiveQuniform(
        static_cast<uint16_t>(kMaxMaxDrlBits - kMinMaxDrlBits + 1),
        static_cast<uint16_t>(seq.def_max_drl_bits - kMinMaxDrlBits));
    w->WriteBit(seq.allow_frame_max_drl_bits);
  }
  w->WritePrimitiveQuniform(
      static_cast<uint16_t>(kMaxMaxIbcDrlBits - kMinMaxIbcDrlBits + 1),
      static_cast<uint16_t>(seq.def_max_bvp_drl_bits - kMinMaxIbcDrlBits));
  w->WriteBit(seq.allow_frame_max_bvp_drl_bits);

  if (single) {
    if (seq.num_same_ref_compound != 0 || seq.enable_tip != 0) {
      return Fail(error, "single_picture_header_flag constraints not met (same ref compound / TIP)");
    }
  } else {
    w->WriteLiteral(seq.num_same_ref_compound, 2);
    w->WriteBit(seq.enable_tip != 0);
  }
  if (seq.enable_tip != 0) w->WriteBit(seq.enable_tip != 1);
  if (seq.enable_tip != 0) w->WriteBit(seq.enable_tip_hole_fill);
  if (single) {
    if (seq.enable_mv_traj) {
      return Fail(error, "single_picture_header_flag requires enable_mv_traj == 0");
    }
  } else {
    w->WriteBit(seq.enable_mv_traj);
  }
  w->WriteBit(seq.enable_bawp);
  if (single) {
    if (seq.enable_cwp || seq.enable_imp_msk_bld) {
      return Fail(error, "single_picture_header_flag requires enable_cwp == 0 and enable_imp_msk_bld == 0");
    }
  } else {
    w->WriteBit(seq.enable_cwp);
    w->WriteBit(seq.enable_imp_msk_bld);
  }
  if (single) {
    if (seq.enable_lf_sub_pu) {
      return Fail(error, "single_picture_header_flag requires enable_lf_sub_pu == 0");
    }
  } else {
    w->WriteBit(seq.enable_lf_sub_pu);
  }
  if (seq.enable_tip == 1 && seq.enable_lf_sub_pu) {
    w->WriteBit(seq.enable_tip_explicit_qp);
  }
  if (single) {
    if (seq.enable_opfl_refine != 0 || seq.enable_refinemv) {
      return Fail(error, "single_picture_header_flag requires OPFL/refineMV disabled");
    }
  } else {
    w->WriteLiteral(seq.enable_opfl_refine, 2);
    w->WriteBit(seq.enable_refinemv);
  }
  if (seq.enable_tip != 0 &&
      (seq.enable_opfl_refine != 0 || seq.enable_refinemv)) {
    w->WriteBit(seq.enable_tip_refinemv);
  }
  if (single) {
    if (seq.enable_bru != 0 || seq.enable_adaptive_mvd ||
        seq.enable_mvd_sign_derive || seq.enable_flex_mvres) {
      return Fail(error, "single_picture_header_flag requires BRU/adaptive MVD/sign derive/flex MV res disabled");
    }
  } else {
    w->WriteBit(seq.enable_bru > 0);
    w->WriteBit(seq.enable_adaptive_mvd);
    w->WriteBit(seq.enable_mvd_sign_derive);
    w->WriteBit(seq.enable_flex_mvres);
  }
  if (single) {
    if (seq.enable_global_motion) {
      return Fail(error, "single_picture_header_flag requires enable_global_motion == 0");
    }
  } else {
    w->WriteBit(seq.enable_global_motion);
  }
  if (single) {
    if (seq.enable_short_refresh_frame_flags) {
      return Fail(error, "single_picture_header_flag requires enable_short_refresh_frame_flags == 0");
    }
  } else {
    w->WriteBit(seq.enable_short_refresh_frame_flags);
  }

  // ---- SCC group: write_sequence_scc_group_tool_flags ----
  if (!single) {
    if (seq.force_screen_content_tools == 2) {
      w->WriteBit(1);
    } else {
      w->WriteBit(0);
      w->WriteBit(seq.force_screen_content_tools);
    }
    if (seq.force_screen_content_tools > 0) {
      if (seq.force_integer_mv == 2) {
        w->WriteBit(1);
      } else {
        w->WriteBit(0);
        w->WriteBit(seq.force_integer_mv);
      }
    }
  }

  // ---- Transform / quant / entropy group ----
  w->WriteBit(seq.enable_fsc);
  if (!seq.enable_fsc) w->WriteBit(seq.enable_idtx_intra);
  w->WriteBit(seq.enable_ist);
  w->WriteBit(seq.enable_inter_ist);
  if (!seq.monochrome) w->WriteBit(seq.enable_chroma_dctonly);
  if (single) {
    if (seq.enable_inter_ddt) {
      return Fail(error, "single_picture_header_flag requires enable_inter_ddt == 0");
    }
  } else {
    w->WriteBit(seq.enable_inter_ddt);
  }
  w->WriteBit(seq.reduced_tx_part_set);
  if (!seq.monochrome) w->WriteBit(seq.enable_cctx);
  const int enable_tcq = seq.enable_tcq;
  w->WriteBit(enable_tcq != 0);
  if (enable_tcq) {
    const int choose_tcq_per_frame = enable_tcq - 1;
    if (single) {
      if (choose_tcq_per_frame != 0) {
        return Fail(error, "single_picture_header_flag requires enable_tcq in {0,1}");
      }
    } else {
      w->WriteLiteral(choose_tcq_per_frame, 1);
    }
  }
  if (enable_tcq == kTcqDisable || enable_tcq >= 2) {
    w->WriteBit(seq.enable_parity_hiding);
  }
  if (single) {
    if (!seq.enable_avg_cdf || !seq.avg_cdf_type) {
      return Fail(error, "single_picture_header_flag requires enable_avg_cdf == 1 and avg_cdf_type == 1");
    }
  } else {
    w->WriteBit(seq.enable_avg_cdf);
    if (seq.enable_avg_cdf) w->WriteBit(seq.avg_cdf_type);
  }
  if (!seq.monochrome) w->WriteBit(seq.separate_uv_delta_q);
  w->WriteBit(seq.equal_ac_dc_q);
  if (!seq.equal_ac_dc_q) {
    w->WriteUnsignedLiteral(
        static_cast<uint32_t>(seq.base_y_dc_delta_q - kDeltaDcquantMin),
        kDeltaDcquantBits);
    w->WriteBit(seq.y_dc_delta_q_enabled);
  } else if (seq.base_y_dc_delta_q != 0 || seq.y_dc_delta_q_enabled) {
    return Fail(error, "equal_ac_dc_q requires base_y_dc_delta_q == 0 and y_dc_delta_q_enabled == 0");
  }
  if (!seq.monochrome) {
    if (!seq.equal_ac_dc_q) {
      w->WriteUnsignedLiteral(
          static_cast<uint32_t>(seq.base_uv_dc_delta_q - kDeltaDcquantMin),
          kDeltaDcquantBits);
      w->WriteBit(seq.uv_dc_delta_q_enabled);
    } else if (seq.base_uv_dc_delta_q != seq.base_uv_ac_delta_q ||
               seq.uv_dc_delta_q_enabled) {
      return Fail(error, "equal_ac_dc_q requires base_uv_dc_delta_q == base_uv_ac_delta_q and uv_dc_delta_q_enabled == 0");
    }
    w->WriteUnsignedLiteral(
        static_cast<uint32_t>(seq.base_uv_ac_delta_q - kDeltaDcquantMin),
        kDeltaDcquantBits);
    w->WriteBit(seq.uv_ac_delta_q_enabled);
  }

  // ---- Filter group: write_sequence_filter_group_tool_flags ----
  w->WriteBit(seq.disable_loopfilters_across_tiles);
  w->WriteBit(seq.enable_cdef);
  w->WriteBit(seq.enable_gdf);
  if (seq.enable_gdf && seq.sb_size != SequenceHeader::kBlock256x256 &&
      seq.sb_size != SequenceHeader::kBlock128x128) {
    w->WriteBit(seq.gdf_unit_matches_sb_size);
  }
  w->WriteBit(seq.enable_restoration);
  if (seq.enable_restoration) {
    for (int i = 1; i < kRestoreSwitchableTypes; ++i) {
      w->WriteBit((seq.lr_tools_disable_mask[0] >> i) & 1);
    }
    const bool uv_neq_y =
        seq.lr_tools_disable_mask[1] !=
        (seq.lr_tools_disable_mask[0] | kDefUvLrToolsDisableMask);
    w->WriteBit(uv_neq_y);
    if (uv_neq_y) {
      for (int i = 1; i < kRestoreSwitchableTypes; ++i) {
        if (kDefUvLrToolsDisableMask & (1 << i)) continue;
        w->WriteBit((seq.lr_tools_disable_mask[1] >> i) & 1);
      }
    }
  }
  w->WriteBit(seq.enable_ccso);
  if (seq.enable_ccso) w->WriteBit(seq.ccso_unit_matches_sb_size);
  if (single) {
    if (seq.enable_cdef_on_skip_txfm != 2) {
      return Fail(error, "single_picture_header_flag requires enable_cdef_on_skip_txfm == ADAPTIVE (2)");
    }
  } else {
    const bool is_always_on =
        seq.enable_cdef_on_skip_txfm == kCdefOnSkipTxfmAlwaysOn;
    w->WriteBit(is_always_on);
    if (!is_always_on) w->WriteBit(seq.enable_cdef_on_skip_txfm == 0);
  }
  w->WriteLiteral(seq.df_par_bits_minus2, 2);

  // ---- Tile config: write_sequence_tile_config ----
  w->WriteBit(seq.seq_tile_info_present_flag);
  if (seq.seq_tile_info_present_flag) {
    return Fail(error, "sequence tile info (seq_tile_info_present_flag) is not implemented");
  }
  return true;
}

}  // namespace

bool WriteSequenceHeader(const SequenceHeader &seq, BitWriter *writer,
                           std::string *error) {
  if (writer == nullptr) return Fail(error, "writer is null");
  if (error != nullptr) error->clear();

  // av2_write_sequence_header_obu
  writer->WriteUvlc(static_cast<uint32_t>(seq.seq_header_id));
  writer->WriteLiteral(seq.seq_profile_idc, kProfileBits);  // write_profile
  writer->WriteBit(seq.single_picture_header_flag);
  writer->WriteLiteral(seq.seq_max_level_idx, kLevelBits);  // write_bitstream_level
  if (seq.seq_max_level_idx >= kSeqLevel4_0 && !seq.single_picture_header_flag) {
    writer->WriteBit(seq.seq_tier);
  }

  // write_chroma_format_bitdepth
  bool chroma_ok = false;
  const int chroma_format_idc = ChromaFormatIdc(seq, &chroma_ok);
  if (!chroma_ok) return Fail(error, "unsupported chroma subsampling/format combination");
  writer->WriteUvlc(static_cast<uint32_t>(chroma_format_idc));
  const int bitdepth_lut_idx = BitDepthIndex(seq.bit_depth);
  if (bitdepth_lut_idx < 0) return Fail(error, "bit_depth must be 8, 10 or 12");
  writer->WriteUvlc(static_cast<uint32_t>(bitdepth_lut_idx));

  if (!seq.single_picture_header_flag) {
    writer->WriteLiteral(seq.seq_lcr_id, 3);
    writer->WriteBit(seq.still_picture);
    writer->WriteLiteral(seq.max_tlayer_id, kTlayerBits);
    writer->WriteLiteral(seq.max_mlayer_id, kMlayerBits);
    if (seq.max_mlayer_id > 0) {
      const int n = CeilLog2(static_cast<unsigned int>(seq.max_mlayer_id + 1));
      writer->WriteLiteral(seq.seq_max_mlayer_cnt - 1, n);
    }
    writer->WriteBit(seq.monotonic_output_order_flag);
  }

  writer->WriteLiteral(seq.num_bits_width - 1, 4);
  writer->WriteLiteral(seq.num_bits_height - 1, 4);
  writer->WriteLiteral(seq.max_frame_width - 1, seq.num_bits_width);
  writer->WriteLiteral(seq.max_frame_height - 1, seq.num_bits_height);

  // av2_write_conformance_window
  writer->WriteBit(seq.conf_win_enabled_flag);
  if (seq.conf_win_enabled_flag) {
    writer->WriteUvlc(static_cast<uint32_t>(seq.conf_win_left_offset));
    writer->WriteUvlc(static_cast<uint32_t>(seq.conf_win_right_offset));
    writer->WriteUvlc(static_cast<uint32_t>(seq.conf_win_top_offset));
    writer->WriteUvlc(static_cast<uint32_t>(seq.conf_win_bottom_offset));
  }

  if (seq.single_picture_header_flag) {
    if (seq.seq_max_display_model_info_present_flag ||
        seq.decoder_model_info_present_flag) {
      return Fail(error, "single_picture_header_flag requires decoder/display model info absent");
    }
  } else {
    writer->WriteBit(seq.seq_max_display_model_info_present_flag);
    if (seq.seq_max_display_model_info_present_flag) {
      writer->WriteLiteral(seq.seq_max_initial_display_delay_minus_1, 4);
    }
    writer->WriteBit(seq.decoder_model_info_present_flag);
    if (seq.decoder_model_info_present_flag) {
      writer->WriteUnsignedLiteral(seq.num_units_in_decoding_tick, 32);
      writer->WriteBit(seq.seq_max_decoder_model_present_flag);
      if (seq.seq_max_decoder_model_present_flag) {
        writer->WriteUvlc(seq.seq_max_decoder_buffer_delay);
        writer->WriteUvlc(seq.seq_max_encoder_buffer_delay);
        writer->WriteBit(seq.seq_max_low_delay_mode_flag);
      }
    }
  }

  if (seq.max_mlayer_id > 0) {
    writer->WriteBit(seq.mlayer_dependency_present_flag);
    if (seq.mlayer_dependency_present_flag) {
      return Fail(error, "mlayer dependency info is not implemented");
    }
  }
  if (seq.max_tlayer_id > 0) {
    writer->WriteBit(seq.tlayer_dependency_present_flag);
    if (seq.tlayer_dependency_present_flag) {
      if (seq.max_mlayer_id > 0) {
        writer->WriteBit(seq.multi_tlayer_dependency_map_present_flag);
      }
      return Fail(error, "tlayer dependency info is not implemented");
    }
  }

  if (!WriteGroupToolFlags(seq, writer, error)) return false;

  writer->WriteBit(seq.film_grain_params_present);
  writer->WriteBit(seq.seq_extension_present_flag);
  if (seq.seq_extension_present_flag) {
    return Fail(error, "sequence header extension is not implemented");
  }
  writer->AddTrailingBits();
  return true;
}

bool AppendSequenceHeaderObu(const SequenceHeader &seq,
                              std::vector<uint8_t> *out,
                              std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  BitWriter writer;
  if (!WriteSequenceHeader(seq, &writer, error)) return false;
  return AppendObu(1, 0, 0, writer.buffer().data(), writer.buffer().size(), out);
}

bool AppendStillPicturePrefix(const SequenceHeader &seq,
                               std::vector<uint8_t> *out,
                               std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  std::vector<uint8_t> tmp;
  if (!AppendTemporalDelimiterObu(&tmp)) {
    return Fail(error, "failed to write temporal delimiter OBU");
  }
  if (!AppendSequenceHeaderObu(seq, &tmp, error)) return false;
  out->insert(out->end(), tmp.begin(), tmp.end());
  return true;
}

}  // namespace av2vk
