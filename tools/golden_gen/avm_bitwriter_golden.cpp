// Golden generator for the AV2 bitstream bit writer (l8_bitstream).
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   avm_dsp/bitwriter_buffer.c/.h: avm_write_bit_buffer and all avm_wb_* APIs
//   avm_dsp/recenter.h: recenter_nonneg / recenter_finite_nonneg
//   av2/encoder/bitstream.c: av2_write_obu_header, av2_write_uleb_obu_size,
//                              av2_add_trailing_bits
//   avm/avm_codec.h: OBU_TYPE values; av2/common/enums.h TLAYER_BITS=2,
//                     GLOBAL_XLAYER_ID=31
//
// Includes AVM's real bitwriter_buffer.h and links avm.lib.
#include "avm/avm_codec.h"
#include "avm_dsp/bitwriter_buffer.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

extern "C" {
uint32_t av2_write_obu_header(int obu_type, int obu_temporal, int obu_layer,
                               uint8_t *const dst);
int av2_write_uleb_obu_size(size_t obu_header_size, size_t obu_payload_size,
                             uint8_t *dest);
void av2_add_trailing_bits(struct avm_write_bit_buffer *wb);
}

namespace {

struct ByteCase {
  std::string name;
  uint32_t bit_offset = 0;
  std::vector<uint8_t> bytes;
};

struct CountCase {
  uint16_t n;
  uint16_t k;
  int16_t ref;
  int16_t v;
  int expected;
};

void DoBitOps(avm_write_bit_buffer *wb) {
  const int bits[] = {1, 0, 1, 1, 0, 0, 0, 1};
  for (int b : bits) avm_wb_write_bit(wb, b);
  avm_wb_write_literal(wb, 0x2A, 6);
  avm_wb_write_unsigned_literal(wb, 0xDEADBEEFu, 32);
  avm_wb_write_literal(wb, 0x5, 3);
  avm_wb_overwrite_bit(wb, 1);
  avm_wb_overwrite_bit(wb, 0);
  avm_wb_overwrite_literal(wb, 0x3, 2);
  avm_wb_write_inv_signed_literal(wb, -3, 5);

  const uint32_t uvlc_values[] = {0u, 1u, 2u, 3u, 4u, 7u, 8u, 127u,
                                   128u, 100000u, 4294967294u};
  for (uint32_t v : uvlc_values) avm_wb_write_uvlc(wb, v);

  const int32_t svlc_values[] = {0, -1, 1, -2, 2, -100, 100, 1000};
  for (int32_t v : svlc_values) avm_wb_write_svlc(wb, v);

  const uint16_t q_n[] = {1, 2, 3, 5, 17};
  for (uint16_t n : q_n) {
    for (uint16_t v = 0; v < n; ++v) {
      avm_wb_write_primitive_quniform(wb, n, v);
    }
  }

  const uint16_t rq[][2] = {{5, 2}, {8, 0}, {3, 1}};
  for (const auto &nr : rq) {
    for (uint16_t v = 0; v < nr[0]; ++v) {
      avm_wb_write_primitive_ref_quniform(wb, nr[0], nr[1], v);
    }
  }

  const uint16_t ref_par[][3] = {{4, 0, 1}, {16, 2, 5}, {32, 3, 17}};
  for (const auto &p : ref_par) {
    for (uint16_t v = 0; v < p[0]; ++v) {
      avm_wb_write_primitive_refsubexpfin(wb, p[0], p[1], p[2], v);
    }
  }

  for (int16_t ref = -2; ref <= 2; ++ref) {
    for (int16_t v = -2; v <= 2; ++v) {
      avm_wb_write_signed_primitive_refsubexpfin(wb, 5, 1, ref, v);
    }
  }

  const uint32_t rice[][2] = {{0, 0}, {1, 0}, {0, 1}, {7, 3}, {100, 3}, {500, 5}};
  for (const auto &d : rice) {
    avm_wb_write_rice_golomb(wb, d[0], static_cast<int>(d[1]));
  }
  avm_wb_write_bit(wb, 1);
  avm_wb_write_bit(wb, 0);
  avm_wb_write_bit(wb, 1);
}

uint32_t UlebLen(uint32_t value) {
  uint32_t size = 0;
  do {
    ++size;
    value >>= 7;
  } while (value != 0);
  return size;
}

std::vector<ByteCase> BuildByteCases() {
  std::vector<ByteCase> cases;

  {
    ByteCase c;
    c.name = "bit_ops";
    uint8_t buffer[1024];
    std::memset(buffer, 0, sizeof(buffer));
    avm_write_bit_buffer wb = {buffer, 0};
    DoBitOps(&wb);
    c.bit_offset = wb.bit_offset;
    c.bytes.assign(buffer, buffer + avm_wb_bytes_written(&wb));
    cases.push_back(c);
  }

  {
    ByteCase c;
    c.name = "uleb_values";
    uint8_t buffer[1024];
    std::memset(buffer, 0, sizeof(buffer));
    avm_write_bit_buffer wb = {buffer, 0};
    const uint32_t values[] = {0u, 1u, 2u, 127u, 128u, 255u, 16383u,
                                16384u, 2097151u, 2097152u, 4294967295u};
    for (uint32_t v : values) avm_wb_write_uleb(&wb, v);
    c.bit_offset = wb.bit_offset;
    c.bytes.assign(buffer, buffer + avm_wb_bytes_written(&wb));
    cases.push_back(c);
  }

  {
    ByteCase c;
    c.name = "trailing_aligned";
    uint8_t buffer[16];
    std::memset(buffer, 0, sizeof(buffer));
    avm_write_bit_buffer wb = {buffer, 0};
    avm_wb_write_literal(&wb, 0xAB, 8);
    av2_add_trailing_bits(&wb);
    c.bit_offset = wb.bit_offset;
    c.bytes.assign(buffer, buffer + avm_wb_bytes_written(&wb));
    cases.push_back(c);
  }

  {
    ByteCase c;
    c.name = "trailing_unaligned";
    uint8_t buffer[16];
    std::memset(buffer, 0, sizeof(buffer));
    avm_write_bit_buffer wb = {buffer, 0};
    avm_wb_write_literal(&wb, 0x5, 3);
    av2_add_trailing_bits(&wb);
    c.bit_offset = wb.bit_offset;
    c.bytes.assign(buffer, buffer + avm_wb_bytes_written(&wb));
    cases.push_back(c);
  }

  {
    ByteCase c;
    c.name = "obu_headers";
    struct Cfg {
      int type;
      int temporal;
      int layer;
    } cfgs[] = {{OBU_SEQUENCE_HEADER, 0, 0}, {OBU_SEQUENCE_HEADER, 1, 3},
                 {OBU_TEMPORAL_DELIMITER, 0, 31},
                 {OBU_MULTI_STREAM_DECODER_OPERATION, 0, 31},
                 {OBU_PADDING, 3, 5}, {OBU_METADATA_SHORT, 0, 0}};
    for (const Cfg &cfg : cfgs) {
      uint8_t hdr[8];
      std::memset(hdr, 0, sizeof(hdr));
      const uint32_t size =
          av2_write_obu_header(cfg.type, cfg.temporal, cfg.layer, hdr);
      for (uint32_t i = 0; i < size; ++i) c.bytes.push_back(hdr[i]);
      c.bit_offset += size * 8;
    }
    cases.push_back(c);
  }

  {
    ByteCase c;
    c.name = "uleb_obu_sizes";
    const size_t hs[] = {1, 1, 1, 1, 2, 2, 3};
    const size_t ps[] = {0, 1, 127, 128, 16383, 16384, 268435455u};
    for (size_t i = 0; i < sizeof(hs) / sizeof(hs[0]); ++i) {
      uint8_t buf[32];
      std::memset(buf, 0, sizeof(buf));
      const int rc = av2_write_uleb_obu_size(hs[i], ps[i], buf);
      if (rc != 0) {
        std::fprintf(stderr, "av2_write_uleb_obu_size failed rc=%d\n", rc);
        std::exit(3);
      }
      const uint32_t len = UlebLen(static_cast<uint32_t>(ps[i]));
      for (uint32_t j = 0; j < len; ++j) c.bytes.push_back(buf[hs[i] + j]);
      c.bit_offset += len * 8;
    }
    cases.push_back(c);
  }

  return cases;
}

std::vector<CountCase> BuildCountCases() {
  std::vector<CountCase> out;
  const uint16_t nk[][3] = {{4, 0, 1}, {16, 2, 5}, {100, 3, 50}};
  for (const auto &p : nk) {
    for (uint16_t v = 0; v < p[0]; ++v) {
      if (p[0] == 100 && !(v < 3 || v == 49 || v == 50 || v == 51 || v > 96)) {
        continue;
      }
      CountCase c;
      c.n = p[0];
      c.k = p[1];
      c.ref = p[2];
      c.v = v;
      c.expected = avm_wb_count_primitive_refsubexpfin(
          p[0], p[1], p[2], v);
      out.push_back(c);
    }
  }
  return out;
}

std::string GenerateHeader(const std::vector<ByteCase> &cases,
                            const std::vector<CountCase> &counts) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_bitwriter_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Uses AVM's real avm_write_bit_buffer / avm_wb_* APIs and the pinned "
         "AVM static library.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_BITWRITER_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_BITWRITER_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmBitWriterGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  uint32_t bit_offset;\n";
  out << "  int nbytes;\n";
  out << "  const uint8_t *bytes;\n";
  out << "};\n\n";
  out << "struct AvmBitWriterCountCase {\n";
  out << "  uint16_t n;\n";
  out << "  uint16_t k;\n";
  out << "  int16_t ref;\n";
  out << "  int16_t v;\n";
  out << "  int expected;\n";
  out << "};\n\n";
  for (size_t i = 0; i < cases.size(); ++i) {
    out << "// " << cases[i].name << ": " << cases[i].bytes.size()
        << " bytes, bit_offset=" << cases[i].bit_offset << "\n";
    out << "inline constexpr uint8_t kBitWriterCase" << i << "Bytes[] = {\n";
    for (size_t j = 0; j < cases[i].bytes.size(); ++j) {
      if (j % 16 == 0) out << "   ";
      out << " 0x" << std::hex << static_cast<int>(cases[i].bytes[j])
          << std::dec << ",";
      if (j % 16 == 15 || j + 1 == cases[i].bytes.size()) out << "\n";
    }
    if (cases[i].bytes.empty()) out << "    0\n";
    out << "};\n\n";
  }
  out << "inline constexpr AvmBitWriterGoldenCase kBitWriterGoldenCases[] = {\n";
  for (size_t i = 0; i < cases.size(); ++i) {
    out << "    {\"" << cases[i].name << "\", " << cases[i].bit_offset << ", "
        << cases[i].bytes.size() << ", kBitWriterCase" << i << "Bytes},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBitWriterGoldenCaseCount = " << cases.size()
      << ";\n\n";
  out << "inline constexpr AvmBitWriterCountCase kBitWriterCountCases[] = {\n";
  for (const CountCase &c : counts) {
    out << "    {" << c.n << ", " << c.k << ", " << c.ref << ", " << c.v
        << ", " << c.expected << "},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmBitWriterCountCaseCount = " << counts.size()
      << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_BITWRITER_GOLDEN_H_\n";
  return out.str();
}

bool ReadFile(const char *path, std::string *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  *out = std::string(std::istreambuf_iterator<char>(in),
                      std::istreambuf_iterator<char>());
  return true;
}

size_t FirstDifference(const std::string &a, const std::string &b) {
  const size_t n = a.size() < b.size() ? a.size() : b.size();
  for (size_t i = 0; i < n; ++i) {
    if (a[i] != b[i]) return i;
  }
  if (a.size() != b.size()) return n;
  return std::string::npos;
}

}  // namespace

int main(int argc, char **argv) {
  const std::vector<ByteCase> cases = BuildByteCases();
  const std::vector<CountCase> counts = BuildCountCases();
  const std::string generated = GenerateHeader(cases, counts);
  if (argc == 1) {
    std::fwrite(generated.data(), 1, generated.size(), stdout);
    return 0;
  }
  if (argc == 3 && std::strcmp(argv[1], "--write") == 0) {
    std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
    if (!out) {
      std::fprintf(stderr, "cannot open %s for writing\n", argv[2]);
      return 1;
    }
    out.write(generated.data(), static_cast<std::streamsize>(generated.size()));
    if (!out) {
      std::fprintf(stderr, "write failed: %s\n", argv[2]);
      return 1;
    }
    std::printf("WROTE %s bytes=%zu cases=%zu count_cases=%zu\n", argv[2],
                generated.size(), cases.size(), counts.size());
    return 0;
  }
  if (argc == 3 && std::strcmp(argv[1], "--verify") == 0) {
    std::string actual;
    if (!ReadFile(argv[2], &actual)) {
      std::printf("RESULT FAIL: cannot read %s\n", argv[2]);
      return 1;
    }
    const size_t diff = FirstDifference(generated, actual);
    if (diff != std::string::npos) {
      std::printf("RESULT FAIL: %s differs from AVM-generated golden at byte "
                  "%zu (expected %zu bytes, actual %zu bytes)\n",
                  argv[2], diff, generated.size(), actual.size());
      return 1;
    }
    std::printf("RESULT PASS: %s matches AVM v1.0.0 bit writer output "
                "(%zu bytes, %zu cases, %zu count cases)\n",
                argv[2], actual.size(), cases.size(), counts.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kBitWriterGoldenCases[] = {\n");
    if (pos == std::string::npos) {
      std::printf("SELFTEST FAIL: marker not found\n");
      return 1;
    }
    const size_t digit = tampered.find_first_of("0123456789", pos);
    if (digit == std::string::npos) {
      std::printf("SELFTEST FAIL: no digit found\n");
      return 1;
    }
    tampered[digit] = (tampered[digit] == '9') ? '0' : (tampered[digit] + 1);
    if (FirstDifference(generated, tampered) == std::string::npos) {
      std::printf("SELFTEST FAIL: tampered output not detected\n");
      return 1;
    }
    if (FirstDifference(generated, generated) != std::string::npos) {
      std::printf("SELFTEST FAIL: identical output reported as different\n");
      return 1;
    }
    std::printf("SELFTEST PASS: pristine golden accepted; tampered byte "
                "detected at %zu\n", digit);
    return 0;
  }
  std::fprintf(stderr, "usage: avm_bitwriter_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
