// Bootstrap flat-gray 16x16 lossless AV2 tile/IVF test. Compares the complete
// IVF emitted by EncodeFlatGray16x16LosslessIvf with the pinned AVM artifact.
#include <av2vk/tile_writer.h>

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
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}
}  // namespace

int main() {
  const std::string path = std::string(AV2VK_GOLDEN_DIR) +
                            "/avm_ref_16x16_gray128_lossless.ivf";
  std::vector<uint8_t> expected;
  if (!ReadFile(path, &expected)) {
    std::printf("FAIL: cannot read %s\n", path.c_str());
    return 1;
  }
  const std::vector<uint16_t> y(256, 128);
  const std::vector<uint16_t> u(64, 128);
  const std::vector<uint16_t> v(64, 128);
  std::vector<uint8_t> got;
  std::string error;
  if (!av2vk::EncodeFlatGray16x16LosslessIvf(y, u, v, &got, &error)) {
    std::printf("FAIL: EncodeFlatGray16x16LosslessIvf: %s\n", error.c_str());
    return 1;
  }
  int mismatches = 0;
  if (got.size() != expected.size()) mismatches++;
  for (size_t k = 0; k < got.size() && k < expected.size(); ++k) {
    if (got[k] != expected[k]) mismatches++;
  }
  std::printf("case=flat_gray_16x16_lossless got_bytes=%zu expected_bytes=%zu mismatches=%d %s\n",
              got.size(), expected.size(), mismatches,
              mismatches == 0 ? "MATCH" : "MISMATCH");
  if (mismatches != 0) return 1;

  // Non-flat chroma must be rejected (coefficient coding is not part of this path).
  std::vector<uint16_t> bad_u = u;
  bad_u[0] = 127;
  std::vector<uint8_t> rejected;
  std::string reject_error;
  if (av2vk::EncodeFlatGray16x16LosslessIvf(y, bad_u, v, &rejected, &reject_error)) {
    std::printf("FAIL: non-flat U plane was accepted\n");
    return 1;
  }
  std::printf("reject_case=nonflat_u error=%s\n", reject_error.c_str());
  std::printf("tile_writer_test PASS (flat 16x16 gray lossless IVF matches pinned AVM byte-for-byte)\n");
  return 0;
}
