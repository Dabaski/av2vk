// Frame OBU assembly test: ULEB size + OBU_CLOSED_LOOP_KEY header + frame-header
// bits + caller-supplied tile bits, checked against both committed AVM v1.0.0 IVF
// artifacts. The tile bits in this test are extracted from the committed AVM
// artifacts; generating them is the separate tile-coding task.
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

bool FindObu(const std::vector<uint8_t> &ivf, int wanted_type,
              std::vector<uint8_t> *raw_obu, std::vector<uint8_t> *payload) {
  if (ivf.size() < 44) return false;
  size_t pos = 44;
  while (pos < ivf.size()) {
    const size_t start = pos;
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
      raw_obu->assign(ivf.begin() + static_cast<std::ptrdiff_t>(start),
                       ivf.begin() + static_cast<std::ptrdiff_t>(pos + size));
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
    av2vk::SequenceHeader seq;
    av2vk::KeyFrameHeader hdr;
  };
  std::vector<Case> cases;
  {
    Case c;
    c.name = "avm_ref_64x64_qp40";
    c.file = "avm_ref_64x64_qp40.ivf";
    c.header_bits = 81;
    cases.push_back(c);
  }
  {
    Case c;
    c.name = "avm_ref_16x16_lossless";
    c.file = "avm_ref_16x16_lossless.ivf";
    c.header_bits = 21;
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
    std::vector<uint8_t> raw_obu, payload;
    if (!FindObu(ivf, 4, &raw_obu, &payload)) {
      std::printf("FAIL: no OBU type 4 in %s\n", c.file);
      return 1;
    }
    const size_t payload_bits = payload.size() * 8;
    if (payload_bits <= static_cast<size_t>(c.header_bits)) {
      std::printf("FAIL: payload too small\n");
      return 1;
    }
    // AVM aligns the range-coded tile data to the next byte after the frame
    // header (write_tilegroup_header returns avm_wb_bytes_written, then
    // write_tilegroup_payload writes at dst + that byte count). The padding
    // bits between header_bits and the byte boundary are zero.
    const size_t aligned_header_bits = ((static_cast<size_t>(c.header_bits) + 7) / 8) * 8;
    const size_t tile_bits = payload_bits - aligned_header_bits;
    std::vector<uint8_t> tile((tile_bits + 7) / 8, 0);
    for (size_t i = 0; i < tile_bits; ++i) {
      const size_t src_bit = aligned_header_bits + i;
      const int bit = (payload[src_bit / 8] >> (7 - (src_bit % 8))) & 1;
      if (bit) tile[i / 8] |= static_cast<uint8_t>(1 << (7 - (i % 8)));
    }
    std::vector<uint8_t> got_obu;
    std::string error;
    if (!av2vk::AppendKeyFrameObu(c.seq, c.hdr, tile.data(), tile_bits, &got_obu, &error)) {
      std::printf("FAIL: AppendKeyFrameObu(%s): %s\n", c.name, error.c_str());
      return 1;
    }
    int mismatches = 0;
    if (got_obu.size() != raw_obu.size()) mismatches++;
    for (size_t k = 0; k < got_obu.size() && k < raw_obu.size(); ++k) {
      if (got_obu[k] != raw_obu[k]) mismatches++;
    }
    std::printf("case=%s payload_bytes=%zu header_bits=%d aligned_header_bits=%zu tile_bits=%zu got_obu_bytes=%zu expected_obu_bytes=%zu mismatches=%d %s\n",
                c.name, payload.size(), c.header_bits, aligned_header_bits, tile_bits, got_obu.size(),
                raw_obu.size(), mismatches, mismatches == 0 ? "MATCH" : "MISMATCH");
    if (mismatches != 0) failures++;

    // Assemble the entire AV2 payload (temporal delimiter + sequence header OBU +
    // frame OBU) using the caller-supplied tile bits and compare with the AVM IVF
    // payload (everything after the 32-byte IVF header and 12-byte frame header).
    std::vector<uint8_t> got_payload;
    std::string perr;
    if (!av2vk::AppendStillPictureBitstream(c.seq, c.hdr, tile.data(), tile_bits, &got_payload, &perr)) {
      std::printf("FAIL: AppendStillPictureBitstream(%s): %s\n", c.name, perr.c_str());
      return 1;
    }
    const std::vector<uint8_t> avm_payload(ivf.begin() + 44, ivf.end());
    int pmis = 0;
    if (got_payload.size() != avm_payload.size()) pmis++;
    for (size_t k = 0; k < got_payload.size() && k < avm_payload.size(); ++k) {
      if (got_payload[k] != avm_payload[k]) pmis++;
    }
    std::printf("payload_case=%s got_bytes=%zu expected_bytes=%zu mismatches=%d %s\n",
                c.name, got_payload.size(), avm_payload.size(), pmis,
                pmis == 0 ? "MATCH" : "MISMATCH");
    if (pmis != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: frame_obu_test\n");
    return 1;
  }
  std::printf("frame_obu_test PASS (2 AVM frame OBUs reassembled byte-for-byte)\n");
  return 0;
}
