# Tile payload byte alignment in frame OBU assembly (2026-12-28)

- **Status:** GREEN correction/extension of round 49's `AppendKeyFrameObu`. The frame header is now zero-padded to the next byte boundary before the caller-supplied tile bits are appended. This matches AVM's tile-group layout and keeps both committed AVM OBUs and IVF files byte-identical.
- **Why:** AVM's `write_tilegroup_header` (`av2/encoder/bitstream.c:6235`) returns `avm_wb_bytes_written(&wb)`, i.e.
`ceil(header_bits / 8)`, and `write_tilegroup_payload` (`:6095`) starts the range-coded tile data at `dst + curr_tg_header_size`.
The frame header is not generally byte-aligned (`first_tile_group_in_frame` + uncompressed header = 81 bits for 64x64 QP40, 21 bits for 16x16 lossless), so the remaining bits in the header byte are zero padding.
- **Project change:** `src/l8_bitstream/include/av2vk/frame_header.h` and `src/l8_bitstream/frame_header.cpp`:
  - `AppendKeyFrameObu` now executes `while (!writer.is_byte_aligned()) writer.WriteBit(0);` after `WriteKeyFrameHeader` and before appending `tile_bit_count` tile bits.
- The parameter semantics are unchanged (tile bits MSB-first, `tile_data` at least `ceil(tile_bit_count/8)` bytes); callers now pass tile bytes starting at the byte boundary.
Measured boundaries: QP40 frame header 81 bits -> aligned header 88 bits (11 bytes) -> 880 tile bits (110 bytes); lossless frame header 21 bits -> aligned 24 bits (3 bytes) -> 656 tile bits (82 bytes).
- **AVM reference:** `av2/encoder/bitstream.c:6235` `write_tilegroup_header`, `:6095` `write_tilegroup_payload`; frame header bits as in `docs/avm_frame_header_2026-12-28.md`; OBU framing as in `docs/avm_frame_obu_2026-12-28.md`.
AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Tests updated:** `tests/frame_obu_test.cpp` and `tests/still_picture_ivf_test.cpp` now extract tile bits from the byte-aligned offset `ceil(header_bits/8)*8` of the committed AVM payloads.
The tests still compare complete OBUs and complete IVF files against the committed AVM artifacts.

## Test evidence

- RED evidence (tests updated to the byte-aligned boundary, before the implementation change):
```
case=avm_ref_64x64_qp40 payload_bytes=121 header_bits=81 aligned_header_bits=88 tile_bits=880 got_obu_bytes=123 expected_obu_bytes=123 mismatches=111 MISMATCH
payload_case=avm_ref_64x64_qp40 got_bytes=138 expected_bytes=138 mismatches=111 MISMATCH
case=avm_ref_16x16_lossless payload_bytes=85 header_bits=21 aligned_header_bits=24 tile_bits=656 got_obu_bytes=87 expected_obu_bytes=87 mismatches=83 MISMATCH
payload_case=avm_ref_16x16_lossless got_bytes=102 expected_bytes=102 mismatches=83 MISMATCH
FAIL: frame_obu_test
case=avm_ref_64x64_qp40 got_ivf_bytes=182 expected_ivf_bytes=182 mismatches=111 MISMATCH
case=avm_ref_16x16_lossless got_ivf_bytes=146 expected_ivf_bytes=146 mismatches=83 MISMATCH
FAIL: still_picture_ivf_test
```
- GREEN evidence (2026-12-28):
```
case=avm_ref_64x64_qp40 payload_bytes=121 header_bits=81 aligned_header_bits=88 tile_bits=880 got_obu_bytes=123 expected_obu_bytes=123 mismatches=0 MATCH
payload_case=avm_ref_64x64_qp40 got_bytes=138 expected_bytes=138 mismatches=0 MATCH
case=avm_ref_16x16_lossless payload_bytes=85 header_bits=21 aligned_header_bits=24 tile_bits=656 got_obu_bytes=87 expected_obu_bytes=87 mismatches=0 MATCH
payload_case=avm_ref_16x16_lossless got_bytes=102 expected_bytes=102 mismatches=0 MATCH
frame_obu_test PASS (2 AVM frame OBUs reassembled byte-for-byte)
case=avm_ref_64x64_qp40 got_ivf_bytes=182 expected_ivf_bytes=182 mismatches=0 MATCH
case=avm_ref_16x16_lossless got_ivf_bytes=146 expected_ivf_bytes=146 mismatches=0 MATCH
still_picture_ivf_test PASS (2 AVM IVF files reassembled byte-for-byte)
```
- Full suite: `100% tests passed, 0 tests failed out of 162`, `Total Test time (real) = 25.35 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=177 unique_names=164`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,941.99 ms; report 463,229 bytes.

## Limits

- Tile bits are still supplied by the caller from the committed AVM artifacts; tile entropy coding remains unimplemented.
This change only makes the frame-header/tile-data byte boundary match AVM so a future tile encoder can append range-coder output directly.
