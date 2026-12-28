# Still-picture bitstream prefix assembly (`l8_bitstream` `AppendStillPicturePrefix`) (2026-12-28)

- **Status:** GREEN. `AppendTemporalDelimiterObu` and `AppendStillPicturePrefix` emit the temporal-delimiter OBU and the sequence-header OBU exactly matching the first 15 bytes of both committed AVM v1.0.0 IVF payloads (64x64 QP40 and 16x16 lossless).
- **Project implementation:**
  - `src/l8_bitstream/include/av2vk/bit_writer.h`, `src/l8_bitstream/bit_writer.cpp`:
    `bool AppendTemporalDelimiterObu(std::vector<uint8_t> *out)` appends the no-payload temporal delimiter OBU (type 2) via `AppendObu(2, 0, 0, nullptr, 0, out)`, producing bytes `01 08`.
  - `src/l8_bitstream/include/av2vk/sequence_header.h`, `src/l8_bitstream/sequence_header.cpp`:
    `bool AppendStillPicturePrefix(const SequenceHeader &seq, std::vector<uint8_t> *out, std::string *error = nullptr)` appends the temporal delimiter OBU followed by the sequence-header OBU (type 1) via the existing writers; it builds into a temporary buffer so no partial prefix is appended on failure.
- **AVM reference (pinned v1.0.0, commit `966a7d7c`):**
  - `av2/encoder/bitstream.c:5992` `av2_write_sequence_header_obu` (sequence-header payload).
  - `av2/encoder/bitstream.c:5892` `av2_write_obu_header` and `:5915` `av2_write_uleb_obu_size` (already ported as `WriteObuHeader`/`WriteUlebObuSize`/`AppendObu`).
  - Temporal delimiter: OBU type 2, ULEB size 1 (header only), OBU header `0x08`; both committed AVM payloads start with `01 08`.
  - Sequence header OBU: ULEB size `0x0c` (12), OBU header `0x04`, 11-byte payload.
  - For the committed lossless artifact, an instrumented AVM probe (`build/avm_probe`, pinned tree untouched) printed the `SequenceHeader` fields and compared them with the 64x64 QP40 run. The only differing project-relevant fields were: `num_bits_width` 6 -> 4, `num_bits_height` 6 -> 4, `max_frame_width` 64 -> 16, `max_frame_height` 64 -> 16, `enable_ist` 1 -> 0, `enable_inter_ist` 1 -> 0, `enable_ccso` 1 -> 0. Setting those fields in the project `SequenceHeader` reproduces the committed lossless sequence payload `82 0a 33 ff 1c 39 dd 84 6e 02 20` exactly.
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.

## Test evidence (committed)

- Test: `tests/still_picture_prefix_test.cpp`, CTest name `still_picture_prefix`.
- RED evidence before the functions existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_prefix_test.cpp(33,17): error C2039: 'AppendTemporalDelimiterObu': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_prefix_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_prefix_test.cpp(33,17): error C3861: 'AppendTemporalDelimiterObu': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_prefix_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_prefix_test.cpp(73,17): error C2039: 'AppendStillPicturePrefix': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_prefix_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\still_picture_prefix_test.cpp(73,17): error C3861: 'AppendStillPicturePrefix': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\still_picture_prefix_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
temporal_delimiter (2): 01 08
case=avm_ref_64x64_qp40 prefix_bytes=15 expected=15 mismatches=0 MATCH
  prefix (15): 01 08 0c 04 82 0a 55 ff f1 c3 9d de 46 e0 91
case=avm_ref_16x16_lossless prefix_bytes=15 expected=15 mismatches=0 MATCH
  prefix (15): 01 08 0c 04 82 0a 33 ff 1c 39 dd 84 6e 02 20
still_picture_prefix_test PASS (2 AVM IVF payloads, 15-byte prefix match)
```

- Full suite: `100% tests passed, 0 tests failed out of 135`, `Total Test time (real) = 22.18 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=156 unique_names=144`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,723.52 ms; report 462,675 bytes.

## Limits and next steps

- Only the OBU prefix through the sequence header is assembled. The frame OBU (its ULEB size, OBU header, 81-bit/21-bit frame header and tile payload) is not yet assembled into the output.
- The frame header writer (`WriteKeyFrameHeader`) exists separately and is verified against the same two AVM artifacts.
- Tile-group entropy coding remains the main missing bitstream component.
