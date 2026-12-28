// l8_bitstream frame-header writer test against the pinned AVM v1.0.0
// 64x64 QP40 smoke artifact. The committed AVM OBU_CLOSED_LOOP_KEY payload
// begins with an 81-bit frame header (measured by an instrumented AVM build
// under build/; the pinned tree was not modified).
#include <av2vk/bit_writer.h>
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
    size_t q = pos;
    while (true) {
      if (q >= ivf.size() || shift > 63) return false;
      const uint8_t byte = ivf[q++];
      size |= static_cast<uint64_t>(byte & 0x7f) << shift;
      if ((byte & 0x80) == 0) break;
      shift += 7;
    }
    if (q + size > ivf.size() || size < 1) return false;
    const uint8_t hdr = ivf[q];
    const int ext = (hdr >> 7) & 1;
    const int type = (hdr >> 2) & 0x1f;
    const size_t header_size = ext ? 2u : 1u;
    if (size >= header_size && type == wanted_type) {
      payload->assign(ivf.begin() + static_cast<std::ptrdiff_t>(q + header_size),
                       ivf.begin() + static_cast<std::ptrdiff_t>(q + size));
      return true;
    }
    pos = q + static_cast<size_t>(size);
  }
  return false;
}

int GetBit(const std::vector<uint8_t> &bytes, int bit_index) {
  const uint8_t byte = bytes[static_cast<size_t>(bit_index / 8)];
  return (byte >> (7 - (bit_index % 8))) & 1;
}

}  // namespace

int main() {
  const std::string path = std::string(AV2VK_GOLDEN_DIR) +
                            "/avm_ref_64x64_qp40.ivf";
  std::vector<uint8_t> ivf;
  if (!ReadFile(path, &ivf)) {
    std::printf("FAIL: cannot read %s\n", path.c_str());
    return 1;
  }
  std::vector<uint8_t> payload;
  if (!FindObuPayload(ivf, 4, &payload)) {
    std::printf("FAIL: no OBU_CLOSED_LOOP_KEY (type 4) in %s\n", path.c_str());
    return 1;
  }
  // Measured frame-header bit length from the instrumented AVM encode of the
  // committed input (build/avm_probe); the payload starts with
  // first_tile_group_in_frame and the uncompressed header.
  const int kAvmHeaderBits = 81;

  av2vk::SequenceHeader seq;
  av2vk::KeyFrameHeader hdr;
  av2vk::BitWriter writer;
  std::string error;
  if (!av2vk::WriteKeyFrameHeader(seq, hdr, &writer, &error)) {
    std::printf("FAIL: WriteKeyFrameHeader: %s\n", error.c_str());
    return 1;
  }
  const std::vector<uint8_t> &got = writer.buffer();
  int mismatches = 0;
  for (int i = 0; i < kAvmHeaderBits; ++i) {
    if (GetBit(got, i) != GetBit(payload, i)) {
      if (mismatches < 5) {
        std::printf("  mismatch bit %d: expected=%d got=%d\n", i,
                    GetBit(payload, i), GetBit(got, i));
      }
      mismatches++;
    }
  }
  const bool count_ok = writer.bit_offset() == static_cast<uint32_t>(kAvmHeaderBits);
  std::printf("case=single_picture_keyframe_64x64_qp40 bit_offset=%u expected_bits=%d mismatches=%d %s\n",
              writer.bit_offset(), kAvmHeaderBits, mismatches,
              (count_ok && mismatches == 0) ? "MATCH" : "MISMATCH");
  std::printf("  header=");
  for (int i = 0; i < kAvmHeaderBits; i += 8) {
    int v = 0;
    for (int j = 0; j < 8; ++j) {
      v = (v << 1) | ((i + j < kAvmHeaderBits) ? GetBit(got, i + j) : 0);
    }
    std::printf("%02x", static_cast<unsigned>(v));
  }
  std::printf("\n");

  // Unsupported feature must be rejected with an explicit error.
  int errors_ok = 1;
  {
    av2vk::SequenceHeader bad_seq = seq;
    bad_seq.single_picture_header_flag = false;
    av2vk::BitWriter w;
    std::string err;
    if (av2vk::WriteKeyFrameHeader(bad_seq, hdr, &w, &err)) {
      errors_ok = 0;
      std::printf("FAIL: non-single-picture header was accepted\n");
    } else {
      std::printf("unsupported_case=non_single_picture error=%s\n", err.c_str());
    }
  }
  if (!count_ok || mismatches != 0 || !errors_ok) {
    std::printf("FAIL: frame_header_test\n");
    return 1;
  }
  std::printf("frame_header_test PASS (81-bit AVM frame-header prefix matches bit-for-bit)\n");
  return 0;
}
