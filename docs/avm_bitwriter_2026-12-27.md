# Bitstream layer (`l8_bitstream`): AVM bit writer, OBU header and ULEB helpers (2026-12-27)

- **Status:** GREEN, all AVM golden byte cases and count cases matched.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/bitwriter_buffer.c` / `bitwriter_buffer.h` (252 lines): `struct avm_write_bit_buffer`, `avm_wb_is_byte_aligned`, `avm_wb_bytes_written`, `avm_wb_write_bit`, `avm_wb_overwrite_bit`, `avm_wb_write_literal`, `avm_wb_write_unsigned_literal`, `avm_wb_overwrite_literal`, `avm_wb_write_inv_signed_literal`, `avm_wb_write_uvlc`, `avm_wb_write_svlc`, `avm_wb_write_primitive_quniform`, `avm_wb_write_primitive_ref_quniform`, `avm_wb_write_primitive_refsubexpfin`, `avm_wb_write_signed_primitive_refsubexpfin`, `avm_wb_count_primitive_refsubexpfin`, `avm_wb_write_uleb`, `avm_wb_write_rice_golomb`.
  - `avm_dsp/recenter.h`: `recenter_nonneg`, `recenter_finite_nonneg`.
  - `av2/encoder/bitstream.c:5892` `av2_write_obu_header`, `:5915` `av2_write_uleb_obu_size`, `:5939` `av2_add_trailing_bits`.
  - `av2/encoder/bitstream.h:49-55` declarations; `avm/avm_codec.h:560+` `OBU_TYPE`; `av2/common/enums.h:295` `TLAYER_BITS = 2`; `:306` `GLOBAL_XLAYER_ID = 31`.
  - `avm/avm_integer.c` ULEB128 size/encode behavior.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l8_bitstream/include/av2vk/bit_writer.h`
  - `src/l8_bitstream/bit_writer.cpp`
  - `av2vk::BitWriter`: owning `std::vector<uint8_t>` buffer, `Reset`, `is_byte_aligned`, `bytes_written`, `bit_offset`, `buffer`, `WriteBit`, `OverwriteBit`, `WriteLiteral`, `WriteUnsignedLiteral`, `OverwriteLiteral`, `WriteInvSignedLiteral`, `WriteUvlc`, `WriteSvlc`, `WritePrimitiveQuniform`, `WritePrimitiveRefQuniform`, `WritePrimitiveRefsubexpfin`, `WriteSignedPrimitiveRefsubexpfin`, `CountPrimitiveRefsubexpfin`, `WriteUleb`, `WriteRiceGolomb`, `AddTrailingBits`.
  - Free functions: `UlebSizeInBytes`, `WriteObuHeader`, `WriteUlebObuSize`.
  - This is host-side bitstream code, not a Vulkan compute kernel.

## Golden generator (committed)

- Source: `tools/golden_gen/avm_bitwriter_golden.cpp`.
- It includes the real pinned `avm_dsp/bitwriter_buffer.h` and `avm/avm_codec.h`, and links the pinned `build/avm_ref/Release/avm.lib`. The OBU helpers live in `bitstream.obj`, which references TFLite/absl/ruy/...; `tools/golden_gen/CMakeLists.txt` reuses the full Release link list from the reference build's `avmenc.vcxproj` (87 extra libraries) for this generator only.
- Output: `generated/avm_bitwriter_golden.h` (3,509 bytes), committed. It contains 6 byte cases and 29 `count_primitive_refsubexpfin` cases.
- Commands and measured output (2026-12-27):

```powershell
build\tools\golden_gen\Release\avm_bitwriter_golden.exe --write generated\avm_bitwriter_golden.h
# WROTE generated\avm_bitwriter_golden.h bytes=3509 cases=6 count_cases=29

build\tools\golden_gen\Release\avm_bitwriter_golden.exe --verify generated\avm_bitwriter_golden.h
# RESULT PASS: generated\avm_bitwriter_golden.h matches AVM v1.0.0 bit writer output (3509 bytes, 6 cases, 29 count cases)

build\tools\golden_gen\Release\avm_bitwriter_golden.exe --selftest
# SELFTEST PASS: pristine golden accepted; tampered byte detected at 2256
```

Golden byte cases:

| Case | Covers | Bytes | Bit offset |
|---|---|---:|---:|
| `bit_ops` | write/overwrite bit and literal, unsigned 32-bit literal, inverse signed literal, UVLC, SVLC, Q-uniform, reference Q-uniform, reference subexp, signed reference subexp, Rice-Golomb, unaligned tail | 99 | 791 |
| `uleb_values` | `WriteUleb` for 0, 1, 2, 127, 128, 255, 16383, 16384, 2097151, 2097152, 4294967295 | 25 | 200 |
| `trailing_aligned` | `AddTrailingBits` when byte-aligned (writes 0x80) | 2 | 16 |
| `trailing_unaligned` | `AddTrailingBits` when unaligned (writes one 1 bit) | 1 | 4 |
| `obu_headers` | `WriteObuHeader` for sequence header, temporal delimiter, multistream decoder operation, padding, metadata short; layer-extension cases included | 8 | 64 |
| `uleb_obu_sizes` | `WriteUlebObuSize` for header sizes 1-3 and payload sizes 0 through 0x0FFFFFFF | 14 | 112 |

## Test evidence (committed)

- Test: `tests/bit_writer_test.cpp`, CTest name `bit_writer`.
- RED evidence before `av2vk/bit_writer.h` existed:

```
bit_writer_test.cpp(4,10): error C1083: Cannot open include file: 'av2vk/bit_writer.h': No such file or directory
```

- An intermediate run found a real bug in my first `RecenterFiniteNonneg` (I had applied the inverse function's `n - 1 -` wrapper to the forward recenter): `bit_ops bytes=100/99 bit_offset=799/791 MISMATCH`. A side-by-side trace against the AVM writer isolated the first divergence at `refsub(32,3,17,0)`. After the fix:
- GREEN evidence (2026-12-27):

```
case=bit_ops bytes=99/99 bit_offset=791/791 OK
case=uleb_values bytes=25/25 bit_offset=200/200 OK
case=trailing_aligned bytes=2/2 bit_offset=16/16 OK
case=trailing_unaligned bytes=1/1 bit_offset=4/4 OK
case=obu_headers bytes=8/8 bit_offset=64/64 OK
case=uleb_obu_sizes bytes=14/14 bit_offset=112/112 OK
count cases: 29/29 matched; failures=0
bit_writer_test PASS (6 byte cases, 29 count cases, bit-exact with AVM v1.0.0)
```

- Full suite: `100% tests passed, 0 tests failed out of 26`, `Total Test time (real) = 12.65 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- This is the low-level bit writer plus OBU-header/ULEB helpers, not a complete AV2 bitstream packer. Sequence/frame header syntax writers, tile payload packing, IVF/OBU container writing, and the actual encoder are future slices.
- No performance measurement yet.
