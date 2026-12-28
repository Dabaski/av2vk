# Project-emitted AV2 bitstreams: flat-square gray lossless IVF (`l8_bitstream` `EncodeFlatGrayLosslessIvf`) (2026-12-28)

- **Status:** GREEN. Project code emits complete, valid AV2 IVF bitstreams (no AVM code linked or invoked by the production function) for flat gray-128 lossless frames of square size 16x16, 32x32 and 64x64 (8-bit 4:2:0). Each output matches the pinned AVM v1.0.0 reference artifact byte-for-byte, and the pinned AVM decoder decodes each one back to the exact input YUV.
- **Scope limit (explicit):** this is a bootstrap tile path, not a general tile encoder. It handles only constant-128 8-bit 4:2:0 square frames of width/height 16, 32 or 64; any other size or sample value is rejected because general partition trees, residual coefficient coding and the full CDF context set are not yet implemented. The production tile writer performs host syntax and range coding; zero residual requires no Vulkan dispatch.

## Project implementation

- New files:
  - `src/l8_bitstream/include/av2vk/tile_writer.h`
  - `src/l8_bitstream/tile_writer.cpp`
  - Added `tile_writer.cpp` to `av2vk_bitstream` in `src/l8_bitstream/CMakeLists.txt`; the library links `av2vk_entropy`.
- API:
  - `bool av2vk::EncodeFlatGrayLosslessIvf(const std::vector<uint16_t> &y, const std::vector<uint16_t> &u, const std::vector<uint16_t> &v, int width, int height, std::vector<uint8_t> *out, std::string *error = nullptr)`
  - `bool av2vk::EncodeFlatGray16x16LosslessIvf(...)` remains as a wrapper for `width=height=16`.
  - Validates `width == height` in `{16,32,64}`, plane sizes `width*height` and `(width/2)*(height/2)`, and every sample equals 128; otherwise returns false with an explicit error.
- How the bitstream is built:
  1. `EntropyWriter` (`src/l7_entropy`, project port of AVM `od_ec_enc`/`update_cdf`) is started with buffer size 62025 and `allow_update_cdf = true`.
  2. The project writes the mode symbols and one `txb_skip=1` (`eob==0`) per 4x4 transform block using AVM default CDF entries:
    - Common mode symbols: `do_split_y=0`, `dpcm_y=0`, `y_mode_set_index=0`, `y_mode_idx=0` (DC_PRED); `dpcm_uv=0`, `uv_mode_idx=0`.
    - 16x16: 8 mode symbols (includes `fsc=0` and `do_split_c=0`) + 16 Y + 4 U `txb_skip` + 4 V `v_txb_skip` = 32 symbols. Tile payload `11 40` (2 bytes). IVF 66 bytes.
    - 32x32: 8 mode symbols + 64 Y + 16 U + 16 V = 104 symbols. Tile payload `1a f4` (2 bytes). IVF 66 bytes.
    - 64x64: 6 mode symbols (`fsc` and separate `do_split_c` are not signaled) + 256 Y + 64 U + 64 V = 390 symbols. Tile payload `1f 97 88` (3 bytes). IVF 67 bytes.
  3. `EntropyWriter::Stop` produces the range-coded tile payload. `BuildIvfStillPicture` writes the IVF header, IVF frame header, temporal delimiter OBU, sequence header OBU (bit depth 8, num_bits_width/height 4/5/6 for 16/32/64, max_frame_width/height 16/32/64, enable_ist/inter_ist/ccso false), and `OBU_CLOSED_LOOP_KEY` with the 19-bit frame header (`e20000` prefix before tile alignment) and the tile payload.
- CDF initial states are the exact `CDF_SIZE(n)` entries of the AVM default tables:
  - `default_y_mode_set_cdf`: `AVM_CDF4(28863,31022,31724)`, `AVM_PARA4(1,1,1)` -> `{3905,1746,1044,0}`
  - `default_y_mode_idx_cdf[0]`: `AVM_CDF8(15175,20075,21728,24098,26405,27655,28860)`, `AVM_PARA8(0,-1,0)` -> `{17593,12693,11040,8670,6363,5113,3908,0}`
  - `default_uv_mode_cdf[0]`: `AVM_CDF8(9363,20957,22865,24753,26411,27983,30428)`, `AVM_PARA8(-1,-1,-1)` -> `{23405,11811,9903,8015,6357,4785,2340,0}`
  - `default_dpcm_cdf` / `default_dpcm_uv_cdf`: `AVM_CDF2(16384)`, `AVM_PARA2(0,0,0)` -> `{16384,0}`
  - `default_do_split_cdf[0][4]` (16 luma): `AVM_CDF2(24961)`, `AVM_PARA2(0,0,0)` -> `{7807,0}`
  - `default_do_split_cdf[1][4]` (16 chroma): `AVM_CDF2(25554)`, `AVM_PARA2(0,0,0)` -> `{7214,0}`
  - `default_do_split_cdf[0][8]` (32 luma): `AVM_CDF2(21934)`, `AVM_PARA2(0,0,0)` -> `{10834,0}`
  - `default_do_split_cdf[1][8]` (32 chroma): `AVM_CDF2(22504)`, `AVM_PARA2(0,0,-1)` -> `{10264,0}`
  - `default_do_split_cdf[0][12]` (64 luma): `AVM_CDF2(20492)`, `AVM_PARA2(0,1,-1)` -> `{12276,0}`
  - `default_fsc_mode_cdf[0][4]` (16): `AVM_CDF2(32582)`, `AVM_PARA2(1,1,1)` -> `{186,0}`
  - `default_fsc_mode_cdf[0][5]` (32): `AVM_CDF2(32691)`, `AVM_PARA2(1,1,1)` -> `{77,0}`
  - `av2_default_txb_skip_cdfs[0][0][TX_4X4][1]`: `AVM_CDF2(1099)`, `AVM_PARA2(1,1,1)` -> `{31669,0}`
  - `av2_default_txb_skip_cdfs[0][0][TX_4X4][6]`: `AVM_CDF2(8898)`, `AVM_PARA2(0,0,-1)` -> `{23870,0}`
  - `av2_default_v_txb_skip_cdfs[0][3]`: `AVM_CDF2(180)`, `AVM_PARA2(-2,0,0)` -> `{32588,0}`
  - Source locations are recorded in the header and implementation comments (`av2/encoder/bitstream.c`, `av2/encoder/encodetxb.c:695`, `av2/common/entropy_inits_modes.h`, `av2/common/entropy_inits_coeffs.h`).
- **AVM reference:** production code implements the syntax; no AVM code is linked or invoked by the tile writer. Syntax functions mirrored: `av2/encoder/bitstream.c` `write_tilegroup_header` (`:6235`), `write_uncompressed_header` (`:5194`), `write_modes` (`:3144`), `write_modes_b` (`:2559`), `write_mb_modes_kf` (`:2239`), `write_intra_prediction_modes` (`:1541`), `write_intra_luma_mode` (`:1487`), `write_intra_uv_mode` (`:1519`), `write_dpcm_index` (`:1253`), `write_dpcm_uv_index` (`:1264`), `write_fsc_mode` (`:1275`), `write_partition` (`:2749`); and `av2/encoder/encodetxb.c:695` `av2_write_sig_txtype`. AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.

## Committed pinned AVM artifacts (`tests/goldens/`)

| File | Bytes | SHA-256 |
|---|---:|---|
| `avm_ref_16x16_gray128_lossless_input.yuv` | 384 | `f83545d43c6939ec393b6b8310959b6174fd764b08a12fc22d908408a7e6a43e` |
| `avm_ref_16x16_gray128_lossless.ivf` | 66 | `a4469fa8bf423d278f569a797556fc80729bb6ff7d13347456545a337f17b690` |
| `avm_ref_32x32_gray128_lossless_input.yuv` | 1536 | `9b597b9297048e5384369c82edb61b3bb5d3b847d2286c45b8a55afe4f813c0a` |
| `avm_ref_32x32_gray128_lossless.ivf` | 66 | `c0fea9f1ae22073faace3c34fbfbd4e40566cf7caa0960bd5bb374ca5e9fd130` |
| `avm_ref_64x64_gray128_lossless_input.yuv` | 6144 | `cb11e05cb5da949c0e0f5b5a7cb310df35a96a22c45d1ada70d950859fe697d1` |
| `avm_ref_64x64_gray128_lossless.ivf` | 67 | `0a7e03a2acbe24a2e1ed3aa09ce059733280df371a30985f513f5ceb945d1dbb` |

Reference commands (pinned `avmenc.exe`; inputs are all-128 I420 planes of the given size):
```
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=16 --height=16 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\gray16_l0.ivf build\avm_probe\gray16.yuv
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=32 --height=32 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\gray32_lossless.ivf build\avm_probe\gray32.yuv
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=64 --height=64 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\gray64_lossless.ivf build\avm_probe\gray64.yuv
```

## Test evidence (committed)

- Test: `tests/tile_writer_test.cpp`, CTest name `tile_writer`.
- RED evidence (test updated to the generic multi-size API, built against the previous 16x16-only header):
```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\tile_writer_test.cpp(43,17): error C2039: 'EncodeFlatGrayLosslessIvf': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\tile_writer_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\tile_writer_test.cpp(43,17): error C3861: 'EncodeFlatGrayLosslessIvf': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\tile_writer_test.vcxproj]
```
- GREEN evidence (2026-12-28):
```
case=flat_gray_16x16_lossless got_bytes=66 expected_bytes=66 mismatches=0 MATCH
case=flat_gray_32x32_lossless got_bytes=66 expected_bytes=66 mismatches=0 MATCH
case=flat_gray_64x64_lossless got_bytes=67 expected_bytes=67 mismatches=0 MATCH
reject_case=nonflat_u error=only constant 128 U plane is supported
tile_writer_test PASS (flat gray 16x16/32x32/64x64 lossless IVF matches pinned AVM byte-for-byte)
```
- CLI decode gate (`tests/cli_flat_gray_test.cpp`, CTest `cli_flat_gray`) runs the built `av2vk_enc` for all three sizes and runs pinned `avmdec` on each generated IVF:
```
av2vk_enc: encoded 16x16 I420 flat gray lossless, input=384 bytes, output=66 bytes
av2vk_enc: encoded 32x32 I420 flat gray lossless, input=1536 bytes, output=66 bytes
av2vk_enc: encoded 64x64 I420 flat gray lossless, input=6144 bytes, output=67 bytes
case=cli_flat_gray_16x16 encoder_exit=0 got_bytes=66 expected_bytes=66 mismatches=0 MATCH
decode_case=cli_flat_gray_16x16 decoder_exit=0 decoded_bytes=384 input_match=1 MATCH
case=cli_flat_gray_32x32 encoder_exit=0 got_bytes=66 expected_bytes=66 mismatches=0 MATCH
decode_case=cli_flat_gray_32x32 decoder_exit=0 decoded_bytes=1536 input_match=1 MATCH
case=cli_flat_gray_64x64 encoder_exit=0 got_bytes=67 expected_bytes=67 mismatches=0 MATCH
decode_case=cli_flat_gray_64x64 decoder_exit=0 decoded_bytes=6144 input_match=1 MATCH
reject_case=nonflat encoder_exit=1 OK
cli_flat_gray_test PASS (CLI emits byte-exact AVM IVF; pinned avmdec decodes to input)
```
- Full suite: `100% tests passed, 0 tests failed out of 164`, `Total Test time (real) = 25.33 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=24 functions=181 unique_names=167`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,872.00 ms; report 463,332 bytes.

## Limits and next steps

- General tile coding for arbitrary content (partition trees, all modes, residual coefficient coding, full CDF contexts) remains unimplemented. Only constant-128 square 16/32/64 lossless frames are accepted.
- The general Vulkan frame encoders in `l6_pipeline` are not yet connected to the tile writer.
- No performance measurement or optimization is claimed for this bootstrap path.
