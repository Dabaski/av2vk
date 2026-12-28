# Bootstrap encoder CLI `av2vk_enc` and pinned-decoder CTest gate (2026-12-28)

- **Status:** GREEN. The project now has an executable command-line encoder for the end-to-end supported configuration family (8-bit 4:2:0 flat gray-128 lossless, square 16x16, 32x32 or 64x64). `av2vk_enc` reads raw I420, calls the project tile writer, and writes an AV2 IVF file. The CTest `cli_flat_gray` invokes the built CLI for all three sizes, compares each IVF byte-for-byte with its committed pinned AVM artifact, runs the pinned AVM decoder on each CLI-generated IVF, and verifies decoded YUV equals the original input.
- **Important scope limit:** the CLI is a bootstrap front end for the current tile-writer subset. It does not yet encode arbitrary video. Width/height must be 16, 32 or 64 (square), and non-flat inputs are rejected with an explicit error because general residual coefficient coding and tile syntax are not ported.
- **Project implementation:**
  - New `tools/cli/av2vk_enc.cpp` and `tools/cli/CMakeLists.txt`; root `CMakeLists.txt` adds `add_subdirectory(tools/cli)` when the file exists.
  - CLI options:
    - `--input <path>`: raw I420 YUV of size `width*height*3/2` bytes.
    - `--output <path>`: output IVF file.
    - `--width N`, `--height N`: optional, both default to 16; must be equal and one of 16, 32 or 64.
    - `--help` / `-h`.
  - Reads the input planes, converts to uint16, calls `av2vk::EncodeFlatGrayLosslessIvf`, writes the IVF, and prints `av2vk_enc: encoded <W>x<H> I420 flat gray lossless, input=<n> bytes, output=<m> bytes`.
  - Invalid sizes, missing files, non-flat samples and write failures return non-zero with a clear message.
- **Test implementation:** new `tests/cli_flat_gray_test.cpp`, CTest name `cli_flat_gray`, linked to no encoder code directly; it runs the built `av2vk_enc` executable via `std::system` and uses `AV2VK_GOLDEN_DIR` for the committed input/IVF. `tests/CMakeLists.txt` resolves the pinned `avmdec` with `find_program(AV2VK_AVMDEC_EXE NAMES avmdec avmdec.exe HINTS "${CMAKE_SOURCE_DIR}/build/avm_ref/Release")` and passes its path to the test; if absent, the decode sub-check prints `SKIP: avmdec not configured or not found`.
- **AVM reference:** the CLI's output is the project-generated bitstream described in `docs/avm_tile_writer_gpu_2026-12-28.md`; the decoder used for the gate is the pinned `build/avm_ref/Release/avmdec.exe` (AVM v1.0.0, commit `966a7d7c`).
AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.

## Test evidence (committed)

- RED evidence (test built before `av2vk_enc` existed/configured):
```
FAIL: av2vk_enc executable path not configured
```
- Bring-up failure after adding the CLI: the first `std::system` command started with a quoted executable path, which `cmd.exe` stripped because the path contains spaces (`Av2_cuda 13`):
```
'C:/Users/Dabaski/Documents/Programming' is not recognized as an internal or external command,
operable program or batch file.
```
The test now wraps the whole command in an outer quote pair (`""C:/.../av2vk_enc.exe" --input "..." --output "...""`), which is the Windows `cmd /c` form that preserves quoted paths with spaces.
- GREEN evidence (2026-12-28; `cli_flat_gray` now covers all three sizes):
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
The CLI's stderr for the rejected case is `av2vk_enc: only constant 128 Y plane is supported`.
- Full suite: `100% tests passed, 0 tests failed out of 164`, `Total Test time (real) = 25.01 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=24 functions=180 unique_names=166`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,865.40 ms; report 463,299 bytes.

## Limits and next steps

- Only flat gray-128 16x16, 32x32 or 64x64 8-bit 4:2:0 lossless input is accepted.
The CLI will need the general tile/entropy encoder before it can encode arbitrary content.
- The CLI does not invoke `avmdec`; decoding is only performed by the CTest gate when the pinned decoder is available.
- The general Vulkan frame encoders in `l6_pipeline` are not yet connected to the tile writer/CLI.
