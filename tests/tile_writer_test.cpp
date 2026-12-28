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
  struct Case { int size; const char *file; };
  const Case cases[] = {
      {16, "/avm_ref_16x16_gray128_lossless.ivf"},
      {32, "/avm_ref_32x32_gray128_lossless.ivf"},
      {64, "/avm_ref_64x64_gray128_lossless.ivf"},
  };
  for (const Case &tc : cases) {
    const std::string path = std::string(AV2VK_GOLDEN_DIR) + tc.file;
    std::vector<uint8_t> expected;
    if (!ReadFile(path, &expected)) {
      std::printf("FAIL: cannot read %s\n", path.c_str());
      return 1;
    }
    const int n = tc.size;
    const size_t luma = static_cast<size_t>(n) * n;
    const size_t chroma = static_cast<size_t>(n / 2) * (n / 2);
    const std::vector<uint16_t> y(luma, 128);
    const std::vector<uint16_t> u(chroma, 128);
    const std::vector<uint16_t> v(chroma, 128);
    std::vector<uint8_t> got;
    std::string error;
    if (!av2vk::EncodeFlatGrayLosslessIvf(y, u, v, n, n, &got, &error)) {
      std::printf("FAIL: EncodeFlatGrayLosslessIvf(%dx%d): %s\n", n, n, error.c_str());
      return 1;
    }
    int mismatches = 0;
    if (got.size() != expected.size()) mismatches++;
    for (size_t k = 0; k < got.size() && k < expected.size(); ++k) {
      if (got[k] != expected[k]) mismatches++;
    }
    std::printf("case=flat_gray_%dx%d_lossless got_bytes=%zu expected_bytes=%zu mismatches=%d %s\n",
                n, n, got.size(), expected.size(), mismatches,
                mismatches == 0 ? "MATCH" : "MISMATCH");
    if (mismatches != 0) return 1;
  }
  const std::vector<uint16_t> y(256, 128);
  const std::vector<uint16_t> u(64, 128);
  const std::vector<uint16_t> v(64, 128);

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
  std::printf("tile_writer_test PASS (flat gray 16x16/32x32/64x64 lossless IVF matches pinned AVM byte-for-byte)\n");
  return 0;
}
