# Frame OBU assembly (`l8_bitstream` `AppendKeyFrameObu`) (2026-12-28)

- **Status:** GREEN. `AppendKeyFrameObu` assembles a complete `OBU_CLOSED_LOOP_KEY` from the frame-header writer plus caller-supplied tile bits. Reassembling both committed AVM v1.0.0 artifacts from their extracted tile bit sequences reproduces the full AVM frame OBUs byte-for-byte (64x64 QP40: 123 bytes; 16x16 lossless: 87 bytes). Tile coding itself is still not implemented; the tile bits in this test come from the committed AVM artifacts.
- **Project implementation:** `src/l8_bitstream/include/av2vk/frame_header.h`, `src/l8_bitstream/frame_header.cpp`:
  - `bool AppendKeyFrameObu(const SequenceHeader &seq, const KeyFrameHeader &hdr, const uint8_t *tile_data, size_t tile_bit_count, std::vector<uint8_t> *out, std::string *error = nullptr)`.
  - Writes the frame header into a `BitWriter` via `WriteKeyFrameHeader` (including the leading `first_tile_group_in_frame` bit), appends `tile_bit_count` bits from `tile_data` MSB-first, zero-pads the payload to a byte boundary if needed, and wraps it with `AppendObu(4, 0, 0, payload, payload_bytes, out)` (type 4 = `OBU_CLOSED_LOOP_KEY`).
  - Returns false with `*error` set on null output, null tile data with non-zero bit count, or any error from `WriteKeyFrameHeader`.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/encoder/bitstream.c:5892` `av2_write_obu_header`, `:5915` `av2_write_uleb_obu_size` (OBU framing).
  - `av2/encoder/bitstream.c:6235` `write_tilegroup_header` and `:5194` `write_uncompressed_header` (frame header bits; see `docs/avm_frame_header_2026-12-28.md`).
  - `OBU_CLOSED_LOOP_KEY` type 4; the frame OBU starts with ULEB size = header bytes + payload bytes, then the OBU header byte (`0x10`), then the payload whose first 81 bits (QP40) or 21 bits (lossless) are the frame header and whose remaining bits are tile data.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **How the test obtains tile bits:** it parses the committed IVF artifact, finds the type-4 OBU, and splits its payload after the measured frame-header length (81 bits for QP40, 21 bits for lossless). These bits are then supplied to `AppendKeyFrameObu`. The comparison is against the complete raw AVM OBU including ULEB size and OBU header.

## Test evidence (committed)

- Test: `tests/frame_obu_test.cpp`, CTest name `frame_obu`.
- RED evidence before `AppendKeyFrameObu` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_obu_test.cpp(119,17): error C2039: 'AppendKeyFrameObu': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_obu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_obu_test.cpp(119,17): error C3861: 'AppendKeyFrameObu': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_obu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=avm_ref_64x64_qp40 payload_bytes=121 header_bits=81 tile_bits=887 got_obu_bytes=123 expected_obu_bytes=123 mismatches=0 MATCH
case=avm_ref_16x16_lossless payload_bytes=85 header_bits=21 tile_bits=659 got_obu_bytes=87 expected_obu_bytes=87 mismatches=0 MATCH
frame_obu_test PASS (2 AVM frame OBUs reassembled byte-for-byte)
```

- Full suite: `100% tests passed, 0 tests failed out of 139`, `Total Test time (real) = 22.67 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=159 unique_names=147`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,799.36 ms; report 462,772 bytes.

## Limits and next steps

- Tile encoding is not implemented: the test supplies AVM's tile bits, and the encoder still cannot generate them.
- Only the single-tile, single-picture key-frame OBU layout is supported by the header writer.
- Full IVF file assembly combining `AppendStillPicturePrefix` and `AppendKeyFrameObu` is not yet exposed as a single encoder API.
