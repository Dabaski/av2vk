# Bitstream container on `l8_bitstream`: AV2 OBU framing and IVF writing (2026-12-27)

- **Status:** GREEN. The project now reproduces the exact IVF container and the exact OBU framing of the pinned AVM v1.0.0 reference output for the 64x64 QP40 smoke configuration.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/common/obu_util.c` `av2_read_obu_header_and_size`: the ULEB128 size field comes first and includes the OBU header + payload; header bits are extension flag (1 bit), type (5 bits), temporal layer (`TLAYER_BITS = 2`), optional layer byte.
  - `av2/encoder/bitstream.c:5892` `av2_write_obu_header`, `:5915` `av2_write_uleb_obu_size`, `:5899-5910` layer/extension constraints, `obu_memmove` size-field insertion.
  - `common/ivfenc.c:18` `ivf_write_file_header` (32 bytes: "DKIF", version 0, header size 32, fourcc "AV02", width LE16, height LE16, rate = `g_timebase.den` LE32 at offset 16, scale = `g_timebase.num` LE32 at offset 20, frame count LE32 at offset 24, unused 0), `:39` `ivf_write_frame_header` (12 bytes: frame size LE32, pts low LE32, pts high LE32).
  - `apps/avmenc.c:1840-1855` writes that IVF header/frame header around each `AVM_CODEC_CX_FRAME_PKT` payload.
- **Committed AVM artifact:** `tests/goldens/avm_ref_64x64_qp40.ivf` (182 bytes, SHA-256 `ec3afe0f862af1f565752aeff0a70ea42d384c4c795b3d911c8934ef490da0cb`), produced by the pinned `avmenc.exe` on 2026-12-27 with the exact command in `tests/goldens/README.md`. Its input `tests/goldens/avm_ref_64x64_qp40_input.yuv` is 6,144 bytes, SHA-256 `0614a5bc6199e6dadbaf8d18eb73a93b7d6d32f653cbf99185a80762518c8d4f`.
- **Project implementation (host code, `src/l8_bitstream/`):**
  - `bool av2vk::AppendObu(int obu_type, int obu_temporal, int obu_layer, const uint8_t *payload, size_t payload_size, std::vector<uint8_t> *out)`: writes the ULEB128 size of `header_bytes + payload_size`, then the OBU header (same bits as `WriteObuHeader`), then the payload.
  - `std::vector<uint8_t> av2vk::MakeIvfHeader(uint16_t width, uint16_t height, uint32_t rate, uint32_t scale, uint32_t frame_count)`: 32-byte IVF file header.
  - `void av2vk::AppendIvfFrame(const uint8_t *data, size_t size, uint64_t pts, std::vector<uint8_t> *out)`: 12-byte IVF frame header + payload.
  - Declared in `src/l8_bitstream/include/av2vk/bit_writer.h`, implemented in `src/l8_bitstream/bit_writer.cpp`.

## Test evidence (committed)

- Test: `tests/bitstream_container_test.cpp`, CTest name `bitstream_container`. It reads `tests/goldens/avm_ref_64x64_qp40.ivf`, verifies the IVF header, rebuilds the IVF file, then parses the 138-byte AV2 payload into OBUs and rebuilds it with `AppendObu`.
- RED evidence before the functions existed:

```
bitstream_container_test.cpp(64,46): error C2039: 'MakeIvfHeader': is not a member of 'av2vk'
```

- GREEN evidence (2026-12-27):

```
ivf_header width=64 height=64 rate=30 scale=1 frame_count=1
ivf_header_match PASS
ivf_frame frame_size=138 pts_lo=0 pts_hi=0
ivf_roundtrip PASS bytes=182
obu[0] offset=0 uleb_bytes=1 size=1 type=2 temporal=0 layer=31 payload=0
obu[1] offset=2 uleb_bytes=1 size=12 type=1 temporal=0 layer=0 payload=11
obu[2] offset=15 uleb_bytes=1 size=122 type=4 temporal=0 layer=0 payload=121
obu_roundtrip PASS bytes=138 obus=3
bitstream_container_test PASS (AVM IVF header, IVF frame, OBU framing)
```

The three OBUs match `dump_obu.exe` on the AVM file: `OBU_TEMPORAL_DELIMITER`, `OBU_SEQUENCE_HEADER`, `OBU_CLOSED_LOOP_KEY (new frame)`.

- Full suite: `100% tests passed, 0 tests failed out of 33`, `Total Test time (real) = 12.79 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- This slice implements framing only: it does not yet write the sequence header payload, frame header payload or tile group payload. Those syntax writers are the next major pieces.
- No IVF reader and no performance measurement yet.
