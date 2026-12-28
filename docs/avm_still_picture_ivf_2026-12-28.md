# Complete IVF still-picture file assembly (`l8_bitstream` `BuildIvfStillPicture`) (2026-12-28)

- **Status:** GREEN. `BuildIvfStillPicture` produces a complete single-frame IVF file (32-byte IVF header + 12-byte IVF frame header + AV2 payload). Using the committed AVM v1.0.0 tile bits, it reproduces both committed AVM IVF artifacts byte-for-byte: 182 bytes for 64x64 QP40 and 146 bytes for 16x16 lossless.
- **Project implementation:** `src/l8_bitstream/include/av2vk/frame_header.h`, `src/l8_bitstream/frame_header.cpp`:
  - `bool BuildIvfStillPicture(const SequenceHeader &seq, const KeyFrameHeader &hdr, const uint8_t *tile_data, size_t tile_bit_count, uint16_t width, uint16_t height, uint32_t rate, uint32_t scale, uint64_t pts, std::vector<uint8_t> *out, std::string *error = nullptr)`.
  - Builds the AV2 payload with `AppendStillPictureBitstream`, creates the 32-byte IVF header with `MakeIvfHeader(width, height, rate, scale, 1)`, appends the 12-byte IVF frame header and payload with `AppendIvfFrame(payload, size, pts, &tmp)`, and appends to `out` on success. Returns false with an error on null output or payload failures.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `common/ivfenc.c:18` `ivf_write_file_header` (32 bytes), `:39` `ivf_write_frame_header` (12 bytes: frame size LE32, pts low LE32, pts high LE32).
  - `apps/avmenc.c:1840-1855` writes the IVF header and frame header around each encoder packet.
  - AV2 payload: `AppendStillPictureBitstream` (temporal delimiter + sequence header OBU + frame OBU; see `docs/avm_still_picture_bitstream_2026-12-28.md`), which itself uses `WriteSequenceHeader` and `WriteKeyFrameHeader`.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **What is and is not project-encoded:** the test extracts tile bits from the committed AVM frame OBUs; the project assembles the IVF header, IVF frame header, temporal delimiter, sequence header, frame header, ULEB size, OBU header and bit alignment. Tile entropy coding is still not implemented.

## Test evidence (committed)

- Test: `tests/still_picture_ivf_test.cpp`, CTest name `still_picture_ivf`.
- RED evidence before `BuildIvfStillPicture` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_ivf_test.cpp(115,17): error C2039: 'BuildIvfStillPicture': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_ivf_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_ivf_test.cpp(115,17): error C3861: 'BuildIvfStillPicture': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_ivf_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=avm_ref_64x64_qp40 got_ivf_bytes=182 expected_ivf_bytes=182 mismatches=0 MATCH
case=avm_ref_16x16_lossless got_ivf_bytes=146 expected_ivf_bytes=146 mismatches=0 MATCH
still_picture_ivf_test PASS (2 AVM IVF files reassembled byte-for-byte)
```

- Full suite: `100% tests passed, 0 tests failed out of 149`, `Total Test time (real) = 23.57 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=170 unique_names=157`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,750.62 ms; report 463,047 bytes.

## Limits and next steps

- Tile bits must be supplied by the caller; tile-group entropy coding remains the core missing encoder piece.
- Only a single-frame, single-picture, single-tile key frame is assembled by this API.
- The IVF header and frame wrapper match AVM for the tested 64x64/16x16 8-bit artifacts; other resolutions, frame rates, and PTS values are passed through the same fields.
