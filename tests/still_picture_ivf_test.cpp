// Complete still-picture IVF assembly test against the two committed AVM v1.0.0
// artifacts. Tile bits are extracted from the committed AVM frame OBUs; the
// project assembles the IVF header, frame header, sequence header OBU, frame
// OBU and frame header bits.
#include <av2vk/frame_header.h>
#include <av2vk/sequence_header.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
bool ReadFile(const std::string &path, std::vector<uint8_t> *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in),
              std::istreambuf_iterator<char>());
  return true;
}

bool FindObuPayload(const std::vector<uint8_t> &ivf, int wanted_type,
                     std::vector<uint8_t> *payload) {
  if (ivf.size() < 44) return false;
  size_t pos = 44;
  while (pos < ivf.size()) {
    uint64_t size = 0;
    int shift = 0;
    while (true) {
      if (pos >= ivf.size() || shift > 63) return false;
      const uint8_t byte = ivf[pos++];
      size |= static_cast<uint64_t>(byte & 0x7f) << shift;
      if ((byte & 0x80) == 0) break;
      shift += 7;
    }
    if (pos + size > ivf.size() || size < 1) return false;
    const uint8_t hdr = ivf[pos];
    const int ext = (hdr >> 7) & 1;
    const int type = (hdr >> 2) & 0x1f;
    const size_t header_size = ext ? 2u : 1u;
    if (size >= header_size && type == wanted_type) {
      payload->assign(ivf.begin() + static_cast<std::ptrdiff_t>(pos + header_size),
                       ivf.begin() + static_cast<std::ptrdiff_t>(pos + size));
      return true;
    }
    pos += static_cast<size_t>(size);
  }
  return false;
}
}  // namespace

int main() {
  const std::string dir = AV2VK_GOLDEN_DIR;
  struct Case {
    const char *name;
    const char *file;
    int header_bits;
    uint16_t width;
    uint16_t height;
    av2vk::SequenceHeader seq;
    av2vk::KeyFrameHeader hdr;
  };
  std::vector<Case> cases;
  {
    Case c;
    c.name = "avm_ref_64x64_qp40";
    c.file = "avm_ref_64x64_qp40.ivf";
    c.header_bits = 81;
    c.width = 64;
    c.height = 64;
    cases.push_back(c);
  }
  {
    Case c;
    c.name = "avm_ref_16x16_lossless";
    c.file = "avm_ref_16x16_lossless.ivf";
    c.header_bits = 21;
    c.width = 16;
    c.height = 16;
    c.seq.num_bits_width = 4;
    c.seq.num_bits_height = 4;
    c.seq.max_frame_width = 16;
    c.seq.max_frame_height = 16;
    c.seq.enable_ist = false;
    c.seq.enable_inter_ist = false;
    c.seq.enable_ccso = false;
    c.hdr.base_qindex = 0;
    c.hdr.coded_lossless = true;
    c.hdr.tx_mode = 0;
    cases.push_back(c);
  }
  int failures = 0;
  for (const Case &c : cases) {
    std::vector<uint8_t> ivf;
    if (!ReadFile(dir + "/" + c.file, &ivf)) {
      std::printf("FAIL: cannot read %s\n", c.file);
      return 1;
    }
    std::vector<uint8_t> payload;
    if (!FindObuPayload(ivf, 4, &payload)) {
      std::printf("FAIL: no OBU type 4 in %s\n", c.file);
      return 1;
    }
    const size_t aligned_header_bits = ((static_cast<size_t>(c.header_bits) + 7) / 8) * 8;
    const size_t tile_bits = payload.size() * 8 - aligned_header_bits;
    std::vector<uint8_t> tile((tile_bits + 7) / 8, 0);
    for (size_t i = 0; i < tile_bits; ++i) {
      const size_t src_bit = aligned_header_bits + i;
      const int bit = (payload[src_bit / 8] >> (7 - (src_bit % 8))) & 1;
      if (bit) tile[i / 8] |= static_cast<uint8_t>(1 << (7 - (i % 8)));
    }
    std::vector<uint8_t> got_ivf;
    std::string error;
    if (!av2vk::BuildIvfStillPicture(c.seq, c.hdr, tile.data(), tile_bits,
                                      c.width, c.height, 30, 1, 0, &got_ivf,
                                      &error)) {
      std::printf("FAIL: BuildIvfStillPicture(%s): %s\n", c.name, error.c_str());
      return 1;
    }
    int mismatches = 0;
    if (got_ivf.size() != ivf.size()) mismatches++;
    for (size_t k = 0; k < got_ivf.size() && k < ivf.size(); ++k) {
      if (got_ivf[k] != ivf[k]) mismatches++;
    }
    std::printf("case=%s got_ivf_bytes=%zu expected_ivf_bytes=%zu mismatches=%d %s\n",
                c.name, got_ivf.size(), ivf.size(), mismatches,
                mismatches == 0 ? "MATCH" : "MISMATCH");
    if (mismatches != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: still_picture_ivf_test\n");
    return 1;
  }
  std::printf("still_picture_ivf_test PASS (2 AVM IVF files reassembled byte-for-byte)\n");
  return 0;
}
