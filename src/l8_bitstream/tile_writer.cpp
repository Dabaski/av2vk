// l8_bitstream: bootstrap AV2 tile writer for one flat 16x16 gray frame.
// Ported from AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance
// for Open Media):
//   av2/encoder/bitstream.c write_tilegroup_header (:6235),
//   write_uncompressed_header (:5194), write_modes (:3144), write_modes_b
//   (:2559), write_mb_modes_kf (:2239), write_intra_prediction_modes (:1541),
//   write_intra_luma_mode (:1487), write_intra_uv_mode (:1519),
//   write_dpcm_index (:1253), write_dpcm_uv_index (:1264), write_fsc_mode
//   (:1275), write_partition (:2749)
//   av2/encoder/encodetxb.c:695 av2_write_sig_txtype (txb_skip symbol)
//   av2/common/entropy_inits_modes.h: default_do_split_cdf,
//   default_dpcm_cdf, default_dpcm_uv_cdf, default_fsc_mode_cdf,
//   default_y_mode_set_cdf, default_y_mode_idx_cdf, default_uv_mode_cdf
//   av2/common/entropy_inits_coeffs.h:662 av2_default_txb_skip_cdfs,
//   :7569 av2_default_v_txb_skip_cdfs
//   av2/common/blockd.h:1736 CFL_BUF_LINE (not used here), enums.h
// CDF vectors below are the exact CDF_SIZE(n) initial states of the AVM
// entries used by the gray-frame syntax. Entries [0..n-1] are iCDF values,
// entry [n] is the adaptation counter (initially 0), entries [n+1..n+3] are
// the time-interval rate parameters (AVM_PARA*).
#include "av2vk/tile_writer.h"

#include <cstdint>
#include <string>
#include <vector>

#include "av2vk/entropy_writer.h"
#include "av2vk/frame_header.h"
#include "av2vk/sequence_header.h"

namespace av2vk {
namespace {

using CdfProb = uint16_t;

bool Fail(std::string *error, const char *message) {
  if (error != nullptr) *error = message;
  return false;
}

}  // namespace

bool EncodeFlatGrayLosslessIvf(const std::vector<uint16_t> &y,
                                const std::vector<uint16_t> &u,
                                const std::vector<uint16_t> &v,
                                int width, int height,
                                std::vector<uint8_t> *out,
                                std::string *error) {
  if (out == nullptr) return Fail(error, "out is null");
  if (width != height || (width != 16 && width != 32 && width != 64)) {
    return Fail(error, "bootstrap tile writer supports square 16, 32 or 64 frames");
  }
  const size_t luma_count = static_cast<size_t>(width) * static_cast<size_t>(height);
  const size_t chroma_count = static_cast<size_t>(width / 2) * static_cast<size_t>(height / 2);
  if (y.size() != luma_count || u.size() != chroma_count || v.size() != chroma_count) {
    return Fail(error, "plane sizes do not match the requested width/height");
  }
  for (uint16_t sample : y) {
    if (sample != 128) return Fail(error, "only constant 128 Y plane is supported");
  }
  for (uint16_t sample : u) {
    if (sample != 128) return Fail(error, "only constant 128 U plane is supported");
  }
  for (uint16_t sample : v) {
    if (sample != 128) return Fail(error, "only constant 128 V plane is supported");
  }

  // AVM default CDF entries (see file header). do_split entries depend on the
  // block size (partition context).
  // default_do_split_cdf[0][4]/[0][8]/[0][12] for 16/32/64 luma.
  CdfProb do_split_y[6] = {7807, 0, 0, 2, 3, 4};
  if (width == 32) {
    // AVM_CDF2(21934), AVM_PARA2(0, 0, 0)
    do_split_y[0] = 10834;
  } else if (width == 64) {
    // AVM_CDF2(20492), AVM_PARA2(0, 1, -1)
    do_split_y[0] = 12276;
    do_split_y[4] = 4;
    do_split_y[5] = 3;
  }
  // default_do_split_cdf[1][4]/[1][8] for 16/32 chroma.
  CdfProb do_split_c[6] = {7214, 0, 0, 2, 3, 4};
  if (width == 32) {
    // AVM_CDF2(22504), AVM_PARA2(0, 0, -1)
    do_split_c[0] = 10264;
    do_split_c[5] = 3;
  }
  // default_dpcm_cdf / default_dpcm_uv_cdf: AVM_CDF2(16384), AVM_PARA2(0,0,0)
  CdfProb dpcm_y[6] = {16384, 0, 0, 2, 3, 4};
  CdfProb dpcm_uv[6] = {16384, 0, 0, 2, 3, 4};
  // default_fsc_mode_cdf[0][4]/[0][5]: AVM_CDF2(32582)/(32691), AVM_PARA2(1,1,1)
  CdfProb fsc[6] = {186, 0, 0, 3, 4, 5};
  if (width == 32) fsc[0] = 77;
  // default_y_mode_set_cdf: AVM_CDF4(28863,31022,31724), AVM_PARA4(1,1,1)
  CdfProb y_mode_set[8] = {3905, 1746, 1044, 0, 0, 4, 5, 6};
  // default_y_mode_idx_cdf[0]: AVM_CDF8(15175,20075,21728,24098,26405,27655,28860),
  // AVM_PARA8(0, -1, 0)
  CdfProb y_mode_idx[12] = {17593, 12693, 11040, 8670, 6363, 5113, 3908, 0,
                              0, 3, 3, 5};
  // default_uv_mode_cdf[0]: AVM_CDF8(9363,20957,22865,24753,26411,27983,30428),
  // AVM_PARA8(-1, -1, -1)
  CdfProb uv_mode[12] = {23405, 11811, 9903, 8015, 6357, 4785, 2340, 0,
                           0, 2, 3, 4};
  // av2_default_txb_skip_cdfs[0][0][TX_4X4][1]:
  // AVM_CDF2(1099), AVM_PARA2(1, 1, 1)
  CdfProb txb_skip_y[6] = {31669, 0, 0, 3, 4, 5};
  // av2_default_txb_skip_cdfs[0][0][TX_4X4][6]:
  // AVM_CDF2(8898), AVM_PARA2(0, 0, -1)
  CdfProb txb_skip_u[6] = {23870, 0, 0, 2, 3, 3};
  // av2_default_v_txb_skip_cdfs[0][3]:
  // AVM_CDF2(180), AVM_PARA2(-2, 0, 0)
  CdfProb v_txb_skip[6] = {32588, 0, 0, 0, 3, 4};

  EntropyWriter writer;
  writer.Start(62025);
  writer.set_allow_update_cdf(true);

  // LUMA_PART: partition no-split, DPCM off, DC_PRED (mode index 0), FSC off
  // when signaled, then one zero-residual 4x4 txb per 4x4 luma block.
  writer.WriteSymbol(0, do_split_y, 2);
  writer.WriteSymbol(0, dpcm_y, 2);
  writer.WriteSymbol(0, y_mode_set, 4);
  writer.WriteSymbol(0, y_mode_idx, 8);
  if (width != 64) writer.WriteSymbol(0, fsc, 2);
  const int y_txb_count = (width / 4) * (height / 4);
  for (int i = 0; i < y_txb_count; ++i) writer.WriteSymbol(1, txb_skip_y, 2);

  // CHROMA_PART: partition no-split (not signaled for 64x64), DPCM off,
  // UV DC_PRED, then one zero-residual 4x4 txb per chroma 4x4 block.
  if (width != 64) writer.WriteSymbol(0, do_split_c, 2);
  writer.WriteSymbol(0, dpcm_uv, 2);
  writer.WriteSymbol(0, uv_mode, 8);
  const int c_txb_count = (width / 8) * (height / 8);
  for (int i = 0; i < c_txb_count; ++i) writer.WriteSymbol(1, txb_skip_u, 2);
  for (int i = 0; i < c_txb_count; ++i) writer.WriteSymbol(1, v_txb_skip, 2);

  std::vector<uint8_t> tile_bytes;
  const int bits = writer.Stop(&tile_bytes);
  if (bits < 0 || tile_bytes.empty()) {
    return Fail(error, "EntropyWriter::Stop failed");
  }

  // Sequence header for the lossless AVM configuration of this size.
  SequenceHeader seq;
  const int size_bits = (width == 16) ? 4 : (width == 32) ? 5 : 6;
  seq.num_bits_width = size_bits;
  seq.num_bits_height = size_bits;
  seq.max_frame_width = width;
  seq.max_frame_height = height;
  seq.enable_ist = false;
  seq.enable_inter_ist = false;
  seq.enable_ccso = false;

  // Frame header for the flat gray lossless frame: 19 bits, e20000.
  KeyFrameHeader hdr;
  hdr.base_qindex = 0;
  hdr.coded_lossless = true;
  hdr.tx_mode = 0;
  hdr.allow_intrabc = false;

  return BuildIvfStillPicture(seq, hdr, tile_bytes.data(),
                               tile_bytes.size() * 8, static_cast<uint16_t>(width),
                               static_cast<uint16_t>(height), 30, 1, 0, out,
                               error);
}

bool EncodeFlatGray16x16LosslessIvf(const std::vector<uint16_t> &y,
                                     const std::vector<uint16_t> &u,
                                     const std::vector<uint16_t> &v,
                                     std::vector<uint8_t> *out,
                                     std::string *error) {
  return EncodeFlatGrayLosslessIvf(y, u, v, 16, 16, out, error);
}

}  // namespace av2vk
