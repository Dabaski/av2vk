// Golden generator for the AV2 entropy reader port (l7_entropy).
//
// For each script, encodes with the pinned AVM avm_writer, decodes the result
// with the pinned AVM avm_reader / od_ec_dec, and records both the encoded
// bytes and the AVM-decoded expected values, final Tell(), TellFrac() and
// overflow status.
//
// Oracle (pinned, read-only): third_party/avm, tag v1.0.0, commit
// 966a7d7cd6fcf60360caf5dc413b2aeeb65e144d:
//   avm_dsp/bitwriter.h/.c avm_writer, avm_write_symbol, avm_write_literal,
//                           avm_write_bit, avm_write
//   avm_dsp/bitreader.h/.c avm_reader, avm_read_symbol, avm_read_literal,
//                           avm_read_bit, avm_read
//   avm_dsp/entdec.c/.h    avm_od_ec_dec_init, avm_od_ec_decode_bool_q15,
//                           avm_od_ec_decode_cdf_q15_c, avm_od_ec_dec_tell(_frac)
//   avm_dsp/entenc.c/.h    avm_od_ec_enc_init, avm_od_ec_encode_bool_q15,
//                           avm_od_ec_enc_done, avm_od_ec_enc_clear
#include "avm_dsp/bitreader.h"
#include "avm_dsp/bitwriter.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct GoldenCase {
  std::string name;
  std::vector<uint8_t> bytes;
  std::vector<int32_t> expected;
  int tell_bits = 0;
  uint64_t tell_frac = 0;
  int overflow = 0;
};

void WriteUniform4(const std::vector<int> &symbols, bool update,
                     std::vector<uint8_t> *out, int *nb_bits) {
  uint8_t buffer[65536];
  std::memset(buffer, 0, sizeof(buffer));
  avm_writer w;
  avm_start_encode(&w, buffer);
  w.allow_update_cdf = update ? 1 : 0;
  w.frame_symbol_count = 0;
  avm_cdf_prob cdf[8] = {24576, 16384, 8192, 0, 0, 2, 3, 4};
  for (int sym : symbols) avm_write_symbol(&w, sym, cdf, 4);
  *nb_bits = avm_stop_encode(&w);
  out->assign(buffer, buffer + w.pos);
}

void WriteUniform8(const std::vector<int> &symbols, std::vector<uint8_t> *out,
                     int *nb_bits) {
  uint8_t buffer[65536];
  std::memset(buffer, 0, sizeof(buffer));
  avm_writer w;
  avm_start_encode(&w, buffer);
  w.allow_update_cdf = 1;
  w.frame_symbol_count = 0;
  avm_cdf_prob cdf[12] = {28672, 24576, 20480, 16384, 12288,
                            8192,  4096,  0,     0,     2,
                            3,     4};
  for (int sym : symbols) avm_write_symbol(&w, sym, cdf, 8);
  *nb_bits = avm_stop_encode(&w);
  out->assign(buffer, buffer + w.pos);
}

void WriteLiteralAndProb(std::vector<uint8_t> *out, int *nb_bits) {
  uint8_t buffer[65536];
  std::memset(buffer, 0, sizeof(buffer));
  avm_writer w;
  avm_start_encode(&w, buffer);
  w.allow_update_cdf = 1;
  w.frame_symbol_count = 0;
  for (int i = 0; i < 32; ++i) avm_write_bit(&w, (0xACE1 >> (i % 16)) & 1);
  avm_write_literal(&w, 0x1234, 16);
  avm_write_literal(&w, 0xA5, 8);
  avm_write_literal(&w, 0x7, 3);
  for (int i = 0; i < 32; ++i) {
    avm_write(&w, (i * 11 + 3) & 1, (i % 2) ? 64 : 192);
  }
  *nb_bits = avm_stop_encode(&w);
  out->assign(buffer, buffer + w.pos);
}

std::vector<GoldenCase> BuildCases() {
  std::vector<GoldenCase> cases;

  // 1. uniform4 adaptive
  {
    std::vector<int> symbols;
    for (int i = 0; i < 100; ++i) symbols.push_back((i * 5 + 2) % 4);
    GoldenCase c;
    c.name = "uniform4_adaptive_100";
    int nb_bits = 0;
    WriteUniform4(symbols, true, &c.bytes, &nb_bits);
    avm_reader r;
    avm_reader_init(&r, c.bytes.data(), c.bytes.size());
    r.allow_update_cdf = 1;
    avm_cdf_prob cdf[8] = {24576, 16384, 8192, 0, 0, 2, 3, 4};
    for (int i = 0; i < 100; ++i) {
      const int got = avm_read_symbol(&r, cdf, 4, NULL);
      c.expected.push_back(got);
      if (got != symbols[static_cast<size_t>(i)]) {
        std::fprintf(stderr, "AVM reader roundtrip mismatch in %s at %d\n", c.name.c_str(), i);
        std::exit(3);
      }
    }
    c.tell_bits = avm_reader_tell(&r);
    c.tell_frac = avm_reader_tell_frac(&r);
    c.overflow = avm_reader_has_overflowed(&r);
    cases.push_back(c);
  }
  // 2. uniform4 fixed
  {
    std::vector<int> symbols;
    for (int i = 0; i < 100; ++i) symbols.push_back((i * 5 + 2) % 4);
    GoldenCase c;
    c.name = "uniform4_fixed_100";
    int nb_bits = 0;
    WriteUniform4(symbols, false, &c.bytes, &nb_bits);
    avm_reader r;
    avm_reader_init(&r, c.bytes.data(), c.bytes.size());
    r.allow_update_cdf = 0;
    avm_cdf_prob cdf[8] = {24576, 16384, 8192, 0, 0, 2, 3, 4};
    for (int i = 0; i < 100; ++i) {
      const int got = avm_read_symbol(&r, cdf, 4, NULL);
      c.expected.push_back(got);
      if (got != symbols[static_cast<size_t>(i)]) {
        std::fprintf(stderr, "AVM reader roundtrip mismatch in %s at %d\n", c.name.c_str(), i);
        std::exit(3);
      }
    }
    c.tell_bits = avm_reader_tell(&r);
    c.tell_frac = avm_reader_tell_frac(&r);
    c.overflow = avm_reader_has_overflowed(&r);
    cases.push_back(c);
  }
  // 3. uniform8 adaptive
  {
    std::vector<int> symbols;
    for (int i = 0; i < 80; ++i) symbols.push_back((i * 3 + 1) % 8);
    GoldenCase c;
    c.name = "uniform8_adaptive_80";
    int nb_bits = 0;
    WriteUniform8(symbols, &c.bytes, &nb_bits);
    avm_reader r;
    avm_reader_init(&r, c.bytes.data(), c.bytes.size());
    r.allow_update_cdf = 1;
    avm_cdf_prob cdf[12] = {28672, 24576, 20480, 16384, 12288,
                              8192,  4096,  0,     0,     2,
                              3,     4};
    for (int i = 0; i < 80; ++i) {
      const int got = avm_read_symbol(&r, cdf, 8, NULL);
      c.expected.push_back(got);
      if (got != symbols[static_cast<size_t>(i)]) {
        std::fprintf(stderr, "AVM reader roundtrip mismatch in %s at %d\n", c.name.c_str(), i);
        std::exit(3);
      }
    }
    c.tell_bits = avm_reader_tell(&r);
    c.tell_frac = avm_reader_tell_frac(&r);
    c.overflow = avm_reader_has_overflowed(&r);
    cases.push_back(c);
  }
  // 4. literal and probability bypass
  {
    GoldenCase c;
    c.name = "literal_and_prob";
    int nb_bits = 0;
    WriteLiteralAndProb(&c.bytes, &nb_bits);
    avm_reader r;
    avm_reader_init(&r, c.bytes.data(), c.bytes.size());
    r.allow_update_cdf = 1;
    for (int i = 0; i < 32; ++i) {
      c.expected.push_back(avm_read_bit(&r, NULL));
    }
    c.expected.push_back(avm_read_literal(&r, 16, NULL));
    c.expected.push_back(avm_read_literal(&r, 8, NULL));
    c.expected.push_back(avm_read_literal(&r, 3, NULL));
    for (int i = 0; i < 32; ++i) {
      c.expected.push_back(avm_read(&r, (i % 2) ? 64 : 192, NULL));
    }
    c.tell_bits = avm_reader_tell(&r);
    c.tell_frac = avm_reader_tell_frac(&r);
    c.overflow = avm_reader_has_overflowed(&r);
    cases.push_back(c);
  }
  // 5. raw bool_q15 encode/decode through od_ec_enc / od_ec_dec
  {
    GoldenCase c;
    c.name = "bool_q15_20";
    const int vals[] = {1, 0, 1, 1, 0, 0, 1, 0, 1, 0,
                         0, 1, 1, 0, 1, 0, 1, 1, 0, 0};
    const unsigned int fs[] = {4096,  8192,  16384, 24576, 30000, 16384, 1024,
                                 32000, 4096,  8192,  16384, 24576, 1024,  30000,
                                 16384, 8192,  4096,  24576, 30000, 1024};
    od_ec_enc enc;
    avm_od_ec_enc_init(&enc, 256);
    for (int i = 0; i < 20; ++i) {
      avm_od_ec_encode_bool_q15(&enc, vals[i], fs[i]);
    }
    uint32_t nbytes = 0;
    unsigned char *data = avm_od_ec_enc_done(&enc, &nbytes);
    c.bytes.assign(data, data + nbytes);
    avm_od_ec_enc_clear(&enc);
    od_ec_dec dec;
    avm_od_ec_dec_init(&dec, c.bytes.data(), static_cast<uint32_t>(c.bytes.size()));
    for (int i = 0; i < 20; ++i) {
      const int got = avm_od_ec_decode_bool_q15(&dec, fs[i]);
      c.expected.push_back(got);
      if (got != vals[i]) {
        std::fprintf(stderr, "AVM od_ec roundtrip mismatch in %s at %d\n", c.name.c_str(), i);
        std::exit(3);
      }
    }
    c.tell_bits = avm_od_ec_dec_tell(&dec);
    c.tell_frac = avm_od_ec_dec_tell_frac(&dec);
    c.overflow = 0;
    cases.push_back(c);
  }
  return cases;
}

std::string GenerateHeader(const std::vector<GoldenCase> &cases) {
  std::ostringstream out;
  out << "// Generated by tools/golden_gen/avm_entropy_reader_golden.cpp. DO NOT EDIT.\n";
  out << "// Oracle: pinned AVM v1.0.0, commit "
         "966a7d7cd6fcf60360caf5dc413b2aeeb65e144d.\n";
  out << "// Encoded by AVM avm_writer/od_ec_enc, decoded by AVM avm_reader/od_ec_dec.\n";
  out << "// Golden data only; not ported encoder behavior.\n";
  out << "#ifndef AV2VK_GENERATED_AVM_ENTROPY_READER_GOLDEN_H_\n";
  out << "#define AV2VK_GENERATED_AVM_ENTROPY_READER_GOLDEN_H_\n\n";
  out << "#include <cstdint>\n\n";
  out << "namespace av2vk {\nnamespace golden {\n\n";
  out << "struct AvmEntropyReaderGoldenCase {\n";
  out << "  const char *name;\n";
  out << "  int nbytes;\n";
  out << "  const uint8_t *bytes;\n";
  out << "  int expected_count;\n";
  out << "  const int32_t *expected;\n";
  out << "  int expected_tell;\n";
  out << "  uint64_t expected_tell_frac;\n";
  out << "  int expected_overflow;\n";
  out << "};\n\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "// " << c.name << ": bytes=" << c.bytes.size()
        << " decoded=" << c.expected.size() << " tell_bits=" << c.tell_bits
        << " tell_frac=" << c.tell_frac << " overflow=" << c.overflow << "\n";
    out << "inline constexpr uint8_t kEntropyReaderCase" << ci << "Bytes[] = {";
    for (size_t i = 0; i < c.bytes.size(); ++i) {
      out << " 0x" << std::hex << static_cast<int>(c.bytes[i]) << std::dec << ",";
      if (i % 16 == 15) out << "\n   ";
    }
    out << " };\n";
    out << "inline constexpr int32_t kEntropyReaderCase" << ci << "Expected[] = {";
    for (size_t i = 0; i < c.expected.size(); ++i) {
      out << " " << c.expected[i] << ",";
      if (i % 16 == 15) out << "\n   ";
    }
    out << " };\n\n";
  }
  out << "inline constexpr AvmEntropyReaderGoldenCase kEntropyReaderGoldenCases[] = {\n";
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    const GoldenCase &c = cases[ci];
    out << "    {\"" << c.name << "\", " << c.bytes.size() << ", kEntropyReaderCase"
        << ci << "Bytes, " << c.expected.size() << ", kEntropyReaderCase" << ci
        << "Expected, " << c.tell_bits << ", " << c.tell_frac << "ull, "
        << c.overflow << "},\n";
  }
  out << "};\n\n";
  out << "inline constexpr int kAvmEntropyReaderGoldenCaseCount = "
      << cases.size() << ";\n\n";
  out << "}  // namespace golden\n}  // namespace av2vk\n\n";
  out << "#endif  // AV2VK_GENERATED_AVM_ENTROPY_READER_GOLDEN_H_\n";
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
  const std::vector<GoldenCase> cases = BuildCases();
  const std::string generated = GenerateHeader(cases);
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
    std::printf("WROTE %s bytes=%zu cases=%zu\n", argv[2], generated.size(),
                cases.size());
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
    std::printf("RESULT PASS: %s matches AVM v1.0.0 entropy reader output "
                "(%zu bytes, %zu cases)\n",
                argv[2], actual.size(), cases.size());
    return 0;
  }
  if (argc == 2 && std::strcmp(argv[1], "--selftest") == 0) {
    std::string tampered = generated;
    const size_t pos = tampered.find("kEntropyReaderGoldenCases[] = {\n");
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
  std::fprintf(stderr, "usage: avm_entropy_reader_golden [--write <path> | --verify <path> | --selftest]\n");
  return 2;
}
