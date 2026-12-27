// Entropy writer layer (l7_entropy) for the AV2 Vulkan encoder.
//
// Port of the AVM v1.0.0 range encoder and adaptive-CDF writer:
//   third_party/avm/avm_dsp/entenc.c   (od_ec_enc_*)
//   third_party/avm/avm_dsp/entcode.c  (av2_prob_inc_tbl, avm_od_ec_tell_frac)
//   third_party/avm/avm_dsp/prob.h     (update_cdf, od_ec_prob_scale, ...)
//   third_party/avm/avm_dsp/bitwriter.h/.c (avm_writer, avm_write_*)
// AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
// The algorithm is kept 1:1 so the emitted bytes match AVM bit-for-bit.
#include "av2vk/entropy_writer.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace av2vk {
namespace {

constexpr int kOdBitres = 16;
constexpr int kMaxProb = 0x7FFFFF;

// AVM avm_dsp/entcode.c av2_prob_inc_tbl[15][16] (0xFFFF represents -1 in
// the uint16_t source table).
const uint16_t kAv2ProbIncTbl[15][16] = {
  { 8, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 10, 5, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 12, 8, 4, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 12, 9, 6, 3, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 13, 10, 8, 5, 2, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 13, 11, 9, 6, 4, 2, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 12, 10, 8, 6, 4, 2, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 12, 10, 8, 7, 5, 3, 1, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 12, 11, 9, 8, 6, 4, 3, 1, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 13, 11, 10, 8, 7, 5, 4, 2, 1, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 13, 12, 10, 9, 8, 6, 5, 4, 2, 1, 0, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 13, 12, 11, 9, 8, 7, 6, 4, 3, 2, 1, 0, 0xFFFF, 0xFFFF, 0xFFFF },
  { 14, 13, 12, 11, 10, 9, 8, 6, 5, 4, 3, 2, 1, 0, 0xFFFF, 0xFFFF },
  { 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 0xFFFF },
  { 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0 }
};
constexpr int kProbIncTblWidth = 16;

struct OdEcEnc {
  std::vector<uint8_t> buf;
  std::vector<uint16_t> precarry_buf;
  uint32_t storage = 0;
  uint32_t precarry_storage = 0;
  uint32_t offs = 0;
  uint64_t low = 0;
  uint16_t rng = 0x8000;
  int16_t cnt = -9;
  int error = 0;
};

int GetMsb(unsigned int n) {
  int bits = 0;
  while (n != 0) {
    n >>= 1;
    ++bits;
  }
  return bits - 1;
}

int OdIlogNz(unsigned int x) { return 1 + GetMsb(x); }

void OdEcEncReset(OdEcEnc *enc) {
  enc->offs = 0;
  enc->low = 0;
  enc->rng = 0x8000;
  // -9 so it crosses zero after one byte plus one carry bit.
  enc->cnt = -9;
  enc->error = 0;
}

void OdEcEncInit(OdEcEnc *enc, uint32_t size) {
  OdEcEncReset(enc);
  enc->buf.assign(size, 0);
  enc->storage = size;
  enc->precarry_buf.assign(size, 0);
  enc->precarry_storage = size;
}

void OdEcEncNormalize(OdEcEnc *enc, uint64_t low, unsigned int rng,
                       int n_bypass) {
  int c;
  int d;
  int s;
  if (n_bypass > 0) {
    c = enc->cnt + n_bypass;
    d = 0;
  } else {
    c = enc->cnt;
    d = 16 - OdIlogNz(rng);
  }
  s = c + d;
  if (s >= 0) {
    uint32_t storage = enc->precarry_storage;
    uint32_t offs = enc->offs;
    if (offs + 2 > storage) {
      storage = 2 * storage + 2;
      enc->precarry_buf.resize(storage);
      enc->precarry_storage = storage;
    }
    c += 16;
    unsigned int m = (1u << c) - 1u;
    if (s >= 8) {
      enc->precarry_buf[offs++] = static_cast<uint16_t>(low >> c);
      low &= m;
      c -= 8;
      m >>= 8;
    }
    enc->precarry_buf[offs++] = static_cast<uint16_t>(low >> c);
    s = c + d - 24;
    low &= m;
    enc->offs = offs;
  }
  enc->low = low << d;
  enc->rng = static_cast<uint16_t>(rng << d);
  enc->cnt = static_cast<int16_t>(s);
}
bool OdEcEncDone(OdEcEnc *enc, std::vector<uint8_t> *bytes) {
  if (enc->error) {
    return false;
  }
  // Output the minimum number of bits that ensures the symbols encoded so far
  // will be decoded correctly regardless of the bits that follow.
  uint64_t l = enc->low;
  int c = enc->cnt;
  int s = 10;
  const uint64_t m = 0x3FFF;
  uint64_t e = ((l + m) & ~m) | (m + 1);
  s += c;
  uint32_t offs = enc->offs;
  if (s > 0) {
    const uint32_t needed = static_cast<uint32_t>((s + 7) >> 3);
    if (offs + needed > enc->precarry_storage) {
      enc->precarry_buf.resize(2 * enc->precarry_storage + needed);
      enc->precarry_storage = static_cast<uint32_t>(enc->precarry_buf.size());
    }
    unsigned int n = (1u << (c + 16)) - 1u;
    do {
      enc->precarry_buf[offs++] = static_cast<uint16_t>(e >> (c + 16));
      e &= n;
      s -= 8;
      c -= 8;
      n >>= 8;
    } while (s > 0);
  }
  // Make sure there is enough room for the entropy-coded bits.
  const uint32_t extra = static_cast<uint32_t>(std::max((s + 7) >> 3, 0));
  if (offs + extra > enc->storage) {
    enc->storage = offs + extra;
    enc->buf.resize(enc->storage);
  }
  const uint32_t nbytes = offs;
  const uint32_t storage = enc->storage;
  uint8_t carry = 0;
  while (offs > 0) {
    offs--;
    const unsigned int c2 = enc->precarry_buf[offs] + carry;
    enc->buf[storage - nbytes + offs] = static_cast<uint8_t>(c2);
    carry = static_cast<uint8_t>(c2 >> 8);
  }
  bytes->assign(enc->buf.end() - nbytes, enc->buf.end());
  return true;
}
int OdEcEncTell(const OdEcEnc *enc) {
  // The 10 counteracts the -9 offset in cnt and reserves one terminating bit.
  return (enc->cnt + 10) + static_cast<int>(enc->offs) * 8;
}
}  // namespace
uint8_t GetProb(unsigned int num, unsigned int den) {
  const int p =
      static_cast<int>((static_cast<uint64_t>(num) * 256 + (den >> 1)) / den);
  // (p > 255) ? 255 : (p < 1) ? 1 : p;
  const int clipped_prob = p | ((255 - p) >> 23) | (p == 0);
  return static_cast<uint8_t>(clipped_prob);
}
unsigned int OdEcProbScale(uint16_t p, unsigned int r, int n, int nsym) {
  const int rr = r >> 8;
  int pp = p >> kEcProbShift;
  pp <<= 4;
  pp += kAv2ProbIncTbl[nsym - 2][n % kProbIncTblWidth];
  return static_cast<unsigned int>(
      (static_cast<unsigned int>(rr * pp) >>
       (7 - kEcProbShift - kCdfShift + 1 + 6))
      << 3);
}
unsigned int GetAdjustedProb(uint16_t p, int n, int nsym) {
  int adj_prob = (p >> kEcProbShift) << kEcProbShift;
  const int inc = kAv2ProbIncTbl[nsym - 2][n % kProbIncTblWidth];
  adj_prob += inc << (kEcProbShift - 4);
  return static_cast<unsigned int>(adj_prob);
}
void UpdateCdf(CdfProb *cdf, int8_t val, int nsymbs) {
  const int time_interval = cdf[nsymbs] > 31 ? 2 : cdf[nsymbs] > 15 ? 1 : 0;
  const int rate = 2 + cdf[nsymbs + 1 + time_interval];
  int tmp = kCdfProbTop;  // AVM_ICDF(0)
  for (int i = 0; i < nsymbs - 1; ++i) {
    tmp = (i == val) ? 0 : tmp;
    if (tmp < cdf[i]) {
      cdf[i] = static_cast<CdfProb>(cdf[i] - ((cdf[i] - tmp) >> rate));
    } else {
      cdf[i] = static_cast<CdfProb>(cdf[i] + ((tmp - cdf[i]) >> rate));
    }
  }
  cdf[nsymbs] += (cdf[nsymbs] < 32);
}
struct EntropyWriter::Impl {
  OdEcEnc ec;
  bool allow_update_cdf = true;
  uint64_t frame_symbol_count = 0;
};
EntropyWriter::EntropyWriter() : impl_(new Impl()) {}
EntropyWriter::~EntropyWriter() = default;
void EntropyWriter::Start(uint32_t buffer_size) {
  OdEcEncInit(&impl_->ec, buffer_size);
  impl_->frame_symbol_count = 0;
}
void EntropyWriter::set_allow_update_cdf(bool allow) {
  impl_->allow_update_cdf = allow;
}
bool EntropyWriter::allow_update_cdf() const {
  return impl_->allow_update_cdf;
}
void EntropyWriter::WriteBit(int bit) {
  OdEcEnc *enc = &impl_->ec;
  // Mirrors od_ec_encode_literal_bypass(enc, bit, 1).
  const uint64_t l = (enc->low << 1) +
                      static_cast<uint64_t>(enc->rng) *
                          static_cast<uint64_t>(bit & 1);
  OdEcEncNormalize(enc, l, enc->rng, 1);
}

void EntropyWriter::WriteLiteral(int data, int bits) {
  impl_->frame_symbol_count += static_cast<uint64_t>(bits);
  while (bits > 0) {
    const int n = bits >= 8 ? 8 : bits;
    const int val = data >> (bits - n);
    impl_->ec.low = (impl_->ec.low << n) +
                     static_cast<uint64_t>(impl_->ec.rng) *
                         static_cast<uint64_t>(val);
    OdEcEncNormalize(&impl_->ec, impl_->ec.low, impl_->ec.rng, n);
    bits -= n;
    data &= ((1 << bits) - 1);
  }
}

void EntropyWriter::WriteProbBit(int bit, int probability) {
  const int p = (kMaxProb - (probability << 15) + probability) >> 8;
  OdEcEnc *enc = &impl_->ec;
  const unsigned int v = OdEcProbScale(static_cast<uint16_t>(p), enc->rng, 0, 2);
  if (bit) {
    enc->low += enc->rng - v;
  }
  const unsigned int r = bit ? v : enc->rng - v;
  OdEcEncNormalize(enc, enc->low, r, 0);
}

void EntropyWriter::WriteCdf(int symb, const CdfProb *cdf, int nsymbs) {
  OdEcEnc *enc = &impl_->ec;
  const unsigned int fl = symb > 0 ? cdf[symb - 1] : kCdfProbTop;
  const unsigned int fh = cdf[symb];
  const unsigned int r = enc->rng;
  if (fl < static_cast<unsigned int>(kCdfProbTop)) {
    const unsigned int u = OdEcProbScale(static_cast<uint16_t>(fl), r, symb - 1, nsymbs);
    const unsigned int v = OdEcProbScale(static_cast<uint16_t>(fh), r, symb, nsymbs);
    enc->low += r - u;
    OdEcEncNormalize(enc, enc->low, u - v, 0);
  } else {
    const unsigned int v = OdEcProbScale(static_cast<uint16_t>(fh), r, symb, nsymbs);
    OdEcEncNormalize(enc, enc->low, r - v, 0);
  }
}

void EntropyWriter::WriteSymbol(int symb, CdfProb *cdf, int nsymbs) {
  impl_->frame_symbol_count++;
  WriteCdf(symb, cdf, nsymbs);
  if (impl_->allow_update_cdf) {
    UpdateCdf(cdf, static_cast<int8_t>(symb), nsymbs);
  }
}

int EntropyWriter::Stop(std::vector<uint8_t> *bytes) {
  if (bytes == nullptr) {
    return -1;
  }
  std::vector<uint8_t> out;
  if (!OdEcEncDone(&impl_->ec, &out)) {
    return -1;
  }
  const int nb_bits = OdEcEncTell(&impl_->ec);
  *bytes = out;
  return nb_bits;
}

int EntropyWriter::Tell() const { return OdEcEncTell(&impl_->ec); }

uint64_t EntropyWriter::symbol_count() const {
  return impl_->frame_symbol_count;
}

}  // namespace av2vk
