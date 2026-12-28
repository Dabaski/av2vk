# First project-emitted AV2 bitstream: flat 16x16 gray lossless IVF (`l8_bitstream` `EncodeFlatGray16x16LosslessIvf`) (2026-12-28)

- **Status:** GREEN. The project now emits a complete, valid AV2 IVF bitstream from project code (no AVM code linked or invoked by the production function) for one named configuration: a 16x16 8-bit 4:2:0 frame with all Y/U/V samples equal to 128, encoded losslessly as one 16x16 DC_PRED block split into luma/chroma trees, 4x4 zero-residual transform blocks. The 66-byte IVF output matches the pinned AVM v1.0.0 reference artifact byte-for-byte, and the pinned AVM decoder decodes it back to the exact 384-byte input YUV.
- **Scope limit (explicit):** this is a bootstrap tile path, not a general tile encoder. It handles only a 16x16 8-bit 4:2:0 constant-128 input; any other sample value is rejected because coefficient coding for non-zero residual is not yet implemented. The production function is host-side syntax and range coding only; because the residual is identically zero, no Vulkan compute dispatch is needed for this frame. General-content Vulkan frame encoding exists separately in `l6_pipeline` but is not yet wired to the tile writer.

## Project implementation

- New files:
  - `src/l8_bitstream/include/av2vk/tile_writer.h`
  - `src/l8_bitstream/tile_writer.cpp`
  - Added `tile_writer.cpp` to `av2vk_bitstream` in `src/l8_bitstream/CMakeLists.txt`; the library now links `av2vk_entropy`.
- API:
  - `bool av2vk::EncodeFlatGray16x16LosslessIvf(const std::vector<uint16_t> &y, const std::vector<uint16_t> &u, const std::vector<uint16_t> &v, std::vector<uint8_t> *out, std::string *error = nullptr)`
  - Validates `y.size() == 256`, `u.size() == 64`, `v.size() == 64`, and every sample equals 128; otherwise returns false with an explicit error.
- How the bitstream is built:
  1. `EntropyWriter` (`src/l7_entropy`, project port of AVM `od_ec_enc`/`update_cdf`) is started with buffer size 62025 and `allow_update_cdf = true`.
  2. It writes the 32 AVM entropy symbols of the frame:
     - LUMA_PART: `do_split=0`, `dpcm_y=0`, `y_mode_set_index=0`, `y_mode_idx=0` (DC_PRED), `fsc_mode=0`, then 16 `txb_skip=1` (`eob==0`) symbols (one per 4x4 luma txb).
     - CHROMA_PART: `do_split=0`, `dpcm_uv=0`, `uv_mode_idx=0`, then 4 U `txb_skip=1` and 4 V `v_txb_skip=1` symbols.
  3. `EntropyWriter::Stop` returns `bits=10` and the 2-byte range-coded tile payload `11 40` (verified by the test and prototype).
  4. `BuildIvfStillPicture` writes the 32-byte IVF header, 12-byte IVF frame header, temporal delimiter OBU (`01 08`), sequence header OBU (16x16 8-bit lossless configuration, 13 bytes), and `OBU_CLOSED_LOOP_KEY` with the 19-bit frame header (`ee8000` prefix before tile alignment), zero padding to the byte boundary (`e2 00 00`), and the 2 tile bytes `11 40` -> frame payload `e200001140`. Total IVF: 66 bytes.
- CDF initial states are the exact `CDF_SIZE(n)` entries of the AVM default tables used by these contexts:
  - `default_do_split_cdf[0][4]`: `AVM_CDF2(24961)`, `AVM_PARA2(0,0,0)` -> iCDF `{7807,0}`
  - `default_do_split_cdf[1][4]`: `AVM_CDF2(25554)`, `AVM_PARA2(0,0,0)` -> `{7214,0}`
  - `default_dpcm_cdf` / `default_dpcm_uv_cdf`: `AVM_CDF2(16384)`, `AVM_PARA2(0,0,0)`
  - `default_fsc_mode_cdf[0][4]`: `AVM_CDF2(32582)`, `AVM_PARA2(1,1,1)` -> `{186,0}`
  - `default_y_mode_set_cdf`: `AVM_CDF4(28863,31022,31724)`, `AVM_PARA4(1,1,1)` -> `{3905,1746,1044,0}`
  - `default_y_mode_idx_cdf[0]`: `AVM_CDF8(15175,20075,21728,24098,26405,27655,28860)`, `AVM_PARA8(0,-1,0)` -> `{17593,12693,11040,8670,6363,5113,3908,0}`
  - `default_uv_mode_cdf[0]`: `AVM_CDF8(9363,20957,22865,24753,26411,27983,30428)`, `AVM_PARA8(-1,-1,-1)` -> `{23405,11811,9903,8015,6357,4785,2340,0}`
  - `av2_default_txb_skip_cdfs[0][0][TX_4X4][1]`: `AVM_CDF2(1099)`, `AVM_PARA2(1,1,1)` -> `{31669,0}`
  - `av2_default_txb_skip_cdfs[0][0][TX_4X4][6]`: `AVM_CDF2(8898)`, `AVM_PARA2(0,0,-1)` -> `{23870,0}`
  - `av2_default_v_txb_skip_cdfs[0][3]`: `AVM_CDF2(180)`, `AVM_PARA2(-2,0,0)` -> `{32588,0}`
  - All source locations are recorded in the header and implementation comments (`av2/encoder/bitstream.c`, `av2/encoder/encodetxb.c:695`, `av2/common/entropy_inits_modes.h`, `av2/common/entropy_inits_coeffs.h`).

## AVM reference and artifact

- Production code implements the syntax; no AVM code is linked or invoked by `EncodeFlatGray16x16LosslessIvf`.
- AVM functions mirrored: `av2/encoder/bitstream.c` `write_tilegroup_header` (`:6235`), `write_uncompressed_header` (`:5194`), `write_modes` (`:3144`), `write_modes_b` (`:2559`), `write_mb_modes_kf` (`:2239`), `write_intra_prediction_modes` (`:1541`), `write_intra_luma_mode` (`:1487`), `write_intra_uv_mode` (`:1519`), `write_dpcm_index` (`:1253`), `write_dpcm_uv_index` (`:1264`), `write_fsc_mode` (`:1275`), `write_partition` (`:2749`), and `av2/encoder/encodetxb.c:695` `av2_write_sig_txtype`.
- AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- Committed pinned AVM artifacts (under `tests/goldens/`):
  - `avm_ref_16x16_gray128_lossless_input.yuv`: 384 bytes, SHA-256 `f83545d43c6939ec393b6b8310959b6174fd764b08a12fc22d908408a7e6a43e` (all bytes 128).
  - `avm_ref_16x16_gray128_lossless.ivf`: 66 bytes, SHA-256 `a4469fa8bf423d278f569a797556fc80729bb6ff7d13347456545a337f17b690`.
  - Reference command (pinned `avmenc.exe`):
    ```
    build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=16 --height=16 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\gray16_l0.ivf build\avm_probe\gray16.yuv
    ```
  - Pinned decoder check (command run 2026-12-28):
    ```
    build\avm_ref\Release\avmdec.exe --codec=av2 --i420 --output=build\avm_probe\gray16_dec.yuv tests\goldens\avm_ref_16x16_gray128_lossless.ivf
    ```
    Output: `avmdec exit: 0`; `decoded bytes=384 all128=True sha256=f83545d43c6939ec393b6b8310959b6174fd764b08a12fc22d908408a7e6a43e`, identical to the input YUV.

## Test evidence (committed)

- Test: `tests/tile_writer_test.cpp`, CTest name `tile_writer`.
- RED evidence before `av2vk/tile_writer.h` existed:
  ```
  C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\tile_writer_test.cpp(3,10): error C1083: Cannot open include file: 'av2vk/tile_writer.h': No such file or directory [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\tile_writer_test.vcxproj]
  ```
- Prototype evidence for the tile payload before the production function was written:
  ```
  bits=10 bytes=2: 11 40
  ```
- GREEN evidence (2026-12-28):
  ```
  case=flat_gray_16x16_lossless got_bytes=66 expected_bytes=66 mismatches=0 MATCH
  reject_case=nonflat_u error=only constant 128 U plane is supported
  tile_writer_test PASS (flat 16x16 gray lossless IVF matches pinned AVM byte-for-byte)
  ```
- Full suite: `100% tests passed, 0 tests failed out of 163`, `Total Test time (real) = 25.05 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=24 functions=180 unique_names=166`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,920.88 ms; report 463,299 bytes.

## Limits and next steps

- General tile coding for arbitrary content (partition trees, all modes, residual coefficients, CDF contexts for every syntax element) is still not implemented. This function only writes the all-zero-residual constant-128 16x16 gray case.
- The general Vulkan frame encoders in `l6_pipeline` are not yet connected to the tile writer.
- No performance measurement or optimization is claimed for this bootstrap path.
