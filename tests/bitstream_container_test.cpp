// l8_bitstream OBU framing and IVF container test.
// Verifies that the project's AppendObu/MakeIvfHeader/AppendIvfFrame reproduce
// the pinned AVM v1.0.0 smoke output at tests/goldens/avm_ref_64x64_qp40.ivf.
#include <av2vk/bit_writer.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

uint16_t ReadLe16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadLe32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) |
         (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

bool ReadFile(const std::string &path, std::vector<uint8_t> *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in),
              std::istreambuf_iterator<char>());
  return true;
}

}  // namespace

int main() {
  const std::string path =
      std::string(AV2VK_GOLDEN_DIR) + "/avm_ref_64x64_qp40.ivf";
  std::vector<uint8_t> ivf;
  if (!ReadFile(path, &ivf)) {
    std::printf("FAIL: cannot read golden %s\n", path.c_str());
    return 1;
  }
  if (ivf.size() != 182) {
    std::printf("FAIL: golden size %zu expected 182\n", ivf.size());
    return 1;
  }
  if (std::memcmp(ivf.data(), "DKIF", 4) != 0 || std::memcmp(ivf.data() + 8, "AV02", 4) != 0) {
    std::printf("FAIL: golden is not a DKIF/AV02 IVF file\n");
    return 1;
  }

  int failures = 0;

  // 1. IVF file header must match AVM's ivf_write_file_header output.
  const uint16_t width = ReadLe16(ivf.data() + 12);
  const uint16_t height = ReadLe16(ivf.data() + 14);
  const uint32_t rate = ReadLe32(ivf.data() + 16);
  const uint32_t scale = ReadLe32(ivf.data() + 20);
  const uint32_t frame_count = ReadLe32(ivf.data() + 24);
  std::printf("ivf_header width=%u height=%u rate=%u scale=%u frame_count=%u\n",
              width, height, rate, scale, frame_count);
  const std::vector<uint8_t> header = av2vk::MakeIvfHeader(64, 64, 30, 1, 1);
  if (header.size() != 32 || std::memcmp(header.data(), ivf.data(), 32) != 0) {
    std::printf("FAIL: MakeIvfHeader does not match AVM IVF header\n");
    failures++;
  } else {
    std::printf("ivf_header_match PASS\n");
  }

  // 2. Frame header (12 bytes) then 138-byte AV2 payload.
  const uint32_t frame_size = ReadLe32(ivf.data() + 32);
  const uint32_t pts_lo = ReadLe32(ivf.data() + 36);
  const uint32_t pts_hi = ReadLe32(ivf.data() + 40);
  std::printf("ivf_frame frame_size=%u pts_lo=%u pts_hi=%u\n", frame_size, pts_lo, pts_hi);
  if (frame_size != 138 || pts_lo != 0 || pts_hi != 0) {
    std::printf("FAIL: unexpected IVF frame header\n");
    return 1;
  }
  const std::vector<uint8_t> payload(ivf.begin() + 44, ivf.end());
  if (payload.size() != 138) {
    std::printf("FAIL: payload size %zu expected 138\n", payload.size());
    return 1;
  }

  // 3. Rebuild the whole IVF file from header + frame + payload.
  std::vector<uint8_t> rebuilt_ivf = av2vk::MakeIvfHeader(64, 64, 30, 1, 1);
  av2vk::AppendIvfFrame(payload.data(), payload.size(), 0, &rebuilt_ivf);
  if (rebuilt_ivf != ivf) {
    std::printf("FAIL: rebuilt IVF (%zu bytes) differs from AVM golden\n",
                rebuilt_ivf.size());
    failures++;
  } else {
    std::printf("ivf_roundtrip PASS bytes=%zu\n", rebuilt_ivf.size());
  }

  // 4. Parse the AVM payload OBUs ([ULEB size][header][payload]) and rebuild
  // them with project AppendObu. The rebuilt payload must equal AVM's.
  std::vector<uint8_t> rebuilt_payload;
  size_t pos = 0;
  int obu_count = 0;
  while (pos < payload.size()) {
    size_t q = pos;
    uint64_t size = 0;
    int shift = 0;
    while (true) {
      if (q >= payload.size() || shift > 63) {
        std::printf("FAIL: truncated ULEB size at offset %zu\n", pos);
        return 1;
      }
      const uint8_t byte = payload[q++];
      size |= static_cast<uint64_t>(byte & 0x7f) << shift;
      if ((byte & 0x80) == 0) break;
      shift += 7;
    }
    const size_t size_field_bytes = q - pos;
    if (size < 1 || q + size > payload.size()) {
      std::printf("FAIL: invalid OBU size %llu at offset %zu\n",
                  static_cast<unsigned long long>(size), pos);
      return 1;
    }
    const uint8_t hdr = payload[q];
    const int extension_flag = (hdr >> 7) & 1;
    const int type = (hdr >> 2) & 0x1f;
    const int temporal = hdr & 0x03;
    const size_t header_size = extension_flag ? 2u : 1u;
    if (size < header_size) {
      std::printf("FAIL: OBU size smaller than header\n");
      return 1;
    }
    int layer = 0;
    if (extension_flag) {
      layer = payload[q + 1];
    } else if (type == 2 || type == 20) {
      layer = 31;  // GLOBAL_XLAYER_ID
    }
    const size_t obu_payload_len = static_cast<size_t>(size) - header_size;
    const uint8_t *obu_payload = payload.data() + q + header_size;
    std::printf("obu[%d] offset=%zu uleb_bytes=%zu size=%llu type=%d temporal=%d layer=%d payload=%zu\n",
                obu_count, pos, size_field_bytes,
                static_cast<unsigned long long>(size), type, temporal, layer,
                obu_payload_len);
    if (!av2vk::AppendObu(type, temporal, layer, obu_payload, obu_payload_len,
                           &rebuilt_payload)) {
      std::printf("FAIL: AppendObu returned false\n");
      return 1;
    }
    pos += size_field_bytes + static_cast<size_t>(size);
    obu_count++;
  }
  if (pos != payload.size()) {
    std::printf("FAIL: OBU parse did not consume payload\n");
    failures++;
  }
  if (obu_count != 3) {
    std::printf("FAIL: expected 3 OBUs, parsed %d\n", obu_count);
    failures++;
  }
  if (rebuilt_payload != payload) {
    std::printf("FAIL: rebuilt OBU payload (%zu bytes) differs from AVM payload\n",
                rebuilt_payload.size());
    failures++;
  } else {
    std::printf("obu_roundtrip PASS bytes=%zu obus=%d\n", rebuilt_payload.size(),
                obu_count);
  }

  if (failures != 0) {
    std::printf("FAIL: %d container check(s) failed\n", failures);
    return 1;
  }
  std::printf("bitstream_container_test PASS (AVM IVF header, IVF frame, OBU framing)\n");
  return 0;
}
