// Bitstream bit writer (l8_bitstream) bit-exact test against pinned AVM
// v1.0.0. Golden bytes come from generated/avm_bitwriter_golden.h, produced by
// tools/golden_gen/avm_bitwriter_golden.cpp using AVM's real avm_wb_* APIs.
#include <av2vk/bit_writer.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "avm_bitwriter_golden.h"

namespace {

using av2vk::BitWriter;

void WriteBitOps(BitWriter *w) {
  const int bits[] = {1, 0, 1, 1, 0, 0, 0, 1};
  for (int b : bits) w->WriteBit(b);
  w->WriteLiteral(0x2A, 6);
  w->WriteUnsignedLiteral(0xDEADBEEFu, 32);
  w->WriteLiteral(0x5, 3);
  w->OverwriteBit(1);
  w->OverwriteBit(0);
  w->OverwriteLiteral(0x3, 2);
  w->WriteInvSignedLiteral(-3, 5);

  const uint32_t uvlc_values[] = {0u, 1u, 2u, 3u, 4u, 7u, 8u, 127u,
                                   128u, 100000u, 4294967294u};
  for (uint32_t v : uvlc_values) w->WriteUvlc(v);

  const int32_t svlc_values[] = {0, -1, 1, -2, 2, -100, 100, 1000};
  for (int32_t v : svlc_values) w->WriteSvlc(v);

  const uint16_t q_n[] = {1, 2, 3, 5, 17};
  for (uint16_t n : q_n) {
    for (uint16_t v = 0; v < n; ++v) w->WritePrimitiveQuniform(n, v);
  }

  const uint16_t rq[][2] = {{5, 2}, {8, 0}, {3, 1}};
  for (const auto &nr : rq) {
    for (uint16_t v = 0; v < nr[0]; ++v) {
      w->WritePrimitiveRefQuniform(nr[0], nr[1], v);
    }
  }

  const uint16_t ref_par[][3] = {{4, 0, 1}, {16, 2, 5}, {32, 3, 17}};
  for (const auto &p : ref_par) {
    for (uint16_t v = 0; v < p[0]; ++v) {
      w->WritePrimitiveRefsubexpfin(p[0], p[1], p[2], v);
    }
  }

  for (int16_t ref = -2; ref <= 2; ++ref) {
    for (int16_t v = -2; v <= 2; ++v) {
      w->WriteSignedPrimitiveRefsubexpfin(5, 1, ref, v);
    }
  }

  const uint32_t rice[][2] = {{0, 0}, {1, 0}, {0, 1}, {7, 3}, {100, 3}, {500, 5}};
  for (const auto &d : rice) {
    w->WriteRiceGolomb(d[0], static_cast<int>(d[1]));
  }
  w->WriteBit(1);
  w->WriteBit(0);
  w->WriteBit(1);
}

}  // namespace

int main() {
  int failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmBitWriterGoldenCaseCount; ++i) {
    const av2vk::golden::AvmBitWriterGoldenCase &c =
        av2vk::golden::kBitWriterGoldenCases[i];
    const std::string name(c.name);
    std::vector<uint8_t> got;
    uint32_t got_bits = 0;
    if (name == "bit_ops") {
      BitWriter w;
      WriteBitOps(&w);
      got = w.buffer();
      got_bits = w.bit_offset();
    } else if (name == "uleb_values") {
      BitWriter w;
      const uint32_t values[] = {0u, 1u, 2u, 127u, 128u, 255u, 16383u,
                                  16384u, 2097151u, 2097152u, 4294967295u};
      for (uint32_t v : values) w.WriteUleb(v);
      got = w.buffer();
      got_bits = w.bit_offset();
    } else if (name == "trailing_aligned") {
      BitWriter w;
      w.WriteLiteral(0xAB, 8);
      w.AddTrailingBits();
      got = w.buffer();
      got_bits = w.bit_offset();
    } else if (name == "trailing_unaligned") {
      BitWriter w;
      w.WriteLiteral(0x5, 3);
      w.AddTrailingBits();
      got = w.buffer();
      got_bits = w.bit_offset();
    } else if (name == "obu_headers") {
      struct Cfg {
        int type;
        int temporal;
        int layer;
      } cfgs[] = {{1, 0, 0}, {1, 1, 3}, {2, 0, 31}, {20, 0, 31},
                   {25, 3, 5}, {8, 0, 0}};
      for (const Cfg &cfg : cfgs) {
        BitWriter w;
        const uint32_t size = av2vk::WriteObuHeader(cfg.type, cfg.temporal, cfg.layer, &w);
        if (size != w.bytes_written()) {
          std::printf("FAIL: WriteObuHeader returned %u but wrote %u bytes\n",
                      static_cast<unsigned>(size),
                      static_cast<unsigned>(w.bytes_written()));
          failures++;
        }
        got.insert(got.end(), w.buffer().begin(), w.buffer().end());
        got_bits += w.bit_offset();
      }
    } else if (name == "uleb_obu_sizes") {
      const size_t hs[] = {1, 1, 1, 1, 2, 2, 3};
      const size_t ps[] = {0, 1, 127, 128, 16383, 16384, 268435455u};
      for (size_t k = 0; k < sizeof(hs) / sizeof(hs[0]); ++k) {
        const size_t len = av2vk::UlebSizeInBytes(ps[k]);
        std::vector<uint8_t> buf(hs[k] + len, 0);
        if (!av2vk::WriteUlebObuSize(hs[k], ps[k], &buf)) {
          std::printf("FAIL: WriteUlebObuSize(%zu,%zu) returned false\n", hs[k], ps[k]);
          failures++;
          continue;
        }
        got.insert(got.end(), buf.begin() + static_cast<std::ptrdiff_t>(hs[k]), buf.end());
        got_bits += static_cast<uint32_t>(len * 8);
      }
    } else {
      std::printf("FAIL: unknown golden case %s\n", name.c_str());
      failures++;
      continue;
    }

    const bool bytes_ok = got.size() == static_cast<size_t>(c.nbytes) &&
                           std::memcmp(got.data(), c.bytes,
                                        static_cast<size_t>(c.nbytes)) == 0;
    const bool bits_ok = got_bits == c.bit_offset;
    std::printf("case=%s bytes=%zu/%d bit_offset=%u/%u %s\n", c.name,
                got.size(), c.nbytes, got_bits, c.bit_offset,
                (bytes_ok && bits_ok) ? "OK" : "MISMATCH");
    if (!bytes_ok || !bits_ok) failures++;
  }

  int count_failures = 0;
  for (int i = 0; i < av2vk::golden::kAvmBitWriterCountCaseCount; ++i) {
    const av2vk::golden::AvmBitWriterCountCase &c =
        av2vk::golden::kBitWriterCountCases[i];
    const int got = BitWriter::CountPrimitiveRefsubexpfin(c.n, c.k, c.ref, c.v);
    if (got != c.expected) {
      std::printf("FAIL: CountPrimitiveRefsubexpfin(%u,%u,%d,%d)=%d expected=%d\n",
                  c.n, c.k, c.ref, c.v, got, c.expected);
      count_failures++;
    }
    BitWriter w;
    w.WritePrimitiveRefsubexpfin(c.n, c.k, static_cast<uint16_t>(c.ref),
                                   static_cast<uint16_t>(c.v));
    if (static_cast<int>(w.bit_offset()) != c.expected) {
      std::printf("FAIL: WritePrimitiveRefsubexpfin wrote %u bits, expected %d\n",
                  static_cast<unsigned>(w.bit_offset()), c.expected);
      count_failures++;
    }
  }
  if (count_failures != 0) failures += count_failures;
  std::printf("count cases: %d/%d matched; failures=%d\n",
              av2vk::golden::kAvmBitWriterCountCaseCount - count_failures,
              av2vk::golden::kAvmBitWriterCountCaseCount, count_failures);

  if (failures != 0) {
    std::printf("FAIL: %d bit writer check(s) failed\n", failures);
    return 1;
  }
  std::printf("bit_writer_test PASS (%d byte cases, %d count cases, bit-exact with AVM v1.0.0)\n",
              av2vk::golden::kAvmBitWriterGoldenCaseCount,
              av2vk::golden::kAvmBitWriterCountCaseCount);
  return 0;
}
