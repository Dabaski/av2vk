// CFL least-squares alpha derivation test against pinned AVM v1.0.0
// cfl_derive_block_implicit_scaling_factor.
#include <av2vk/cfl_alpha.h>

#include <cstdint>
#include <cstdio>
#include <vector>

#include "avm_cfl_alpha_golden.h"

int main() {
  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmCflAlphaGoldenCaseCount; ++i) {
    const av2vk::golden::AvmCflAlphaGoldenCase &c =
        av2vk::golden::kCflAlphaGoldenCases[i];
    const size_t luma_size = static_cast<size_t>(c.height) * 128;
    const size_t chroma_size = static_cast<size_t>(c.height) * c.chroma_stride;
    const std::vector<uint16_t> luma(c.luma, c.luma + luma_size);
    const std::vector<uint16_t> chroma(c.chroma, c.chroma + chroma_size);
    const int got = av2vk::DeriveCflAlpha(
        luma.data(), chroma.data(), c.width, c.height, 128, c.chroma_stride);
    const bool ok = got == c.alpha;
    std::printf("case=%s %dx%d chroma_stride=%d expected_alpha=%d got_alpha=%d %s\n",
                c.name, c.width, c.height, c.chroma_stride, c.alpha, got,
                ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d CFL alpha case(s) failed\n", failures);
    return 1;
  }
  std::printf("cfl_alpha_test PASS (%d cases, bit-exact with AVM v1.0.0 CFL alpha derivation)\n",
              av2vk::golden::kAvmCflAlphaGoldenCaseCount);
  return 0;
}
