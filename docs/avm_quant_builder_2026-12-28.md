# Quantizer parameter derivation (`l3_transforms`) (2026-12-28)

- **Status:** GREEN. All 8 AVM golden cases matched bit-exactly for the Y/U/V DC/AC quantizer parameters (`quant`, `quant_shift`, `zbin`, `round`, `dequant`) derived from a qindex.
- **Why:** this turns a rate-control/quantizer index into the exact parameter arrays consumed by `VulkanCompute::HighbdQuantizeB`. It is the first project source in the planned `l3_transforms` layer.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/quant_common.c`: `ac_qlookup_QTX[25]` (:26), `qlookup` (:132), `get_q` (:140), `av2_dc_quant_QTX` (:152), `av2_ac_quant_QTX` (:157).
  - `av2/encoder/av2_quantize.c:269` `invert_quant`, `:283` `get_qzbin_factor`, `:300` `av2_build_quantizer`.
  - Constants: `QUANT_TABLE_BITS = 3` (`avm_dsp/avm_dsp_common.h:55`), `MAXQ_8_BITS = 255`, `MAXQ_10_BITS = 255 + 2*24 = 303`, `MAXQ = 255 + 4*24 = 351` (`av2/common/quant_common.h:35-38`).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l3_transforms/include/av2vk/quant_tables.h`
  - `src/l3_transforms/quant_tables.cpp` (new static library `av2vk_transforms`, added from `src/CMakeLists.txt`).
  - `struct av2vk::PlaneQuantParams { std::array<int32_t,2> quant, quant_shift, zbin, round, dequant; }` (index 0 = DC, 1 = AC).
  - `struct av2vk::QuantizerConfig { bit_depth, y_dc_delta_q, u_dc_delta_q, u_ac_delta_q, v_dc_delta_q, v_ac_delta_q, base_y_dc_delta_q, base_uv_dc_delta_q, base_uv_ac_delta_q }`.
  - `int MaxQForBitDepth(int bit_depth)` -> 255 / 303 / 351, or -1.
  - `int32_t DcQuantQtx(int qindex, int delta, int base_dc_delta_q, int bit_depth)` and `int32_t AcQuantQtx(int qindex, int delta, int base_ac_delta_q, int bit_depth)`.
  - `bool BuildQuantizerParams(int qindex, const QuantizerConfig &cfg, PlaneQuantParams *y, PlaneQuantParams *u, PlaneQuantParams *v)`: returns false for null pointers, unsupported bit depth, or qindex outside `[0, MaxQForBitDepth(bit_depth)]`. Exact formulas:
    - `qrounding_factor = q == 0 ? 64 : 48`
    - `qzbin_factor = get_qzbin_factor(q, base_y_dc_delta_q, bit_depth)` (uses DC Y quantizer; thresholds 148/592/2368 shifted by `QUANT_TABLE_BITS` for 8/10/12-bit)
    - per plane and DC/AC: `quant_qtx` from the matching `av2_*_quant_QTX`; `invert_quant` -> `quant`, `quant_shift`; `zbin = (qzbin_factor * quant_qtx + 512) >> 10`; `round = (qrounding_factor * quant_qtx) >> 10`; `dequant = quant_qtx`.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_quant_builder_golden.cpp`.
- Includes AVM's `av2/encoder/av2_quantize.h`, allocates real `QUANTS`/`Dequants`, calls the real `av2_build_quantizer`, and extracts the fields for each test qindex.
- Output: `generated/avm_quant_builder_golden.h` (5,064 bytes, 8 cases), committed.
- Cases:
  - `q0_bd8_deltas0` (edge q=0)
  - `q40_bd8_deltas0`
  - `q100_bd8_deltas` (non-zero deltas/base deltas)
  - `q150_bd10_deltas0`
  - `q303_bd10_max` (max 10-bit qindex)
  - `q200_bd12_deltas` (non-zero deltas)
  - `q351_bd12_max` (max 12-bit qindex)
  - `q1_bd8_edge` (q=1)
- Commands and measured output:

```powershell
build\tools\golden_gen\Release\avm_quant_builder_golden.exe --write generated\avm_quant_builder_golden.h
# WROTE generated\avm_quant_builder_golden.h bytes=5064 cases=8

build\tools\golden_gen\Release\avm_quant_builder_golden.exe --verify generated\avm_quant_builder_golden.h
# RESULT PASS: generated\avm_quant_builder_golden.h matches AVM v1.0.0 quantizer builder output (5064 bytes, 8 cases)

build\tools\golden_gen\Release\avm_quant_builder_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 1075
```

## Test evidence (committed)

- Test: `tests/quant_builder_test.cpp`, CTest name `quant_builder`.
- RED evidence before `av2vk/quant_tables.h` existed:

```
quant_builder_test.cpp(3,10): error C1083: Cannot open include file: 'av2vk/quant_tables.h': No such file or directory
```

- GREEN evidence (2026-12-28), all 8 cases:

```
case=q0_bd8_deltas0 qindex=0 bd=8 y(dequant=64/64 quant=1/1 shift=8192/8192 zbin=4/4 round=4/4) expected=64/64 mismatches=0 OK
case=q40_bd8_deltas0 qindex=40 bd=8 y(dequant=124/124 quant=-31710/-31710 shift=8192/8192 zbin=10/10 round=5/5) expected=124/124 mismatches=0 OK
case=q100_bd8_deltas qindex=100 bd=8 y(dequant=688/704 quant=-16765/-17873 shift=1024/1024 zbin=56/58 round=32/33) expected=688/704 mismatches=0 OK
case=q150_bd10_deltas0 qindex=150 bd=10 y(dequant=3008/3008 quant=-20915/-20915 shift=256/256 zbin=247/247 round=141/141) expected=3008/3008 mismatches=0 OK
case=q303_bd10_max qindex=303 bd=10 y(dequant=245760/245760 quant=-30583/-30583 shift=4/4 zbin=19200/19200 round=11520/11520) expected=245760/245760 mismatches=0 OK
case=q200_bd12_deltas qindex=200 bd=12 y(dequant=13312/12544 quant=-25206/-22736 shift=64/64 zbin=1092/1029 round=624/588) expected=13312/12544 mismatches=0 OK
case=q351_bd12_max qindex=351 bd=12 y(dequant=983040/983040 quant=-30583/-30583 shift=1/1 zbin=76800/76800 round=46080/46080) expected=983040/983040 mismatches=0 OK
case=q1_bd8_edge qindex=1 bd=8 y(dequant=40/40 quant=-13107/-13107 shift=16384/16384 zbin=3/3 round=1/1) expected=40/40 mismatches=0 OK
quant_builder_test PASS (8 cases, bit-exact with AVM v1.0.0 av2_build_quantizer)
```

- Full suite: `100% tests passed, 0 tests failed out of 67`, `Total Test time (real) = 16.69 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- Only the per-qindex parameter sets are derived; AVM's `QUANTS` also stores `_fp` variants for the floating-point quantizer path, which are not needed by the current integer `HighbdQuantizeB` and are not ported.
- QM (`qm_ptr`/`iqm_ptr`) weighting is not part of this component.
- `l6_pipeline` still takes explicit quantizer arrays; wiring `BuildQuantizerParams` into the frame/pipeline API is a future slice.
