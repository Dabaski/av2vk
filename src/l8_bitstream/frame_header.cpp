// l8_bitstream: AV2 single-picture key-frame header writer.
// Ported from AVM v1.0.0 av2/encoder/bitstream.c (see frame_header.h).
#include "av2vk/frame_header.h"

#include <cstring>
#include <string>

namespace av2vk {
namespace {

constexpr int kQindexBits = 9;
constexpr int kQindexBitsUnext = 8;

// av2/common/ccso.h:25
const int kQuantSz[4][4] = {
    {16, 8, 32, 0},
    {56, 40, 64, 128},
    {48, 24, 96, 192},
    {80, 112, 160, 256},
};

// av2/common/ccso.h:30
const int kEdgeClfToEdgeInterval[2] = {3, 2};

// av2/encoder/bitstream.c:3882-3883
const int kCcsoOffset[8] = {0, 1, -1, 3, -3, 7, -7, -10};
const int kCcsoScale[4] = {1, 2, 3, 4};

bool Fail(std::string *error, const char *message) {
  if (error != nullptr) *error = message;
  return false;
}

int GetMsb(uint32_t n) {
  int bits = 0;
  while (n != 0) {
    n >>= 1;
    ++bits;
  }
  return bits - 1;
}

// AVM av2/encoder/bitstream.c:3869 write_ccso_offset_idx.
void WriteCcsoOffsetIdx(BitWriter *writer, int offset_idx) {
  for (int idx = 0; idx < 7; ++idx) {
    writer->WriteBit(offset_idx != idx ? 1 : 0);
    if (offset_idx == idx) break;
  }
}

// AVM av2/encoder/bitstream.c:3876 encode_ccso for an intra-only frame with
// single_picture_header_flag == 1 (no ccso_frame_flag or reuse bits).
bool WriteCcso(const SequenceHeader &seq, const KeyFrameHeader &hdr,
                int num_planes, BitWriter *writer, std::string *error) {
  if (!seq.enable_ccso) return true;
  if (!hdr.ccso_frame_flag) {
    return Fail(error, "single-picture CCSO requires ccso_frame_flag");
  }
  for (int plane = 0; plane < num_planes; ++plane) {
    const bool enable = hdr.ccso_enable[plane];
    writer->WriteLiteral(enable ? 1 : 0, 1);
    if (!enable) continue;
    const int bo_only = hdr.ccso_bo_only[plane];
    const int scale = hdr.ccso_scale_idx[plane];
    if (bo_only != 0 && bo_only != 1) {
      return Fail(error, "ccso_bo_only must be 0 or 1");
    }
    if (scale < 0 || scale > 3) {
      return Fail(error, "ccso_scale_idx must be 0..3");
    }
    writer->WriteLiteral(bo_only, 1);
    writer->WriteLiteral(scale, 2);
    int max_band_log2 = hdr.ccso_max_band_log2[plane];
    if (bo_only) {
      if (max_band_log2 < 0 || max_band_log2 > 7) {
        return Fail(error, "ccso_max_band_log2 must be 0..7 for bo_only");
      }
      writer->WriteLiteral(max_band_log2, 3);
    } else {
      const int quant = hdr.ccso_quant_idx[plane];
      const int ext = hdr.ccso_ext_filter_support[plane];
      const int edge = hdr.ccso_edge_clf[plane];
      if (quant < 0 || quant > 3 || ext < 0 || ext > 7 ||
          edge < 0 || edge > 1 || max_band_log2 < 0 || max_band_log2 > 3) {
        return Fail(error, "invalid CCSO quant/ext/edge/max_band_log2 field");
      }
      writer->WriteLiteral(quant, 2);
      writer->WriteLiteral(ext, 3);
      if (kQuantSz[scale][quant]) {
        writer->WriteBit(edge);
      }
      writer->WriteLiteral(max_band_log2, 2);
    }
    const int max_band = 1 << max_band_log2;
    const int edge_clf = hdr.ccso_edge_clf[plane];
    const int num_intervals =
        bo_only ? 1 : kEdgeClfToEdgeInterval[edge_clf];
    for (int d0 = 0; d0 < num_intervals; ++d0) {
      for (int d1 = 0; d1 < num_intervals; ++d1) {
        for (int band_num = 0; band_num < max_band; ++band_num) {
          const int lut_idx_ext = (band_num << 4) + (d0 << 2) + d1;
          const int value = hdr.ccso_filter_offset[plane][lut_idx_ext];
          int offset_idx = -1;
          for (int idx = 0; idx < 8; ++idx) {
            if (value == kCcsoOffset[idx] * kCcsoScale[scale]) {
              offset_idx = idx;
              break;
            }
          }
          if (offset_idx < 0) {
            return Fail(error, "ccso_filter_offset is not representable");
          }
          WriteCcsoOffsetIdx(writer, offset_idx);
        }
      }
    }
  }
  return true;
}

}  // namespace

KeyFrameHeader::KeyFrameHeader() {
  // Non-zero CCSO offsets of the pinned AVM v1.0.0 64x64 QP40 smoke encode,
  // decoded from its OBU_CLOSED_LOOP_KEY payload (81-bit frame header,
  // tests/goldens/avm_ref_64x64_qp40.ivf).
  ccso_filter_offset[0][1] = -1;
  ccso_filter_offset[0][8] = -1;
  ccso_filter_offset[0][22] = 1;
  ccso_filter_offset[0][38] = 1;
  ccso_filter_offset[0][54] = 1;
}

bool WriteKeyFrameHeader(const SequenceHeader &seq,
                          const KeyFrameHeader &hdr, BitWriter *writer,
                          std::string *error) {
  if (writer == nullptr) return Fail(error, "writer is null");
  if (!seq.single_picture_header_flag) {
    return Fail(error, "only single-picture sequence headers are supported");
  }
  if (!hdr.first_tile_group_in_frame) {
    return Fail(error, "only the first tile group in a frame is supported");
  }
  if (seq.bit_depth != 8 && seq.bit_depth != 10 && seq.bit_depth != 12) {
    return Fail(error, "bit_depth must be 8, 10 or 12");
  }
  if (hdr.delta_q_present) {
    return Fail(error, "frame delta-q is not implemented");
  }
  if (seq.y_dc_delta_q_enabled || seq.uv_dc_delta_q_enabled ||
      seq.uv_ac_delta_q_enabled) {
    return Fail(error, "sequence delta-q flags are not implemented");
  }
  if (seq.enable_gdf || seq.enable_cdef || seq.enable_restoration) {
    return Fail(error, "GDF/CDEF/restoration frame header fields are not implemented");
  }
  if (seq.enable_tcq != 0 || seq.enable_parity_hiding) {
    return Fail(error, "TCQ/parity hiding frame header fields are not implemented");
  }
  if (seq.film_grain_params_present) {
    return Fail(error, "film grain is not implemented");
  }
  if (seq.allow_frame_max_drl_bits || seq.allow_frame_max_bvp_drl_bits) {
    return Fail(error, "frame DRL signalling is not implemented");
  }
  if (hdr.base_qindex < 0 ||
      hdr.base_qindex > ((1 << (seq.bit_depth == 8 ? kQindexBitsUnext
                                                   : kQindexBits)) - 1)) {
    return Fail(error, "base_qindex out of range");
  }
  if (hdr.coded_lossless) {
    if (hdr.tx_mode != 0) {
      return Fail(error, "coded_lossless requires tx_mode ONLY_4X4 (0)");
    }
  } else if (hdr.tx_mode != 1 && hdr.tx_mode != 2) {
    return Fail(error, "tx_mode must be TX_MODE_LARGEST (1) or TX_MODE_SELECT (2)");
  }
  if (hdr.reduced_tx_set_used < 0 || hdr.reduced_tx_set_used > 3) {
    return Fail(error, "reduced_tx_set_used must be 0..3");
  }
  const int num_planes = seq.monochrome ? 1 : 3;

  // write_tilegroup_header: first_tile_group_in_frame (before the uncompressed
  // header). Single-tile configuration has no further tile index bits.
  writer->WriteBit(1);

  // write_uncompressed_header: cur_mfh_id and seq_header_id (both uvlc 0).
  writer->WriteUvlc(0);
  writer->WriteUvlc(0);

  // Frame size: single_picture_header_flag implies no override bits.

  // write_screen_content_params (:5123).
  if (seq.force_screen_content_tools == 2) {
    writer->WriteBit(hdr.allow_screen_content_tools ? 1 : 0);
  } else if ((hdr.allow_screen_content_tools ? 1 : 0) !=
             (seq.force_screen_content_tools ? 1 : 0)) {
    return Fail(error, "allow_screen_content_tools conflicts with sequence");
  }
  if (hdr.allow_screen_content_tools) {
    if (seq.force_integer_mv == 2) {
      writer->WriteBit(hdr.cur_frame_force_integer_mv ? 1 : 0);
    } else if ((hdr.cur_frame_force_integer_mv ? 1 : 0) !=
               (seq.force_integer_mv ? 1 : 0)) {
      return Fail(error, "cur_frame_force_integer_mv conflicts with sequence");
    }
  }

  // write_intrabc_params (:5146).
  writer->WriteBit(hdr.allow_intrabc ? 1 : 0);
  if (hdr.allow_intrabc) {
    writer->WriteBit(hdr.allow_global_intrabc ? 1 : 0);
    if (hdr.allow_global_intrabc) {
      writer->WriteBit(hdr.allow_local_intrabc ? 1 : 0);
    }
  }

  writer->WriteBit(hdr.disable_cdf_update ? 1 : 0);

  // write_tile_info (:4296) / write_tile_info_max_tile (:4223) for 1 tile.
  writer->WriteBit(hdr.uniform_tile_spacing ? 1 : 0);

  // encode_quantization (:3976): base_qindex only (delta-q flags rejected
  // above), matching the sequence defaults.
  writer->WriteLiteral(hdr.base_qindex,
                        seq.bit_depth == 8 ? kQindexBitsUnext : kQindexBits);

  // encode_segmentation (:4172): seg->enabled = 0.
  writer->WriteBit(0);

  // encode_qm_params (:4033): using_qmatrix = 0.
  writer->WriteBit(0);

  // delta_q_present_flag is written when base_qindex > 0. The struct rejects
  // delta_q_present = true above; write 0 for non-zero base_qindex.
  if (hdr.base_qindex > 0) {
    writer->WriteBit(0);
  }

  // TCQ and parity-hiding bits are absent for the AVM default sequence flags.

  if (!hdr.coded_lossless) {
    // Loop filter (encode_loopfilter :3723). The AVM default smoke config has
    // both apply flags zero; the full field set is written when enabled.
    writer->WriteBit(hdr.apply_deblocking_filter[0] ? 1 : 0);
    writer->WriteBit(hdr.apply_deblocking_filter[1] ? 1 : 0);
    if (num_planes > 1 &&
        (hdr.apply_deblocking_filter[0] || hdr.apply_deblocking_filter[1])) {
      writer->WriteBit(hdr.apply_deblocking_filter_u ? 1 : 0);
      writer->WriteBit(hdr.apply_deblocking_filter_v ? 1 : 0);
    }
    const int df_par_bits = seq.df_par_bits_minus2 + 2;
    const int df_par_offset = 1 << (df_par_bits - 1);
    if (hdr.apply_deblocking_filter[0]) {
      const int flag = hdr.delta_q_luma[0] != 0 ? 1 : 0;
      writer->WriteBit(flag);
      if (flag) {
        writer->WriteLiteral(hdr.delta_q_luma[0] + df_par_offset, df_par_bits);
      }
    }
    if (hdr.apply_deblocking_filter[1]) {
      const int flag = hdr.delta_q_luma[1] != hdr.delta_q_luma[0] ? 1 : 0;
      writer->WriteBit(flag);
      if (flag) {
        writer->WriteLiteral(hdr.delta_q_luma[1] + df_par_offset, df_par_bits);
      }
    }
    if (hdr.apply_deblocking_filter_u) {
      const int flag = hdr.delta_q_u != 0 ? 1 : 0;
      writer->WriteBit(flag);
      if (flag) {
        writer->WriteLiteral(hdr.delta_q_u + df_par_offset, df_par_bits);
      }
    }
    if (hdr.apply_deblocking_filter_v) {
      const int flag = hdr.delta_q_v != 0 ? 1 : 0;
      writer->WriteBit(flag);
      if (flag) {
        writer->WriteLiteral(hdr.delta_q_v + df_par_offset, df_par_bits);
      }
    }

    // encode_gdf / encode_cdef / encode_restoration_mode are absent because the
    // corresponding sequence flags are validated false above.

    if (!WriteCcso(seq, hdr, num_planes, writer, error)) {
      return false;
    }
  }

  // TX mode (omitted for coded_lossless) and reduced transform set.
  if (!hdr.coded_lossless) {
    writer->WriteBit(hdr.tx_mode == 2 ? 1 : 0);
  }
  writer->WriteLiteral(hdr.reduced_tx_set_used, 2);
  return true;
}

bool AppendKeyFrameObu(const SequenceHeader &seq,
                        const KeyFrameHeader &hdr, const uint8_t *tile_data,
                        size_t tile_bit_count, std::vector<uint8_t> *out,
                        std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  if (tile_bit_count > 0 && tile_data == nullptr) {
    return Fail(error, "tile_data is null");
  }
  BitWriter writer;
  if (!WriteKeyFrameHeader(seq, hdr, &writer, error)) return false;
  // AVM's write_tilegroup_header returns ceil(bit_offset / 8) bytes and
  // write_tilegroup_payload starts the range-coded tile data at that byte
  // offset. Zero-pad the remaining bits of the header byte.
  while (!writer.is_byte_aligned()) {
    writer.WriteBit(0);
  }
  for (size_t i = 0; i < tile_bit_count; ++i) {
    const int bit = (tile_data[i / 8] >> (7 - (i % 8))) & 1;
    writer.WriteBit(bit);
  }
  return AppendObu(4, 0, 0, writer.buffer().data(), writer.bytes_written(), out);
}

bool AppendStillPictureBitstream(const SequenceHeader &seq,
                                   const KeyFrameHeader &hdr,
                                   const uint8_t *tile_data,
                                   size_t tile_bit_count,
                                   std::vector<uint8_t> *out,
                                   std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  std::vector<uint8_t> tmp;
  if (!AppendStillPicturePrefix(seq, &tmp, error)) return false;
  if (!AppendKeyFrameObu(seq, hdr, tile_data, tile_bit_count, &tmp, error)) {
    return false;
  }
  out->insert(out->end(), tmp.begin(), tmp.end());
  return true;
}

bool BuildIvfStillPicture(const SequenceHeader &seq,
                           const KeyFrameHeader &hdr,
                           const uint8_t *tile_data, size_t tile_bit_count,
                           uint16_t width, uint16_t height, uint32_t rate,
                           uint32_t scale, uint64_t pts,
                           std::vector<uint8_t> *out,
                           std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  std::vector<uint8_t> payload;
  if (!AppendStillPictureBitstream(seq, hdr, tile_data, tile_bit_count,
                                    &payload, error)) {
    return false;
  }
  std::vector<uint8_t> tmp = MakeIvfHeader(width, height, rate, scale, 1);
  AppendIvfFrame(payload.data(), payload.size(), pts, &tmp);
  out->insert(out->end(), tmp.begin(), tmp.end());
  return true;
}

}  // namespace av2vk
