// Still-picture bitstream prefix (temporal delimiter OBU + sequence header OBU)
// against the two committed AVM v1.0.0 IVF payloads.
#include <av2vk/bit_writer.h>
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
void PrintHex(const char *label, const std::vector<uint8_t> &v) {
  std::printf("%s (%zu):", label, v.size());
  for (uint8_t b : v) std::printf(" %02x", static_cast<unsigned>(b));
  std::printf("\n");
}
}  // namespace

int main() {
  const std::string dir = AV2VK_GOLDEN_DIR;
  int failures = 0;
  {
    std::vector<uint8_t> td;
    if (!av2vk::AppendTemporalDelimiterObu(&td) || td.size() != 2 ||
        td[0] != 0x01 || td[1] != 0x08) {
      std::printf("FAIL: AppendTemporalDelimiterObu\n");
      return 1;
    }
    PrintHex("temporal_delimiter", td);
  }
  struct Case {
    const char *name;
    const char *file;
    av2vk::SequenceHeader seq;
  };
  std::vector<Case> cases;
  {
    Case c;
    c.name = "avm_ref_64x64_qp40";
    c.file = "avm_ref_64x64_qp40.ivf";
    cases.push_back(c);
  }
  {
    Case c;
    c.name = "avm_ref_16x16_lossless";
    c.file = "avm_ref_16x16_lossless.ivf";
    c.seq.num_bits_width = 4;
    c.seq.num_bits_height = 4;
    c.seq.max_frame_width = 16;
    c.seq.max_frame_height = 16;
    c.seq.enable_ist = false;
    c.seq.enable_inter_ist = false;
    c.seq.enable_ccso = false;
    cases.push_back(c);
  }
  for (const Case &c : cases) {
    std::vector<uint8_t> ivf;
    if (!ReadFile(dir + "/" + c.file, &ivf) || ivf.size() < 44) {
      std::printf("FAIL: cannot read %s\n", c.file);
      return 1;
    }
    std::vector<uint8_t> prefix;
    std::string error;
    if (!av2vk::AppendStillPicturePrefix(c.seq, &prefix, &error)) {
      std::printf("FAIL: AppendStillPicturePrefix(%s): %s\n", c.name, error.c_str());
      return 1;
    }
    const size_t expected_size = 15;
    int mismatches = 0;
    if (prefix.size() != expected_size) mismatches++;
    for (size_t k = 0; k < prefix.size() && (44 + k) < ivf.size(); ++k) {
      if (prefix[k] != ivf[44 + k]) mismatches++;
    }
    std::printf("case=%s prefix_bytes=%zu expected=%zu mismatches=%d %s\n",
                c.name, prefix.size(), expected_size, mismatches,
                mismatches == 0 ? "MATCH" : "MISMATCH");
    PrintHex("  prefix", prefix);
    if (mismatches != 0) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: still_picture_prefix_test\n");
    return 1;
  }
  std::printf("still_picture_prefix_test PASS (2 AVM IVF payloads, 15-byte prefix match)\n");
  return 0;
}
