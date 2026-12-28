// l8_bitstream: bootstrap AV2 tile writer for one flat 16x16 8-bit 4:2:0
// lossless frame.
//
// Reference: AVM v1.0.0 (BSD 3-Clause Clear, Copyright (c) 2021, Alliance for
// Open Media), third_party/avm, commit 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.
// This is a deliberately narrow first tile path (not a general tile encoder):
// the frame is one 16x16 DC_PRED block split into LUMA_PART and CHROMA_PART,
// with lossless 4x4 transforms and all-zero coefficients. The mode and
// txb_skip CDFs are initialized from AVM's default tables and adapted with the
// project's EntropyWriter (AVM od_ec_enc/update_cdf port), matching AVM's
// 66-byte gray IVF output byte-for-byte on the pinned avmenc/avmdec pair.
#ifndef AV2VK_TILE_WRITER_H_
#define AV2VK_TILE_WRITER_H_

#include <cstdint>
#include <string>
#include <vector>

namespace av2vk {

// Encodes one 16x16 8-bit 4:2:0 frame whose Y, U and V samples are all 128.
// y must hold 256 samples; u and v must hold 64 samples each. Any other sample
// value (which would require residual coefficient coding) returns false with
// *error set.
//
// On success appends a complete single-frame IVF file (32-byte IVF header +
// 12-byte IVF frame header + 22-byte AV2 payload: temporal delimiter OBU,
// sequence header OBU, and OBU_CLOSED_LOOP_KEY with a 19-bit frame header, zero
// padding to the next byte, and the 2-byte range-coded tile payload from
// EntropyWriter).
bool EncodeFlatGray16x16LosslessIvf(const std::vector<uint16_t> &y,
                                     const std::vector<uint16_t> &u,
                                     const std::vector<uint16_t> &v,
                                     std::vector<uint8_t> *out,
                                     std::string *error = nullptr);

}  // namespace av2vk

#endif  // AV2VK_TILE_WRITER_H_
