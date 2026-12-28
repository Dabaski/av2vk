# AV2 single-picture key-frame header writer (`l8_bitstream` `WriteKeyFrameHeader`) (2026-12-28)

- **Status:** GREEN. The project now writes the complete frame header of the first tile group for two pinned AVM v1.0.0 configurations: the 81-bit 64x64 QP40 smoke header (`ee94023b060000ab000000`) and the 21-bit 16x16 lossless header (`ee8000`). Both match the committed AVM `OBU_CLOSED_LOOP_KEY` payload prefixes bit-for-bit. The tile payload that follows each header is not yet written.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/encoder/bitstream.c:6235` `write_tilegroup_header` (`first_tile_group_in_frame` is written before the uncompressed header)
  - `av2/encoder/bitstream.c:5194` `write_uncompressed_header`
  - `av2/encoder/bitstream.c:4296` `write_tile_info`, `:4223` `write_tile_info_max_tile`
  - `av2/encoder/bitstream.c:4345` `write_frame_size` (no bits for single-picture header when dimensions equal the sequence maximum)
  - `av2/encoder/bitstream.c:5123` `write_screen_content_params`, `:5146` `write_intrabc_params`
  - `av2/encoder/bitstream.c:3976` `encode_quantization`, `:3966` `write_delta_q`
  - `av2/encoder/bitstream.c:4172` `encode_segmentation`
  - `av2/encoder/bitstream.c:4033` `encode_qm_params`
  - `av2/encoder/bitstream.c:3723` `encode_loopfilter`
  - `av2/encoder/bitstream.c:3876` `encode_ccso`, `:3869` `write_ccso_offset_idx`
  - Constants: `av2/common/quant_common.h:33-34` `QINDEX_BITS=9`, `QINDEX_BITS_UNEXT=8`; `av2/common/ccso.h:25` `quant_sz[4][4]`, `:30` `edge_clf_to_edge_interval[2]`; `av2/common/enums.h:148` `CCSO_BAND_NUM=64`; `av2/encoder/bitstream.c:3882-3883` `ccso_offset[8] = {0,1,-1,3,-3,7,-7,-10}`, `ccso_scale[4] = {1,2,3,4`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.

## Measured AVM frame-header boundary

An instrumented copy of `av2/encoder/bitstream.c` was compiled and linked under `build/avm_probe/` against the existing `avm.lib` (the pinned `third_party/avm` tree was not modified). Running the probe with the exact reference command from `tests/goldens/README.md` reproduced the committed IVF byte-for-byte (182 bytes, SHA-256 `EC3AFE0F862AF1F565752AEFF0A70EA42D384C4C795B3D911C8934EF490DA0CB`). The probe's bit-offset markers for `write_uncompressed_header` were:

```
header_start                 bit=1
after_frame_size             bit=3
after_screen_content         bit=4
after_intrabc                bit=7
after_disable_cdf            bit=8
after_tile_info              bit=9
after_quantization           bit=17
after_segmentation           bit=18
after_qm                     bit=19
before_qmatrix_index         bit=20
after_delta_q                bit=20
before_filters               bit=20
after_loopfilter             bit=22
after_gdf                    bit=22
after_cdef                   bit=22
after_restoration            bit=22
after_ccso                   bit=78
after_tx_mode                bit=79
header_end                   bit=81
header_bits=81 header_bytes=11 data=ee94023b060000ab000000
```

Probe field values for this configuration: `allow_screen_content_tools=0`, `allow_intrabc=1`, `allow_global_intrabc=1`, `allow_local_intrabc=1`, `disable_cdf_update=0`, `tile(uniform=1 cols=1 rows=1 log2c=0 minc=0 maxc=0 log2r=0 minr=0 maxr=0)`, `base_qindex=40`, `y/u/v delta q = 0`, `using_qmatrix=0`, `seg=0`, `delta_q_present=0`, `apply_deblocking_filter={0,0,0,0}`, `enable_gdf=0`, `enable_cdef=0`, `enable_restoration=0`, `ccso_frame_flag=1`, `tx_mode=1` (TX_MODE_LARGEST), `reduced_tx_set_used=0`; `seq.enable_ccso=1`, `enable_tcq=0`, `enable_parity_hiding=0`, `y/uv delta-q flags=0`, `equal_ac_dc_q=1`. CCSO plane values: plane 0 `enable=1 bo_only=0 scale_idx=0 quant_idx=3 ext_filter_support=5 edge_clf=0 max_band_log2=2`, planes 1 and 2 `enable=0`. Plane-0 filter offsets have non-zero entries at LUT indices 1=-1, 8=-1, 22=1, 38=1, 54=1 (all other entries 0).

## Project implementation

- New files: `src/l8_bitstream/include/av2vk/frame_header.h`, `src/l8_bitstream/frame_header.cpp`; added to `av2vk_bitstream` in `src/l8_bitstream/CMakeLists.txt`.
- `struct av2vk::KeyFrameHeader`: fields for the frame-level header values. Its constructor sets the CCSO non-zero offsets matching the AVM smoke encode above. Defaults reproduce the 81-bit AVM header.
- `bool av2vk::WriteKeyFrameHeader(const SequenceHeader &seq, const KeyFrameHeader &hdr, BitWriter *writer, std::string *error = nullptr)` writes the first-tile-group bit followed by the uncompressed header in AVM order:
  1. `first_tile_group_in_frame` (1 bit), `cur_mfh_id` uvlc(0), `seq_header_id` uvlc(0)
  2. screen-content flag (and integer-MV flag when applicable), intrabc flags
  3. `disable_cdf_update`, single-tile uniform-spacing bit
  4. `base_qindex` (8 bits for 8-bit, 9 otherwise)
  5. segmentation disabled bit, `using_qmatrix` disabled bit, delta-q present bit
  6. loopfilter apply flags and optional delta-q fields
  7. CCSO fields and truncated-unary offset indices using the AVM tables
  8. `tx_mode` bit and `reduced_tx_set_used` (2 bits)
- Explicitly rejected with a false return and an error string in this first slice: non-single-picture sequence headers, non-first tile groups, frame delta-q (`delta_q_present=true`), sequence delta-q flags, GDF/CDEF/restoration, TCQ/parity hiding, film grain, frame max DRL signalling, and CCSO offsets not representable by the AVM offset table. Only one tile is supported (tile index fields beyond uniform spacing are not yet emitted).

## Test evidence (committed)

- Test: `tests/frame_header_test.cpp`, CTest name `frame_header`. It reads `tests/goldens/avm_ref_64x64_qp40.ivf`, extracts the OBU_CLOSED_LOOP_KEY payload, writes the project header, and compares the first 81 bits (and asserts the writer produced exactly 81 bits).
- RED evidence before `av2vk/frame_header.h` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_header_test.cpp(6,10): error C1083: Cannot open include file: 'av2vk/frame_header.h': No such file or directory [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_header_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=single_picture_keyframe_64x64_qp40 bit_offset=81 expected_bits=81 mismatches=0 MATCH
  header=ee94023b060000ab000000
case=single_picture_keyframe_16x16_lossless bit_offset=21 expected_bits=21 mismatches=0 MATCH
  header=ee8000
unsupported_case=non_single_picture error=only single-picture sequence headers are supported
frame_header_test PASS (2 cases, AVM frame-header prefixes match bit-for-bit)
```

- Full suite: `100% tests passed, 0 tests failed out of 119`, `Total Test time (real) = 21.92 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=149 unique_names=137`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,088.08 ms; report 462,474 bytes.

## Lossless single-picture key-frame header (21 bits)

The pinned `avmenc.exe` was run with the 16x16 input (`--qp=0 --lossless=1`, command in `tests/goldens/README.md`); the resulting 146-byte IVF is committed as `tests/goldens/avm_ref_16x16_lossless.ivf` (SHA-256 `ae9e9d20afd4eac5bd787869a34968d5f14e6d4a6b1d9857f37a0ee1242d80b0`, input `tests/goldens/avm_ref_16x16_lossless_input.yuv` SHA-256 `5e407cd54438d69dfb4dbe2e473c6628efdfe09d11297628d59e2412a1b05d7a`).

The instrumented probe reproduced this file byte-for-byte and measured:

```
header_start                 bit=1
after_frame_size             bit=3
after_screen_content         bit=4
after_intrabc                bit=7
after_disable_cdf            bit=8
after_tile_info              bit=9
after_quantization           bit=17
after_segmentation           bit=18
after_qm                     bit=19
before_qmatrix_index         bit=19
after_delta_q                bit=19
before_filters               bit=19
after_tx_mode                bit=19
header_end                   bit=21
header_bits=21 header_bytes=3 data=ee8000
```

Probe values: `base_qindex=0`, `coded_lossless=1`, `all_lossless=1`, `tx_mode=0` (`ONLY_4X4`), `enable_ccso=0`, `seg=0`, `qm=0`, and all loopfilter/GDF/CDEF/restoration fields zero. `KeyFrameHeader` now has `bool coded_lossless = false;`; when true it skips loopfilter/GDF/CDEF/CCSO and the tx_mode bit (as AVM does), requires `tx_mode == 0`, and still writes `reduced_tx_set_used` (2 bits). The 64x64 QP40 defaults are unchanged (`coded_lossless=false`, 81 bits).

## Limits and next steps

- Only the frame header of the first tile group is written; no tile-group payload, entropy-coded block modes, coefficients, or OBU assembly for the frame yet.
- The writer validates and supports the single-picture key-frame configuration with one tile. Other frame types, non-single-picture headers, multiple tiles, segmentation, QM, delta-q, GDF/CDEF/restoration, TCQ/parity hiding and film grain are explicitly rejected.
- The 81-bit expected length is a measured AVM property (probe log above); the committed AVM IVF provides the expected bits directly in the test.
