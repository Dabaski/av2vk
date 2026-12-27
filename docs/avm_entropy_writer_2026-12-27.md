# Entropy writer layer (`l7_entropy`): AVM `od_ec` / CDF writer parity (2026-12-27)

- **Status:** GREEN, first host-side codec component ported bit-exactly from pinned AVM v1.0.0.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/entenc.c`: `avm_od_ec_enc_init/reset/clear`, `od_ec_enc_normalize`, `od_ec_encode_q15`, `avm_od_ec_encode_bool_q15`, `od_ec_encode_literal_bypass`, `avm_od_ec_encode_cdf_q15`, `avm_od_ec_enc_done`, `avm_od_ec_enc_tell`.
  - `avm_dsp/entcode.c`: `av2_prob_inc_tbl[15][16]`, `avm_od_ec_tell_frac`.
  - `avm_dsp/prob.h`: `update_cdf`, `od_ec_prob_scale`, `get_prob`, `get_adjusted_prob`, CDF constants (`CDF_PROB_BITS=15`, `CDF_PROB_TOP=32768`, `CDF_SHIFT=0`, `EC_PROB_SHIFT=7`).
  - `avm_dsp/bitwriter.h` and `bitwriter.c`: `avm_writer`, `avm_start_encode`, `avm_stop_encode`, `avm_write`, `avm_write_bit`, `avm_write_literal`, `avm_write_cdf`, `avm_write_symbol`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l7_entropy/include/av2vk/entropy_writer.h`
  - `src/l7_entropy/entropy_writer.cpp`
  - Free functions: `av2vk::GetProb`, `av2vk::OdEcProbScale`, `av2vk::GetAdjustedProb`, `av2vk::UpdateCdf`.
  - Class `av2vk::EntropyWriter`: `Start(buffer_size=62025)`, `set_allow_update_cdf`, `WriteBit`, `WriteLiteral`, `WriteProbBit`, `WriteCdf`, `WriteSymbol`, `Stop`, `Tell`, `symbol_count`.
  - `kAv2ProbIncTbl` is copied from AVM `av2_prob_inc_tbl` (`-1` entries are represented as `0xFFFF` in the `uint16_t` table).
  - This is host code; the entropy coder is sequential, not a Vulkan compute kernel. It is the writer side only (no decoder, no checkpoint/rollback/patch-initial-bits/`od_ec_enc_bits` yet).

## Golden generator (committed)

- Source: `tools/golden_gen/avm_entropy_golden.cpp`.
- It includes the real pinned `avm_dsp/bitwriter.h` (include paths: `third_party/avm` and `build/avm_ref`), links `build/avm_ref/Release/avm.lib`, and runs the real AVM `avm_writer`/`avm_write_symbol`/`avm_write_literal`/`avm_write_bit`/`avm_write` functions.
- Output: `generated/avm_entropy_golden.h` (2,024 bytes, 4 cases), committed.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_entropy_golden.exe --write generated\avm_entropy_golden.h
# WROTE generated\avm_entropy_golden.h bytes=2024 cases=4

build\tools\golden_gen\Release\avm_entropy_golden.exe --verify generated\avm_entropy_golden.h
# RESULT PASS: generated\avm_entropy_golden.h matches AVM v1.0.0 entropy writer output (2024 bytes, 4 cases)

build\tools\golden_gen\Release\avm_entropy_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 1653
```

Golden cases (bytes and `nb_bits` are the AVM outputs; exact byte arrays are in the generated header):

| Case | What it exercises | Bytes | nb_bits |
|---|---|---:|---:|
| `uniform4_adaptive_100` | 100 symbols, 4-symbol CDF, `update_cdf` enabled; crosses all three time-interval/rate regimes | 26 | 207 |
| `uniform4_fixed_100` | same symbols and CDF with `allow_update_cdf=0` | 26 | 201 |
| `uniform8_adaptive_80` | 80 symbols, 8-symbol CDF, adaptive | 32 | 253 |
| `literal_and_prob` | 32 bypass bits, literals 0x1234/16, 0xA5/8, 0x7/3, 32 probability bits with probabilities 192/64 | 16 | 124 |

## Test evidence (committed)

- Test: `tests/entropy_writer_test.cpp`, CTest name `entropy_writer`.
- RED before `av2vk/entropy_writer.h` existed:

```
entropy_writer_test.cpp(5,10): error C1083: Cannot open include file: 'av2vk/entropy_writer.h': No such file or directory
```

- GREEN output (measured 2026-12-27):

```
GetProb checks: PASS
case=uniform4_adaptive_100 bytes=26/26 nb_bits=207/207 OK
case=uniform4_fixed_100 bytes=26/26 nb_bits=201/201 OK
case=uniform8_adaptive_80 bytes=32/32 nb_bits=253/253 OK
case=literal_and_prob bytes=16/16 nb_bits=124/124 OK
entropy_writer_test PASS (4 golden cases, bit-exact with AVM v1.0.0)
```

- CTest also runs `avm_entropy_golden_verify` and `avm_entropy_golden_selftest`; both pass.
- Full suite: `100% tests passed, 0 tests failed out of 17`, `Total Test time (real) = 11.51 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- This is one host-side writer component, not the full AV2 encode path. Syntax writers for sequence/frame headers, tile coding, the decoder-side entropy reader, and the remaining `od_ec` helpers (checkpoint, rollback, patch initial bits, `od_ec_enc_bits`, `od_ec_enc_tell_frac`) are future slices.
- No performance claim is made yet.
