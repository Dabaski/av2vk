// l8_bitstream: AV2 single-picture key-frame header writer.
// Ported from AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance
// for Open Media):
//   av2/encoder/bitstream.c
//     write_tilegroup_header (:6235) first_tile_group_in_frame bit
//     write_uncompressed_header (:5194)
//     write_tile_info (:4296) / write_tile_info_max_tile (:4223)
//     write_frame_size (:4345)
//     write_screen_content_params (:5123)
//     write_intrabc_params (:5146)
//     encode_quantization (:3976) / write_delta_q (:3966)
//     encode_segmentation (:4172)
//     encode_qm_params (:4033)
//     encode_loopfilter (:3723)
//     encode_ccso (:3876) / write_ccso_offset_idx (:3869)
//   av2/encoder/bitstream.c constants: QINDEX_BITS=9 (av2/common/quant_common.h:33),
//     QINDEX_BITS_UNEXT=8 (:34), quant_sz[4][4] and
//     edge_clf_to_edge_interval[2] (av2/common/ccso.h:25,30),
//     CCSO_BAND_NUM=64 (av2/common/enums.h:148).
//
// This first slice writes the header of the first tile group for a
// single-picture key frame: first_tile_group_in_frame, cur_mfh_id, seq_header_id,
// screen-content and intrabc flags, disable_cdf_update, single-tile info,
// quantization, segmentation/qm disabled, delta-q, loopfilter, CCSO, tx_mode
// and reduced_tx_set_used. It stops before the tile payload.
#ifndef AV2VK_FRAME_HEADER_H_
#define AV2VK_FRAME_HEADER_H_

#include <cstddef>
#include <cstdint>
#include <string>

#include "av2vk/bit_writer.h"
#include "av2vk/sequence_header.h"

namespace av2vk {

constexpr int kCcsoBandNum = 64;

// Frame-level fields written by WriteKeyFrameHeader. Defaults reproduce the
// frame header of the pinned AVM v1.0.0 64x64 QP40 smoke encode
// (tests/goldens/avm_ref_64x64_qp40.ivf, OBU_CLOSED_LOOP_KEY payload prefix:
// 81 bits, ee94023b060000ab000000).
struct KeyFrameHeader {
  KeyFrameHeader();

  bool first_tile_group_in_frame = true;

  // Screen content / intrabc.
  bool allow_screen_content_tools = false;
  bool cur_frame_force_integer_mv = false;
  bool allow_intrabc = true;
  bool allow_global_intrabc = true;
  bool allow_local_intrabc = true;
  bool disable_cdf_update = false;

  // Single tile (uniform spacing, 1 column x 1 row).
  bool uniform_tile_spacing = true;

  // Quantization.
  int base_qindex = 40;

  // Delta-q.
  bool delta_q_present = false;
  int delta_q_res = 4;

  // Loop filter.
  int apply_deblocking_filter[2] = {0, 0};
  int apply_deblocking_filter_u = 0;
  int apply_deblocking_filter_v = 0;
  int delta_q_luma[2] = {0, 0};
  int delta_q_u = 0;
  int delta_q_v = 0;

  // TX.
  // AVM coded_lossless == 1 skips loopfilter/gdf/cdef (and CCSO when coded
  // lossless), skips the tx_mode bit, and requires tx_mode == ONLY_4X4 (0).
  bool coded_lossless = false;
  int tx_mode = 1;  // AVM TX_MODE_LARGEST (TX_MODE_SELECT is 2).
  int reduced_tx_set_used = 0;

  // CCSO (AVM encode_ccso and av2/common/ccso.h tables).
  bool ccso_frame_flag = true;
  bool ccso_enable[3] = {true, false, false};
  int ccso_bo_only[3] = {0, 0, 0};
  int ccso_scale_idx[3] = {0, 0, 0};
  int ccso_quant_idx[3] = {3, 0, 0};
  int ccso_ext_filter_support[3] = {5, 0, 0};
  int ccso_edge_clf[3] = {0, 0, 0};
  int ccso_max_band_log2[3] = {2, 0, 0};
  int8_t ccso_filter_offset[3][kCcsoBandNum * 16] = {};
};

// Writes the first tile group's frame header bits for a single-picture key
// frame (including the leading first_tile_group_in_frame bit, as AVM writes in
// write_tilegroup_header before write_uncompressed_header). Supports both the
// non-lossless configuration (default, matching the 81-bit AVM 64x64 QP40
// smoke artifact) and the coded_lossless configuration (matching the 21-bit
// AVM 16x16 lossless artifact).
// Returns false with *error set for features not yet implemented by this
// slice: non-single-picture sequence headers, non-first tile groups, multiple
// tiles, segmentation, quantization matrices, delta-q changes, GDF/CDEF/
// restoration, TCQ/parity hiding, film grain, and non-default sequence delta-q
// flags. frame_size_override is not written (single-picture dimensions must
// equal the sequence maximum).
bool WriteKeyFrameHeader(const SequenceHeader &seq,
                          const KeyFrameHeader &hdr, BitWriter *writer,
                          std::string *error = nullptr);

// Appends a complete OBU_CLOSED_LOOP_KEY OBU (type 4): ULEB size + OBU header +
// the frame header bits from WriteKeyFrameHeader, then zero padding to the next
// byte boundary (matching AVM's write_tilegroup_header returning
// ceil(header_bits/8) bytes and write_tilegroup_payload writing at that byte
// offset), then tile_bit_count bits from tile_data (MSB-first bit order).
// tile_data must hold at least ceil(tile_bit_count / 8) bytes. The payload is
// zero-padded to the next byte boundary if the total bit count is not
// byte-aligned.
bool AppendKeyFrameObu(const SequenceHeader &seq, const KeyFrameHeader &hdr,
                        const uint8_t *tile_data, size_t tile_bit_count,
                        std::vector<uint8_t> *out,
                        std::string *error = nullptr);

// Appends a complete still-picture AV2 payload: the temporal delimiter OBU and
// sequence header OBU (AppendStillPicturePrefix), followed by the
// OBU_CLOSED_LOOP_KEY frame OBU (AppendKeyFrameObu) with the supplied tile
// bits. The tile bits are caller-supplied; tile coding is a separate step.
bool AppendStillPictureBitstream(const SequenceHeader &seq,
                                  const KeyFrameHeader &hdr,
                                  const uint8_t *tile_data,
                                  size_t tile_bit_count,
                                  std::vector<uint8_t> *out,
                                  std::string *error = nullptr);

// Builds a complete single-frame IVF file: 32-byte IVF header
// (MakeIvfHeader(width, height, rate, scale, 1)), 12-byte IVF frame header
// with pts, then the AV2 payload from AppendStillPictureBitstream.
bool BuildIvfStillPicture(const SequenceHeader &seq,
                           const KeyFrameHeader &hdr,
                           const uint8_t *tile_data, size_t tile_bit_count,
                           uint16_t width, uint16_t height, uint32_t rate,
                           uint32_t scale, uint64_t pts,
                           std::vector<uint8_t> *out,
                           std::string *error = nullptr);

}  // namespace av2vk

#endif  // AV2VK_FRAME_HEADER_H_
