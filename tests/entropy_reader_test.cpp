// Entropy reader (l7_entropy) bit-exact test against pinned AVM v1.0.0.
// Golden bytes were encoded by AVM avm_writer/od_ec_enc and decoded by
// AVM avm_reader/od_ec_dec (generated/avm_entropy_reader_golden.h).
#include <av2vk/entropy_reader.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "avm_entropy_reader_golden.h"

namespace {
using av2vk::CdfProb;
using av2vk::EntropyReader;
}  // namespace

int main() {
  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmEntropyReaderGoldenCaseCount; ++i) {
    const av2vk::golden::AvmEntropyReaderGoldenCase &c =
        av2vk::golden::kEntropyReaderGoldenCases[i];
    const std::string name(c.name);
    EntropyReader r;
    r.Start(c.bytes, static_cast<size_t>(c.nbytes));
    std::vector<int32_t> decoded;
    if (name == "uniform4_adaptive_100" || name == "uniform4_fixed_100") {
      CdfProb cdf[8] = {24576, 16384, 8192, 0, 0, 2, 3, 4};
      r.set_allow_update_cdf(name == "uniform4_adaptive_100");
      for (int k = 0; k < 100; ++k) decoded.push_back(r.ReadSymbol(cdf, 4));
    } else if (name == "uniform8_adaptive_80") {
      CdfProb cdf[12] = {28672, 24576, 20480, 16384, 12288,
                          8192,  4096,  0,     0,     2,
                          3,     4};
      r.set_allow_update_cdf(true);
      for (int k = 0; k < 80; ++k) decoded.push_back(r.ReadSymbol(cdf, 8));
    } else if (name == "literal_and_prob") {
      r.set_allow_update_cdf(true);
      for (int k = 0; k < 32; ++k) decoded.push_back(r.DecodeBit());
      decoded.push_back(r.DecodeLiteral(16));
      decoded.push_back(r.DecodeLiteral(8));
      decoded.push_back(r.DecodeLiteral(3));
      for (int k = 0; k < 32; ++k) {
        decoded.push_back(r.DecodeProbBit((k % 2) ? 64 : 192));
      }
    } else if (name == "bool_q15_20") {
      const unsigned int fs[] = {4096,  8192,  16384, 24576, 30000, 16384, 1024,
                                   32000, 4096,  8192,  16384, 24576, 1024,  30000,
                                   16384, 8192,  4096,  24576, 30000, 1024};
      for (int k = 0; k < 20; ++k) {
        decoded.push_back(r.DecodeBoolQ15(fs[k]));
      }
    } else {
      std::printf("FAIL: unknown golden case %s\n", c.name);
      return 1;
    }

    int mismatches = 0;
    if (static_cast<int>(decoded.size()) != c.expected_count) {
      std::printf("FAIL: %s decoded size %zu expected %d\n", c.name,
                  decoded.size(), c.expected_count);
      return 1;
    }
    for (int k = 0; k < c.expected_count; ++k) {
      if (decoded[static_cast<size_t>(k)] != c.expected[k]) {
        if (mismatches < 3) {
          std::printf("  mismatch %s at %d: expected=%d got=%d\n", c.name, k,
                      c.expected[k], decoded[static_cast<size_t>(k)]);
        }
        mismatches++;
      }
    }
    const int tell = r.Tell();
    const uint64_t frac = r.TellFrac();
    const bool overflow = r.HasOverflowed();
    bool ok = mismatches == 0;
    if (tell != c.expected_tell) {
      std::printf("  mismatch %s Tell expected=%d got=%d\n", c.name, c.expected_tell, tell);
      ok = false;
    }
    if (frac != c.expected_tell_frac) {
      std::printf("  mismatch %s TellFrac expected=%llu got=%llu\n", c.name,
                  static_cast<unsigned long long>(c.expected_tell_frac),
                  static_cast<unsigned long long>(frac));
      ok = false;
    }
    if (static_cast<int>(overflow) != c.expected_overflow) {
      std::printf("  mismatch %s overflow expected=%d got=%d\n", c.name,
                  c.expected_overflow, overflow ? 1 : 0);
      ok = false;
    }
    std::printf("case=%s bytes=%d decoded=%zu/%d mismatches=%d tell=%d/%d tell_frac=%llu/%llu overflow=%d/%d %s\n",
                c.name, c.nbytes, decoded.size(), c.expected_count, mismatches,
                tell, c.expected_tell,
                static_cast<unsigned long long>(frac),
                static_cast<unsigned long long>(c.expected_tell_frac),
                overflow ? 1 : 0, c.expected_overflow, ok ? "OK" : "MISMATCH");
    if (!ok) failures++;
  }
  if (failures != 0) {
    std::printf("FAIL: %d entropy reader check(s) failed\n", failures);
    return 1;
  }
  std::printf("entropy_reader_test PASS (%d golden cases, bit-exact with AVM v1.0.0)\n",
              av2vk::golden::kAvmEntropyReaderGoldenCaseCount);
  return 0;
}
