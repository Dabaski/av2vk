// Entropy writer layer (l7_entropy) for the AV2 Vulkan encoder.
// Host-side port of AVM v1.0.0's range encoder (od_ec_enc), CDF adaptation
// (update_cdf) and avm_writer symbol/literal helpers.
#ifndef AV2VK_ENTROPY_WRITER_H_
#define AV2VK_ENTROPY_WRITER_H_

#include <cstdint>
#include <memory>
#include <vector>

namespace av2vk {

using CdfProb = uint16_t;

constexpr int kEcProbShift = 7;
constexpr int kCdfProbBits = 15;
constexpr int kCdfProbTop = 1 << kCdfProbBits;
constexpr int kCdfInitTop = 32768;
constexpr int kCdfShift = 15 - kCdfProbBits;

// Probability helpers mirrored from AVM avm_dsp/prob.h.
uint8_t GetProb(unsigned int num, unsigned int den);
unsigned int OdEcProbScale(uint16_t p, unsigned int r, int n, int nsym);
unsigned int GetAdjustedProb(uint16_t p, int n, int nsym);

// CDF adaptation mirrored from AVM avm_dsp/prob.h update_cdf.
void UpdateCdf(CdfProb *cdf, int8_t val, int nsymbs);

// Mirrors AVM's avm_writer + od_ec_enc for the implemented operations.
// Usage: Start(); Write*...; int nb_bits = Stop(&bytes).
class EntropyWriter {
 public:
  EntropyWriter();
  ~EntropyWriter();

  EntropyWriter(const EntropyWriter &) = delete;
  EntropyWriter &operator=(const EntropyWriter &) = delete;

  // Initializes the entropy coder. AVM's avm_start_encode uses 62025.
  void Start(uint32_t buffer_size = 62025);

  void set_allow_update_cdf(bool allow);
  bool allow_update_cdf() const;

  // Equivalents of avm_write_bit, avm_write_literal, avm_write,
  // avm_write_cdf and avm_write_symbol.
  void WriteBit(int bit);
  void WriteLiteral(int data, int bits);
  void WriteProbBit(int bit, int probability);
  void WriteCdf(int symb, const CdfProb *cdf, int nsymbs);
  void WriteSymbol(int symb, CdfProb *cdf, int nsymbs);

  // Finishes the stream. Writes the final bytes to *bytes and returns the
  // bit count from AVM's avm_od_ec_enc_tell. Returns -1 on error.
  int Stop(std::vector<uint8_t> *bytes);

  // Same value as avm_od_ec_enc_tell on the current encoder state.
  int Tell() const;

  // Number of symbols counted by WriteSymbol (AVM frame_symbol_count).
  uint64_t symbol_count() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace av2vk

#endif  // AV2VK_ENTROPY_WRITER_H_
