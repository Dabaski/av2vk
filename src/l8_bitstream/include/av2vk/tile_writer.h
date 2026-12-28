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

// Encodes one square 16x16, 32x32 or 64x64 8-bit 4:2:0 frame whose Y, U and
// V samples are all 128. y must hold width*height samples; u and v must hold
// (width/2)*(height/2) samples each. Any other size or sample value (which
// would require residual coefficient coding) returns false with *error set.
//
// On success appends a complete single-frame IVF file (32-byte IVF header +
// 12-byte IVF frame header + AV2 payload: temporal delimiter OBU, sequence
// header OBU, and OBU_CLOSED_LOOP_KEY with a 19-bit frame header, zero padding
// to the next byte, and the range-coded tile payload from EntropyWriter).
// Supported sizes reproduce the pinned AVM v1.0.0 IVF output byte-for-byte:
// 16x16 -> 66 bytes (tile bytes 11 40), 32x32 -> 66 bytes (1a f4),
// 64x64 -> 67 bytes (1f 97 88).
bool EncodeFlatGrayLosslessIvf(const std::vector<uint16_t> &y,
                                const std::vector<uint16_t> &u,
                                const std::vector<uint16_t> &v,
                                int width, int height,
                                std::vector<uint8_t> *out,
                                std::string *error = nullptr);

// 16x16 convenience wrapper for EncodeFlatGrayLosslessIvf.
bool EncodeFlatGray16x16LosslessIvf(const std::vector<uint16_t> &y,
                                     const std::vector<uint16_t> &u,
                                     const std::vector<uint16_t> &v,
                                     std::vector<uint8_t> *out,
                                     std::string *error = nullptr);

}  // namespace av2vk

#endif  // AV2VK_TILE_WRITER_H_
