// Entropy writer (l7_entropy) bit-exact test against pinned AVM v1.0.0.
// Golden bytes and bit counts come from generated/avm_entropy_golden.h, which
// was produced by tools/golden_gen/avm_entropy_golden.cpp including AVM's real
// avm_writer/avm_write_symbol and linking avm.lib.
#include <av2vk/entropy_writer.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "avm_entropy_golden.h"

namespace {

using av2vk::CdfProb;
using av2vk::EntropyWriter;

std::vector<uint8_t> RunCase(const std::string &name, int *nb_bits_out) {
  EntropyWriter w;
  w.Start();
  std::vector<uint8_t> bytes;
  if (name == "uniform4_adaptive_100" || name == "uniform4_fixed_100") {
    CdfProb cdf[8] = {24576, 16384, 8192, 0, 0, 2, 3, 4};
    w.set_allow_update_cdf(name == "uniform4_adaptive_100");
    for (int i = 0; i < 100; ++i) {
      w.WriteSymbol((i * 5 + 2) % 4, cdf, 4);
    }
  } else if (name == "uniform8_adaptive_80") {
    CdfProb cdf[12] = {28672, 24576, 20480, 16384, 12288,
                        8192,  4096,  0,     0,     2,
                        3,     4};
    w.set_allow_update_cdf(true);
    for (int i = 0; i < 80; ++i) {
      w.WriteSymbol((i * 3 + 1) % 8, cdf, 8);
    }
  } else if (name == "literal_and_prob") {
    w.set_allow_update_cdf(true);
    for (int i = 0; i < 32; ++i) {
      w.WriteBit((0xACE1 >> (i % 16)) & 1);
    }
    w.WriteLiteral(0x1234, 16);
    w.WriteLiteral(0xA5, 8);
    w.WriteLiteral(0x7, 3);
    for (int i = 0; i < 32; ++i) {
      const int bit = (i * 11 + 3) & 1;
      const int prob = (i % 2) ? 64 : 192;
      w.WriteProbBit(bit, prob);
    }
  } else {
    std::printf("FAIL: unknown golden case %s\n", name.c_str());
    bytes.push_back(0xFF);
    *nb_bits_out = -1;
    return bytes;
  }
  *nb_bits_out = w.Stop(&bytes);
  return bytes;
}

}  // namespace

int main() {
  int failures = 0;

  // Direct probability helpers: values from AVM's formulas
  // (avm_dsp/prob.h: get_prob and od_ec_prob_scale).
  struct ProbCase {
    unsigned num;
    unsigned den;
    uint8_t expected;
  } prob_cases[] = {
      {1, 2, 128}, {1, 4, 64}, {3, 4, 192}, {0, 1, 1}, {1, 1, 255},
  };
  for (const ProbCase &pc : prob_cases) {
    const uint8_t got = av2vk::GetProb(pc.num, pc.den);
    if (got != pc.expected) {
      std::printf("FAIL: GetProb(%u,%u)=%u expected=%u\n", pc.num, pc.den,
                  static_cast<unsigned>(got),
                  static_cast<unsigned>(pc.expected));
      failures++;
    }
  }
  std::printf("GetProb checks: %s\n", failures == 0 ? "PASS" : "FAIL");

  for (int i = 0; i < av2vk::golden::kAvmEntropyGoldenCaseCount; ++i) {
    const av2vk::golden::AvmEntropyGoldenCase &c =
        av2vk::golden::kEntropyGoldenCases[i];
    int nb_bits = -1;
    const std::vector<uint8_t> bytes = RunCase(c.name, &nb_bits);
    const bool bytes_ok = bytes.size() == static_cast<size_t>(c.nbytes) &&
                           std::memcmp(bytes.data(), c.bytes,
                                        static_cast<size_t>(c.nbytes)) == 0;
    const bool bits_ok = nb_bits == c.nb_bits;
    std::printf("case=%s bytes=%zu/%d nb_bits=%d/%d %s\n", c.name,
                bytes.size(), c.nbytes, nb_bits, c.nb_bits,
                (bytes_ok && bits_ok) ? "OK" : "MISMATCH");
    if (!bytes_ok || !bits_ok) {
      failures++;
    }
  }

  if (failures != 0) {
    std::printf("FAIL: %d entropy writer check(s) failed\n", failures);
    return 1;
  }
  std::printf("entropy_writer_test PASS (%d golden cases, bit-exact with AVM v1.0.0)\n",
              av2vk::golden::kAvmEntropyGoldenCaseCount);
  return 0;
}
