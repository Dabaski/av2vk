# Entropy reader (`l7_entropy`): AVM `od_ec_dec` / `avm_reader` parity (2026-12-28)

- **Status:** GREEN, all 5 AVM golden cases matched exactly: decoded values, final `Tell()`, `TellFrac()` and overflow status.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/entdec.c`: `avm_od_ec_dec_init` (:75), `avm_od_ec_decode_bool_q15` (:90), `od_ec_decode_literal_bypass` (:124), `od_ec_decode_unary_bypass` (:155), `avm_od_ec_decode_cdf_q15_c` (:192), `avm_od_ec_dec_tell` (:229), `avm_od_ec_dec_tell_frac` (:243).
  - `avm_dsp/entdec.h`: `od_ec_dec` struct, `od_ec_dec_refill`, `od_ec_dec_normalize`, `od_ec_dec_bypass_normalize`.
  - `avm_dsp/bitreader.h` / `bitreader.c`: `avm_reader`, `avm_reader_init`, `avm_reader_tell(_frac)`, `avm_reader_has_overflowed`, `avm_read_`, `avm_read_bit`, `avm_read_literal_`, `avm_read_unary_`, `avm_read_cdf_`, `avm_read_symbol_`.
  - The range-decoder math uses `av2vk::OdEcProbScale` and the same probability table as the writer; `OdEcTellFrac` mirrors `avm_dsp/entcode.c` `avm_od_ec_tell_frac`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - New header `src/l7_entropy/include/av2vk/entropy_reader.h`, implementation `src/l7_entropy/entropy_reader.cpp`; added to the `av2vk_entropy` static library.
  - `uint64_t av2vk::OdEcTellFrac(uint32_t nbits_total, uint32_t rng)`.
  - `class av2vk::EntropyReader`: `Start(const uint8_t *data, size_t size)`, `set_allow_update_cdf`, `allow_update_cdf`, `DecodeBoolQ15`, `DecodeProbBit`, `DecodeBit`, `DecodeLiteral`, `DecodeUnary`, `DecodeCdf`, `ReadSymbol`, `Tell`, `TellFrac`, `HasOverflowed`.
  - `Start` copies the input into an owned `std::vector<uint8_t>` and initializes the decoder with `dif = (1 << 63) - 1`, `rng = 0x8000`, `cnt = -15`, `tell_offs = cnt + 1`.
  - `ReadSymbol` applies `UpdateCdf` when `allow_update_cdf` is true, exactly like `avm_read_symbol_`.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_entropy_reader_golden.cpp`.
- It encodes each script with the real pinned AVM `avm_writer` / `od_ec_enc`, decodes the bytes with the real pinned AVM `avm_reader` / `od_ec_dec`, and records the encoded bytes plus AVM's decoded values, `Tell()`, `TellFrac()` and overflow flag.
- Output: `generated/avm_entropy_reader_golden.h` (4,352 bytes, 5 cases), committed.
- Cases:
  - `uniform4_adaptive_100`: 26 bytes, 100 decoded symbols, `tell_bits=207`, `tell_frac=13548392`, overflow 0.
  - `uniform4_fixed_100`: 26 bytes, 100 decoded symbols, `tell_bits=201`, `tell_frac=13172369`, overflow 0.
  - `uniform8_adaptive_80`: 32 bytes, 80 decoded symbols, `tell_bits=253`, `tell_frac=16535047`, overflow 0.
  - `literal_and_prob`: 16 bytes, 32 bypass bits + literals 0x1234/16, 0xA5/8, 0x7/3 + 32 probability bits, `tell_bits=124`, `tell_frac=8126464`, overflow 0.
  - `bool_q15_20`: 6 bytes, 20 raw `avm_od_ec_encode_bool_q15` / `avm_od_ec_decode_bool_q15` values, `tell_bits=43`, `tell_frac=2778795`, overflow 0.
- Commands and measured output (2026-12-28):

```powershell
build\tools\golden_gen\Release\avm_entropy_reader_golden.exe --write generated\avm_entropy_reader_golden.h
# WROTE generated\avm_entropy_reader_golden.h bytes=4352 cases=5

build\tools\golden_gen\Release\avm_entropy_reader_golden.exe --verify generated\avm_entropy_reader_golden.h
# RESULT PASS: generated\avm_entropy_reader_golden.h matches AVM v1.0.0 entropy reader output (4352 bytes, 5 cases)

build\tools\golden_gen\Release\avm_entropy_reader_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 3645
```

## Test evidence (committed)

- Test: `tests/entropy_reader_test.cpp`, CTest name `entropy_reader`.
- RED evidence (new reader files temporarily removed and CMake restored to HEAD, then restored again):

```
entropy_reader_test.cpp(4,10): error C1083: Cannot open include file: 'av2vk/entropy_reader.h': No such file or directory
```

- GREEN evidence (2026-12-28):

```
case=uniform4_adaptive_100 bytes=26 decoded=100/100 mismatches=0 tell=207/207 tell_frac=13548392/13548392 overflow=0/0 OK
case=uniform4_fixed_100 bytes=26 decoded=100/100 mismatches=0 tell=201/201 tell_frac=13172369/13172369 overflow=0/0 OK
case=uniform8_adaptive_80 bytes=32 decoded=80/80 mismatches=0 tell=253/253 tell_frac=16535047/16535047 overflow=0/0 OK
case=literal_and_prob bytes=16 decoded=67/67 mismatches=0 tell=124/124 tell_frac=8126464/8126464 overflow=0/0 OK
case=bool_q15_20 bytes=6 decoded=20/20 mismatches=0 tell=43/43 tell_frac=2778795/2778795 overflow=0/0 OK
entropy_reader_test PASS (5 golden cases, bit-exact with AVM v1.0.0)
```

- Full suite: `100% tests passed, 0 tests failed out of 63`, `Total Test time (real) = 21.65 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- The reader covers the same operations as the writer (CDF symbols with adaptive update, literal bypass, probability bits, raw bool_q15, unary bypass). It does not yet integrate with AV2 tile syntax because the syntax layer is not built.
- No performance measurement yet.
