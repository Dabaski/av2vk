// Entropy reader (l7_entropy) for the AV2 Vulkan encoder.
//
// Port of the AVM v1.0.0 range decoder:
//   third_party/avm/avm_dsp/entdec.c   (avm_od_ec_dec_init,
//                                         avm_od_ec_decode_bool_q15,
//                                         od_ec_decode_literal_bypass,
//                                         od_ec_decode_unary_bypass,
//                                         avm_od_ec_decode_cdf_q15_c,
//                                         avm_od_ec_dec_tell(_frac))
//   third_party/avm/avm_dsp/bitreader.h (avm_reader, avm_read_*, avm_read_symbol)
//   third_party/avm/avm_dsp/entdec.h   (od_ec_dec_refill, od_ec_dec_normalize,
//                                         od_ec_dec_bypass_normalize)
//   third_party/avm/avm_dsp/bitreader.c (avm_reader_init,
//                                         avm_reader_has_overflowed)
// AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
#include "av2vk/entropy_reader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>

namespace av2vk {
namespace {

constexpr int kOdEcWindowSize = 64;  // sizeof(uint64_t) * CHAR_BIT
constexpr int kOdEcMinBits = 8;
constexpr int kOdEcLotsOfBits = 0x4000;

struct OdEcDec {
  const uint8_t *buf = nullptr;
  const uint8_t *end = nullptr;
  const uint8_t *bptr = nullptr;
  int32_t tell_offs = 0;
  uint64_t dif = 0;
  uint16_t rng = 0x8000;
  int16_t cnt = -15;
};

int GetMsb32(unsigned int n) {
  int bits = 0;
  while (n != 0) {
    n >>= 1;
    ++bits;
  }
  return bits - 1;
}

int OdIlogNz(unsigned int x) { return 1 + GetMsb32(x); }

void OdEcDecRefill(OdEcDec *dec) {
  int s;
  uint64_t dif = dec->dif;
  int16_t cnt = dec->cnt;
  const uint8_t *bptr = dec->bptr;
  const uint8_t *end = dec->end;
  s = kOdEcWindowSize - 9 - (cnt + 15);
  for (; s >= 0 && bptr < end; s -= 8, bptr++) {
    dif ^= static_cast<uint64_t>(bptr[0]) << s;
    cnt += 8;
  }
  if (bptr >= end) {
    dec->tell_offs += kOdEcLotsOfBits - cnt;
    cnt = kOdEcLotsOfBits;
  }
  dec->dif = dif;
  dec->cnt = cnt;
  dec->bptr = bptr;
}

int OdEcDecNormalize(OdEcDec *dec, uint64_t dif, unsigned int rng, int ret) {
  const int d = 16 - OdIlogNz(rng);
  dec->cnt -= d;
  // Equivalent to shifting in 1's instead of 0's.
  dec->dif = ((dif + 1) << d) - 1;
  dec->rng = static_cast<uint16_t>(rng << d);
  if (dec->cnt < kOdEcMinBits) OdEcDecRefill(dec);
  return ret;
}

int OdEcDecBypassNormalize(OdEcDec *dec, uint64_t dif, int n_bypass, int ret) {
  dec->cnt -= n_bypass;
  dec->dif = ((dif + 1) << n_bypass) - 1;
  if (dec->cnt < kOdEcMinBits) OdEcDecRefill(dec);
  return ret;
}

void OdEcDecInit(OdEcDec *dec, const uint8_t *buf, uint32_t storage) {
  dec->buf = buf;
  dec->end = buf + storage;
  dec->bptr = buf;
  dec->dif = (static_cast<uint64_t>(1) << (kOdEcWindowSize - 1)) - 1;
  dec->rng = 0x8000;
  dec->cnt = -15;
  dec->tell_offs = dec->cnt + 1;
  OdEcDecRefill(dec);
}

int OdEcDecodeLiteralBypass(OdEcDec *dec, int n_bits) {
  uint64_t dif = dec->dif;
  const unsigned int r = dec->rng;
  uint64_t vw = static_cast<uint64_t>(r) << (kOdEcWindowSize - 16);
  int ret = 0;
  for (int bit = 0; bit < n_bits; bit++) {
    vw >>= 1;
    ret <<= 1;
    if (dif >= vw) {
      dif -= vw;
    } else {
      ret |= 1;
    }
  }
  return OdEcDecBypassNormalize(dec, dif, n_bits, ret);
}

int OdEcDecodeUnaryBypass(OdEcDec *dec, int max_bits) {
  if (dec->cnt < max_bits - 1) OdEcDecRefill(dec);
  uint64_t dif = dec->dif;
  const unsigned int r = dec->rng;
  uint64_t vw = static_cast<uint64_t>(r) << (kOdEcWindowSize - 16);
  int ret = 0;
  int bit;
  for (bit = 0; bit < max_bits; bit++) {
    vw >>= 1;
    if (dif >= vw) {
      dif -= vw;
      ret++;
    } else {
      bit++;
      break;
    }
  }
  return OdEcDecBypassNormalize(dec, dif, bit, ret);
}

}  // namespace

uint64_t OdEcTellFrac(uint32_t nbits_total, uint32_t rng) {
  // AVM avm_dsp/entcode.c avm_od_ec_tell_frac.
  uint64_t nbits = static_cast<uint64_t>(nbits_total) << 16;
  int64_t l = 0;
  for (int i = 16; i-- > 0;) {
    rng = rng * rng >> 15;
    const int b = static_cast<int>(rng >> 16);
    l = (l << 1) | b;
    rng >>= b;
  }
  return nbits - static_cast<uint64_t>(l);
}

struct EntropyReader::Impl {
  std::vector<uint8_t> data;
  size_t size = 0;
  OdEcDec dec;
  bool allow_update_cdf = true;
};

EntropyReader::EntropyReader() : impl_(new Impl()) {}

EntropyReader::~EntropyReader() = default;

void EntropyReader::Start(const uint8_t *data, size_t size) {
  if (size > 0 && data != nullptr) {
    impl_->data.assign(data, data + size);
  } else {
    impl_->data.assign(1, 0);
    size = 0;
  }
  impl_->size = size;
  OdEcDecInit(&impl_->dec, impl_->data.data(), static_cast<uint32_t>(size));
}

void EntropyReader::set_allow_update_cdf(bool allow) {
  impl_->allow_update_cdf = allow;
}

bool EntropyReader::allow_update_cdf() const {
  return impl_->allow_update_cdf;
}

int EntropyReader::DecodeBoolQ15(unsigned int f) {
  // AVM avm_dsp/entdec.c:90 avm_od_ec_decode_bool_q15.
  OdEcDec *dec = &impl_->dec;
  uint64_t dif = dec->dif;
  const unsigned int r = dec->rng;
  const unsigned int v = OdEcProbScale(static_cast<uint16_t>(f), r, 0, 2);
  const uint64_t vw = static_cast<uint64_t>(v) << (kOdEcWindowSize - 16);
  int ret = 1;
  unsigned int r_new = v;
  if (dif >= vw) {
    r_new = r - v;
    dif -= vw;
    ret = 0;
  }
  return OdEcDecNormalize(dec, dif, r_new, ret);
}

int EntropyReader::DecodeProbBit(int probability) {
  // AVM avm_dsp/bitreader.h avm_read_ probability conversion.
  const int p = (0x7FFFFF - (probability << 15) + probability) >> 8;
  return DecodeBoolQ15(static_cast<unsigned int>(p));
}

int EntropyReader::DecodeBit() { return DecodeLiteral(1); }

int EntropyReader::DecodeLiteral(int bits) {
  // AVM avm_dsp/bitreader.h avm_read_literal_: reads n_bits chunks of up to 8.
  int literal = 0;
  int n_bits = bits;
  while (n_bits > 0) {
    const int n = n_bits > 8 ? 8 : n_bits;
    literal = (literal << n) | OdEcDecodeLiteralBypass(&impl_->dec, n);
    n_bits -= n;
  }
  return literal;
}

int EntropyReader::DecodeUnary(int max_bits) {
  // AVM avm_dsp/bitreader.h avm_read_unary_.
  return OdEcDecodeUnaryBypass(&impl_->dec, max_bits);
}

int EntropyReader::DecodeCdf(const CdfProb *cdf, int nsymbs) {
  // AVM avm_dsp/entdec.c:192 avm_od_ec_decode_cdf_q15_c.
  OdEcDec *dec = &impl_->dec;
  uint64_t dif = dec->dif;
  const unsigned int r = dec->rng;
  const unsigned int c =
      static_cast<unsigned int>(dif >> (kOdEcWindowSize - 16));
  unsigned int v = r;
  int ret = -1;
  do {
    const unsigned int u = v;
    ret++;
    v = OdEcProbScale(cdf[ret], r, ret, nsymbs);
    (void)u;
  } while (c < v);
  const unsigned int u = OdEcProbScale(cdf[ret], r, ret, nsymbs);
  (void)u;
  // Recompute the upper bound u = scale(cdf[ret - 1]) (or r for ret == 0).
  const unsigned int upper =
      ret == 0 ? r : OdEcProbScale(cdf[ret - 1], r, ret - 1, nsymbs);
  const unsigned int r_new = upper - v;
  dif -= static_cast<uint64_t>(v) << (kOdEcWindowSize - 16);
  return OdEcDecNormalize(dec, dif, r_new, ret);
}

int EntropyReader::ReadSymbol(CdfProb *cdf, int nsymbs) {
  const int ret = DecodeCdf(cdf, nsymbs);
  if (impl_->allow_update_cdf) {
    UpdateCdf(cdf, static_cast<int8_t>(ret), nsymbs);
  }
  return ret;
}

int EntropyReader::Tell() const {
  // AVM avm_od_ec_dec_tell (avm_dsp/entdec.c:229).
  const OdEcDec &dec = impl_->dec;
  return static_cast<int>((dec.bptr - dec.buf) * 8 - dec.cnt + dec.tell_offs);
}

uint64_t EntropyReader::TellFrac() const {
  return OdEcTellFrac(static_cast<uint32_t>(Tell()), impl_->dec.rng);
}

bool EntropyReader::HasOverflowed() const {
  // AVM avm_reader_has_overflowed (avm_dsp/bitreader.c:37).
  const uint32_t tell_bits = static_cast<uint32_t>(Tell());
  const uint32_t tell_bytes = (tell_bits + 7) >> 3;
  return static_cast<size_t>(tell_bytes) > impl_->size;
}

}  // namespace av2vk
