# Complete still-picture AV2 payload assembly (`l8_bitstream` `AppendStillPictureBitstream`) (2026-12-28)

- **Status:** GREEN. `AppendStillPictureBitstream` combines the temporal delimiter OBU, sequence header OBU and `OBU_CLOSED_LOOP_KEY` frame OBU into one AV2 payload. Given the tile bit sequence from the committed AVM v1.0.0 artifacts, it reproduces both complete AVM IVF payloads byte-for-byte: 138 bytes for 64x64 QP40 and 102 bytes for 16x16 lossless.
- **Project implementation:** `src/l8_bitstream/include/av2vk/frame_header.h`, `src/l8_bitstream/frame_header.cpp`:
  - `bool AppendStillPictureBitstream(const SequenceHeader &seq, const KeyFrameHeader &hdr, const uint8_t *tile_data, size_t tile_bit_count, std::vector<uint8_t> *out, std::string *error = nullptr)`.
  - Builds into a temporary vector: `AppendStillPicturePrefix` (temporal delimiter OBU + sequence header OBU), then `AppendKeyFrameObu` (ULEB size + OBU type-4 header + frame-header bits + supplied tile bits). Appends to `out` only on success.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - Temporal delimiter OBU (type 2) and sequence-header OBU (type 1) as documented in `docs/avm_still_picture_prefix_2026-12-28.md`.
  - Frame header as documented in `docs/avm_frame_header_2026-12-28.md`; frame OBU framing as documented in `docs/avm_frame_obu_2026-12-28.md`.
  - Committed AVM artifacts: `tests/goldens/avm_ref_64x64_qp40.ivf` (182 bytes; IVF 44-byte prefix + 138-byte AV2 payload) and `tests/goldens/avm_ref_16x16_lossless.ivf` (146 bytes; 44 + 102).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **What is and is not project-encoded:** the test extracts the tile bit sequence from the committed AVM artifact after the measured frame-header length (81 bits QP40 / 21 bits lossless). The project assembles the prefix, frame header, ULEB size, OBU header and bit alignment itself. **Tile data entropy coding is still not implemented.**

## Test evidence (committed)

- Test: `tests/frame_obu_test.cpp`, CTest name `frame_obu` (extended from round 49).
- RED evidence before `AppendStillPictureBitstream` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_obu_test.cpp(138,17): error C2039: 'AppendStillPictureBitstream': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_obu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\frame_obu_test.cpp(138,17): error C3861: 'AppendStillPictureBitstream': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\frame_obu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=avm_ref_64x64_qp40 payload_bytes=121 header_bits=81 tile_bits=887 got_obu_bytes=123 expected_obu_bytes=123 mismatches=0 MATCH
payload_case=avm_ref_64x64_qp40 got_bytes=138 expected_bytes=138 mismatches=0 MATCH
case=avm_ref_16x16_lossless payload_bytes=85 header_bits=21 tile_bits=659 got_obu_bytes=87 expected_obu_bytes=87 mismatches=0 MATCH
payload_case=avm_ref_16x16_lossless got_bytes=102 expected_bytes=102 mismatches=0 MATCH
frame_obu_test PASS (2 AVM frame OBUs reassembled byte-for-byte)
```

- Full suite: `100% tests passed, 0 tests failed out of 148`, `Total Test time (real) = 23.60 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=169 unique_names=156`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,832.13 ms; report 463,018 bytes.

## Limits and next steps

- Tile data must be supplied by the caller; generating it (entropy coding of modes and coefficients) is the remaining core encoder gap.
- The complete IVF file wrapper (32-byte IVF header + 12-byte frame header) is implemented separately in `MakeIvfHeader`/`AppendIvfFrame`; a single `BuildIvfStillPicture` entry point is not yet exposed.
- Only the single-picture, single-tile key-frame configuration is supported by the header writers.
