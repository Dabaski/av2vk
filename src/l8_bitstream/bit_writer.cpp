// Bitstream layer (l8_bitstream) for the AV2 Vulkan encoder.
//
// Ported 1:1 from AVM v1.0.0:
//   third_party/avm/avm_dsp/bitwriter_buffer.c/.h
//   third_party/avm/avm_dsp/recenter.h
//   third_party/avm/av2/encoder/bitstream.c
//     av2_write_obu_header (line 5892), av2_write_uleb_obu_size (line 5915),
//     av2_add_trailing_bits (line 5939)
// AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
#include "av2vk/bit_writer.h"

#include <cassert>
#include <climits>
#include <cstdint>
#include <limits>

namespace av2vk {
namespace {

constexpr int kTlayerBits = 2;
constexpr int kGlobalXLayerId = 31;

int GetMsb(unsigned int n) {
  int bits = 0;
  while (n != 0) {
    n >>= 1;
    ++bits;
  }
  return bits - 1;
}

// avm_dsp/recenter.h recenter_nonneg / recenter_finite_nonneg.
uint16_t RecenterNonneg(uint16_t r, uint16_t v) {
  if (v > (r << 1)) {
    return v;
  } else if (v >= r) {
    return static_cast<uint16_t>((v - r) << 1);
  } else {
    return static_cast<uint16_t>(((r - v) << 1) - 1);
  }
}

uint16_t RecenterFiniteNonneg(uint16_t n, uint16_t r, uint16_t v) {
  if ((r << 1) <= n) {
    return RecenterNonneg(r, v);
  } else {
    return RecenterNonneg(static_cast<uint16_t>(n - 1 - r),
                           static_cast<uint16_t>(n - 1 - v));
  }
}

int CountPrimitiveQuniform(uint16_t n, uint16_t v) {
  int bits = 0;
  if (n <= 1) return 0;
  assert(v < n);
  const int l = GetMsb(n) + 1;
  const int m = (1 << l) - n;
  if (v < m) {
    bits += l - 1;
  } else {
    bits += l;
  }
  return bits;
}

void WritePrimitiveSubexpfin(BitWriter *wb, uint16_t n, uint16_t k,
                               uint16_t v) {
  int i = 0;
  int mk = 0;
  while (1) {
    const int b = (i ? k + i - 1 : k);
    const int a = (1 << b);
    if (n <= mk + 3 * a) {
      wb->WritePrimitiveQuniform(static_cast<uint16_t>(n - mk),
                                   static_cast<uint16_t>(v - mk));
      break;
    } else {
      const int t = (v >= mk + a);
      wb->WriteBit(t);
      if (t) {
        i = i + 1;
        mk += a;
      } else {
        wb->WriteLiteral(v - mk, b);
        break;
      }
    }
  }
}

int CountPrimitiveSubexpfin(uint16_t n, uint16_t k, uint16_t v) {
  int bits = 0;
  int i = 0;
  int mk = 0;
  while (1) {
    const int b = (i ? k + i - 1 : k);
    const int a = (1 << b);
    if (n <= mk + 3 * a) {
      bits += CountPrimitiveQuniform(static_cast<uint16_t>(n - mk),
                                       static_cast<uint16_t>(v - mk));
      break;
    } else {
      const int t = (v >= mk + a);
      bits++;
      if (t) {
        i = i + 1;
        mk += a;
      } else {
        bits += b;
        break;
      }
    }
  }
  return bits;
}

}  // namespace

size_t UlebSizeInBytes(uint64_t value) {
  size_t size = 0;
  do {
    ++size;
  } while ((value >>= 7) != 0);
  return size;
}

BitWriter::BitWriter() = default;

BitWriter::BitWriter(size_t initial_capacity) {
  buffer_.reserve(initial_capacity);
}

void BitWriter::Reset() {
  buffer_.clear();
  bit_offset_ = 0;
}

bool BitWriter::is_byte_aligned() const { return (bit_offset_ % 8) == 0; }

uint32_t BitWriter::bytes_written() const {
  return bit_offset_ / 8 + (bit_offset_ % 8 > 0 ? 1 : 0);
}

uint32_t BitWriter::bit_offset() const { return bit_offset_; }

const std::vector<uint8_t> &BitWriter::buffer() const { return buffer_; }

void BitWriter::EnsureByte(size_t index) {
  if (buffer_.size() <= index) {
    buffer_.resize(index + 1, 0);
  }
}

void BitWriter::WriteBit(int bit) {
  const int off = static_cast<int>(bit_offset_);
  const size_t p = static_cast<size_t>(off / 8);
  const int q = 7 - (off % 8);
  EnsureByte(p);
  if (q == 7) {
    // Zero next char and write bit.
    buffer_[p] = static_cast<uint8_t>(bit << q);
  } else {
    buffer_[p] = static_cast<uint8_t>((buffer_[p] & ~(1 << q)) | (bit << q));
  }
  bit_offset_ = static_cast<uint32_t>(off + 1);
}

void BitWriter::OverwriteBit(int bit) {
  const int off = static_cast<int>(bit_offset_);
  const size_t p = static_cast<size_t>(off / 8);
  const int q = 7 - (off % 8);
  EnsureByte(p);
  buffer_[p] = static_cast<uint8_t>((buffer_[p] & ~(1 << q)) | (bit << q));
  bit_offset_ = static_cast<uint32_t>(off + 1);
}

void BitWriter::WriteLiteral(int data, int bits) {
  assert(bits <= 31);
  for (int bit = bits - 1; bit >= 0; --bit) {
    WriteBit((data >> bit) & 1);
  }
}

void BitWriter::WriteUnsignedLiteral(uint32_t data, int bits) {
  assert(bits <= 32);
  for (int bit = bits - 1; bit >= 0; --bit) {
    WriteBit(static_cast<int>((data >> bit) & 1u));
  }
}

void BitWriter::OverwriteLiteral(int data, int bits) {
  for (int bit = bits - 1; bit >= 0; --bit) {
    OverwriteBit((data >> bit) & 1);
  }
}

void BitWriter::WriteInvSignedLiteral(int data, int bits) {
  WriteLiteral(data, bits + 1);
}

// AVM: avm_wb_write_uvlc.
void BitWriter::WriteUvlc(uint32_t v) {
  assert(v != UINT32_MAX);
  ++v;
  const int leading_zeroes = GetMsb(v);
  WriteLiteral(0, leading_zeroes);
  WriteUnsignedLiteral(v, leading_zeroes + 1);
}

// AVM: avm_wb_write_svlc.
void BitWriter::WriteSvlc(int32_t v) {
  assert(v != INT32_MIN);
  if (v <= 0) {
    const uint32_t abs_val = static_cast<uint32_t>(-v);
    WriteUvlc(2 * abs_val);
  } else {
    const uint32_t abs_val = static_cast<uint32_t>(v);
    WriteUvlc(2 * abs_val - 1);
  }
}

void BitWriter::WritePrimitiveQuniform(uint16_t n, uint16_t v) {
  if (n <= 1) return;
  assert(v < n);
  const int l = GetMsb(n) + 1;
  const int m = (1 << l) - n;
  if (v < m) {
    WriteLiteral(v, l - 1);
  } else {
    WriteLiteral(m + ((v - m) >> 1), l - 1);
    WriteBit((v - m) & 1);
  }
}

void BitWriter::WritePrimitiveRefQuniform(uint16_t n, uint16_t r, uint16_t v) {
  const int unequal = (v != r);
  WriteBit(unequal);
  if (unequal) {
    v -= (v > r);
    WritePrimitiveQuniform(static_cast<uint16_t>(n - 1), v);
  }
}

void BitWriter::WritePrimitiveRefsubexpfin(uint16_t n, uint16_t k,
                                            uint16_t ref, uint16_t v) {
  assert(ref < n);
  assert(v < n);
  WritePrimitiveSubexpfin(this, n, k, RecenterFiniteNonneg(n, ref, v));
}

void BitWriter::WriteSignedPrimitiveRefsubexpfin(uint16_t n, uint16_t k,
                                                  int16_t ref, int16_t v) {
  assert(n > 0);
  const uint16_t offset = n - 1;
  const uint16_t scaled_n = static_cast<uint16_t>((n << 1) - 1);
  WritePrimitiveRefsubexpfin(scaled_n, k,
                              static_cast<uint16_t>(ref + offset),
                              static_cast<uint16_t>(v + offset));
}

int BitWriter::CountPrimitiveRefsubexpfin(uint16_t n, uint16_t k, int16_t ref,
                                           int16_t v) {
  assert(ref < n);
  assert(v < n);
  return CountPrimitiveSubexpfin(n, k, RecenterFiniteNonneg(n, ref, v));
}

void BitWriter::WriteUleb(uint32_t value) {
  assert(is_byte_aligned());
  uint32_t enc_val = value;
  const size_t leb_size = UlebSizeInBytes(enc_val);
  for (size_t i = 0; i < leb_size; ++i) {
    uint8_t encoded_byte = static_cast<uint8_t>(enc_val & 0x7f);
    enc_val >>= 7;
    if (enc_val != 0) {
      encoded_byte = static_cast<uint8_t>(encoded_byte | 0x80);
    }
    WriteLiteral(encoded_byte, 8);
  }
}

void BitWriter::WriteRiceGolomb(uint32_t data, int k) {
  assert(k <= 26);
  const uint32_t quotient = data >> k;
  assert(quotient < 32);
  const uint32_t mask = (1u << k) - 1u;
  const uint32_t remainder = data & mask;
  for (uint32_t i = 0; i < quotient; ++i) {
    WriteBit(1);
  }
  WriteBit(0);
  WriteUnsignedLiteral(remainder, k);
}

// AVM: av2_add_trailing_bits (av2/encoder/bitstream.c:5939).
void BitWriter::AddTrailingBits() {
  if (is_byte_aligned()) {
    WriteLiteral(0x80, 8);
  } else {
    // Assumes that the other bits are already 0s.
    WriteBit(1);
  }
}

// AVM: av2_write_obu_header (av2/encoder/bitstream.c:5892).
uint32_t WriteObuHeader(int obu_type, int obu_temporal, int obu_layer,
                         BitWriter *writer) {
  assert(writer != nullptr);
  assert((obu_type != 20 || (obu_temporal == 0 && obu_layer == kGlobalXLayerId)) &&
         "OBU_MULTI_STREAM_DECODER_OPERATION constraints");
  assert((obu_type != 2 || obu_layer == kGlobalXLayerId) &&
         "OBU_TEMPORAL_DELIMITER constraints");
  const int obu_header_extension_flag =
      (obu_type != 20 && obu_type != 2 && obu_layer != 0);
  const uint32_t start = writer->bit_offset();
  writer->WriteBit(obu_header_extension_flag);
  writer->WriteLiteral(obu_type, 5);
  writer->WriteLiteral(obu_temporal, kTlayerBits);
  if (obu_header_extension_flag) {
    writer->WriteLiteral(obu_layer, 8);
  }
  return ((writer->bit_offset() - start) + 7) / 8;
}

// AVM: av2_write_uleb_obu_size (av2/encoder/bitstream.c:5915).
bool WriteUlebObuSize(size_t obu_header_size, size_t obu_payload_size,
                       std::vector<uint8_t> *dest) {
  if (dest == nullptr) return false;
  if (obu_payload_size > std::numeric_limits<uint32_t>::max()) return false;
  const size_t leb_size = UlebSizeInBytes(obu_payload_size);
  if (leb_size > sizeof(uint32_t)) return false;
  if (dest->size() < obu_header_size + leb_size) {
    dest->resize(obu_header_size + leb_size, 0);
  }
  uint64_t value = obu_payload_size;
  for (size_t i = 0; i < leb_size; ++i) {
    uint8_t byte = static_cast<uint8_t>(value & 0x7f);
    value >>= 7;
    if (value != 0) byte |= 0x80;
    (*dest)[obu_header_size + i] = byte;
  }
  return true;
}

bool AppendObu(int obu_type, int obu_temporal, int obu_layer,
                const uint8_t *payload, size_t payload_size,
                std::vector<uint8_t> *out) {
  if (out == nullptr) return false;
  if (payload_size > 0 && payload == nullptr) return false;
  BitWriter header;
  const uint32_t header_size =
      WriteObuHeader(obu_type, obu_temporal, obu_layer, &header);
  const uint64_t total_size =
      static_cast<uint64_t>(header_size) + static_cast<uint64_t>(payload_size);
  if (total_size > std::numeric_limits<uint32_t>::max()) return false;

  // ULEB128 size field, then header, then payload.
  uint64_t value = total_size;
  const size_t leb_size = UlebSizeInBytes(value);
  for (size_t i = 0; i < leb_size; ++i) {
    uint8_t byte = static_cast<uint8_t>(value & 0x7f);
    value >>= 7;
    if (value != 0) byte |= 0x80;
    out->push_back(byte);
  }
  out->insert(out->end(), header.buffer().begin(), header.buffer().end());
  if (payload_size > 0) {
    out->insert(out->end(), payload, payload + payload_size);
  }
  return true;
}

bool AppendTemporalDelimiterObu(std::vector<uint8_t> *out) {
  return AppendObu(2, 0, 0, nullptr, 0, out);
}

std::vector<uint8_t> MakeIvfHeader(uint16_t width, uint16_t height,
                                    uint32_t rate, uint32_t scale,
                                    uint32_t frame_count) {
  std::vector<uint8_t> h(32, 0);
  h[0] = 'D';
  h[1] = 'K';
  h[2] = 'I';
  h[3] = 'F';
  // version = 0 at offset 4, header size = 32 at offset 6
  h[6] = 0x20;
  h[8] = 'A';
  h[9] = 'V';
  h[10] = '0';
  h[11] = '2';
  h[12] = static_cast<uint8_t>(width & 0xff);
  h[13] = static_cast<uint8_t>((width >> 8) & 0xff);
  h[14] = static_cast<uint8_t>(height & 0xff);
  h[15] = static_cast<uint8_t>((height >> 8) & 0xff);
  for (int i = 0; i < 4; ++i) {
    h[16 + i] = static_cast<uint8_t>((rate >> (8 * i)) & 0xff);
    h[20 + i] = static_cast<uint8_t>((scale >> (8 * i)) & 0xff);
    h[24 + i] = static_cast<uint8_t>((frame_count >> (8 * i)) & 0xff);
  }
  return h;
}

void AppendIvfFrame(const uint8_t *data, size_t size, uint64_t pts,
                      std::vector<uint8_t> *out) {
  if (out == nullptr) return;
  const uint32_t sz = static_cast<uint32_t>(size);
  const uint32_t lo = static_cast<uint32_t>(pts & 0xffffffffull);
  const uint32_t hi = static_cast<uint32_t>((pts >> 32) & 0xffffffffull);
  for (int i = 0; i < 4; ++i) out->push_back(static_cast<uint8_t>((sz >> (8 * i)) & 0xff));
  for (int i = 0; i < 4; ++i) out->push_back(static_cast<uint8_t>((lo >> (8 * i)) & 0xff));
  for (int i = 0; i < 4; ++i) out->push_back(static_cast<uint8_t>((hi >> (8 * i)) & 0xff));
  if (size > 0 && data != nullptr) out->insert(out->end(), data, data + size);
}

}  // namespace av2vk
