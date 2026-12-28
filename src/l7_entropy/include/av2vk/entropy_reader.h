// Entropy reader (l7_entropy) for the AV2 Vulkan encoder.
// Host-side port of AVM v1.0.0's range decoder (od_ec_dec) and avm_reader
// symbol/literal helpers. The reader is the inverse of EntropyWriter.
#ifndef AV2VK_ENTROPY_READER_H_
#define AV2VK_ENTROPY_READER_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "av2vk/entropy_writer.h"

namespace av2vk {

// Fractional bit count helper mirrored from AVM avm_dsp/entcode.c
// (avm_od_ec_tell_frac).
uint64_t OdEcTellFrac(uint32_t nbits_total, uint32_t rng);

class EntropyReader {
 public:
  EntropyReader();
  ~EntropyReader();

  EntropyReader(const EntropyReader &) = delete;
  EntropyReader &operator=(const EntropyReader &) = delete;

  // Initializes the decoder over a copy of [data, data + size).
  // Mirrors avm_od_ec_dec_init (avm_dsp/entdec.c:75) and
  // avm_reader_init (avm_dsp/bitreader.c:16).
  void Start(const uint8_t *data, size_t size);

  void set_allow_update_cdf(bool allow);
  bool allow_update_cdf() const;

  // Equivalents of the AVM reader functions.
  int DecodeBoolQ15(unsigned int f);
  int DecodeProbBit(int probability);
  int DecodeBit();
  int DecodeLiteral(int bits);
  int DecodeUnary(int max_bits);
  int DecodeCdf(const CdfProb *cdf, int nsymbs);
  int ReadSymbol(CdfProb *cdf, int nsymbs);

  // avm_od_ec_dec_tell / avm_od_ec_dec_tell_frac.
  int Tell() const;
  uint64_t TellFrac() const;

  // avm_reader_has_overflowed: true if decoding consumed more bytes than
  // were supplied.
  bool HasOverflowed() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace av2vk

#endif  // AV2VK_ENTROPY_READER_H_
