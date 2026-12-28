// Bitstream layer (l8_bitstream) for the AV2 Vulkan encoder.
// MSB-first bit writer ported from AVM v1.0.0 avm_dsp/bitwriter_buffer.c,
// plus the OBU header and ULEB128-size helpers from av2/encoder/bitstream.c.
#ifndef AV2VK_BIT_WRITER_H_
#define AV2VK_BIT_WRITER_H_

#include <cstddef>
#include <cstdint>
#include <vector>

namespace av2vk {

// Number of bytes needed to encode value as unsigned LEB128.
size_t UlebSizeInBytes(uint64_t value);

// Mirrors avm_write_bit_buffer and the avm_wb_* API.
class BitWriter {
 public:
  BitWriter();
  explicit BitWriter(size_t initial_capacity);

  void Reset();

  bool is_byte_aligned() const;
  uint32_t bytes_written() const;
  uint32_t bit_offset() const;
  const std::vector<uint8_t> &buffer() const;

  void WriteBit(int bit);
  void OverwriteBit(int bit);
  void WriteLiteral(int data, int bits);
  void WriteUnsignedLiteral(uint32_t data, int bits);
  void OverwriteLiteral(int data, int bits);
  void WriteInvSignedLiteral(int data, int bits);
  void WriteUvlc(uint32_t v);
  void WriteSvlc(int32_t v);
  void WritePrimitiveQuniform(uint16_t n, uint16_t v);
  void WritePrimitiveRefQuniform(uint16_t n, uint16_t r, uint16_t v);
  void WritePrimitiveRefsubexpfin(uint16_t n, uint16_t k, uint16_t ref,
                                   uint16_t v);
  void WriteSignedPrimitiveRefsubexpfin(uint16_t n, uint16_t k, int16_t ref,
                                         int16_t v);
  static int CountPrimitiveRefsubexpfin(uint16_t n, uint16_t k, int16_t ref,
                                         int16_t v);
  void WriteUleb(uint32_t value);
  void WriteRiceGolomb(uint32_t data, int k);
  void AddTrailingBits();

 private:
  void EnsureByte(size_t index);

  std::vector<uint8_t> buffer_;
  uint32_t bit_offset_ = 0;
};

// Mirrors av2_write_obu_header (av2/encoder/bitstream.c:5892).
// Writes at the writer's current bit offset; returns bytes written by the
// header. On a fresh BitWriter this equals AVM's return value.
uint32_t WriteObuHeader(int obu_type, int obu_temporal, int obu_layer,
                         BitWriter *writer);

// Mirrors av2_write_uleb_obu_size (av2/encoder/bitstream.c:5915): encodes
// obu_payload_size as ULEB128 into *dest starting at obu_header_size.
// Returns false for null dest or a payload that needs more than 4 ULEB bytes
// (AVM's uint32 staging limit).
bool WriteUlebObuSize(size_t obu_header_size, size_t obu_payload_size,
                       std::vector<uint8_t> *dest);

// Appends one AV2 OBU in the layout read by AVM's
// avm_read_obu_header_and_size: ULEB128 size (bytes of header + payload),
// then the OBU header (WriteObuHeader semantics), then the payload bytes.
// Returns false for null buffers or when the total size exceeds uint32_t.
bool AppendObu(int obu_type, int obu_temporal, int obu_layer,
                const uint8_t *payload, size_t payload_size,
                std::vector<uint8_t> *out);

// Appends the AV2 temporal delimiter OBU (type 2, no payload): bytes 0x01 0x08.
bool AppendTemporalDelimiterObu(std::vector<uint8_t> *out);

// Builds the 32-byte IVF file header produced by AVM's ivf_write_file_header
// (third_party/avm/common/ivfenc.c). fourcc is "AV02". rate is stored at
// offset 16 (cfg->g_timebase.den), scale at offset 20 (g_timebase.num).
std::vector<uint8_t> MakeIvfHeader(uint16_t width, uint16_t height,
                                    uint32_t rate, uint32_t scale,
                                    uint32_t frame_count);

// Appends a 12-byte IVF frame header (little-endian frame size, then pts
// low/high 32 bits) followed by the frame bytes, matching AVM's
// ivf_write_frame_header + fwrite of the packet payload.
void AppendIvfFrame(const uint8_t *data, size_t size, uint64_t pts,
                      std::vector<uint8_t> *out);

}  // namespace av2vk

#endif  // AV2VK_BIT_WRITER_H_
