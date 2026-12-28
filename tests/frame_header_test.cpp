// l8_bitstream frame-header writer test against pinned AVM v1.0.0 artifacts.
// The committed AVM OBU_CLOSED_LOOP_KEY payloads begin with measured frame
// headers (81 bits for 64x64 QP40, 21 bits for 16x16 lossless); the pinned
// tree was not modified.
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

const std::string &GoldenDir() {
  static const std::string dir = AV2VK_GOLDEN_DIR;
  return dir;
}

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
  struct HeaderCase {
    const char *name;
    const char *file;
    int bits;
    av2vk::SequenceHeader seq;
    av2vk::KeyFrameHeader hdr;
  };
  std::vector<HeaderCase> cases;
  {
    HeaderCase c;
    c.name = "single_picture_keyframe_64x64_qp40";
    c.file = "avm_ref_64x64_qp40.ivf";
    c.bits = 81;
    cases.push_back(c);
  }
  {
    HeaderCase c;
    c.name = "single_picture_keyframe_16x16_lossless";
    c.file = "avm_ref_16x16_lossless.ivf";
    c.bits = 21;
    c.seq.max_frame_width = 16;
    c.seq.max_frame_height = 16;
    c.seq.enable_ccso = false;
    c.hdr.base_qindex = 0;
    c.hdr.coded_lossless = true;
    c.hdr.tx_mode = 0;
    cases.push_back(c);
  }

  int failures = 0;
  int errors_ok = 1;
  for (const HeaderCase &c : cases) {
    const std::string path = GoldenDir() + "/" + c.file;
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
    av2vk::BitWriter writer;
    std::string error;
    if (!av2vk::WriteKeyFrameHeader(c.seq, c.hdr, &writer, &error)) {
      std::printf("FAIL: WriteKeyFrameHeader(%s): %s\n", c.name, error.c_str());
      return 1;
    }
    const std::vector<uint8_t> &got = writer.buffer();
    int mismatches = 0;
    for (int i = 0; i < c.bits; ++i) {
      if (GetBit(got, i) != GetBit(payload, i)) {
        if (mismatches < 5) {
          std::printf("  mismatch %s bit %d: expected=%d got=%d\n", c.name, i,
                      GetBit(payload, i), GetBit(got, i));
        }
        mismatches++;
      }
    }
    const bool count_ok = writer.bit_offset() == static_cast<uint32_t>(c.bits);
    std::printf("case=%s bit_offset=%u expected_bits=%d mismatches=%d %s\n",
                c.name, writer.bit_offset(), c.bits, mismatches,
                (count_ok && mismatches == 0) ? "MATCH" : "MISMATCH");
    std::printf("  header=");
    for (int i = 0; i < c.bits; i += 8) {
      int v = 0;
      for (int j = 0; j < 8; ++j) {
        v = (v << 1) | ((i + j < c.bits) ? GetBit(got, i + j) : 0);
      }
      std::printf("%02x", static_cast<unsigned>(v));
    }
    std::printf("\n");
    if (!count_ok || mismatches != 0) failures++;
  }

  // Unsupported feature must be rejected with an explicit error.
  {
    av2vk::SequenceHeader bad_seq = cases[0].seq;
    bad_seq.single_picture_header_flag = false;
    av2vk::BitWriter w;
    std::string err;
    if (av2vk::WriteKeyFrameHeader(bad_seq, cases[0].hdr, &w, &err)) {
      errors_ok = 0;
      std::printf("FAIL: non-single-picture header was accepted\n");
    } else {
      std::printf("unsupported_case=non_single_picture error=%s\n", err.c_str());
    }
  }
  if (failures != 0 || !errors_ok) {
    std::printf("FAIL: frame_header_test\n");
    return 1;
  }
  std::printf("frame_header_test PASS (%zu cases, AVM frame-header prefixes match bit-for-bit)\n",
              cases.size());
  return 0;
}
