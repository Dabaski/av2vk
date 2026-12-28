# Reference tooling record: code generator and parity gap tool (2026-12-27)

- **Status:** first working versions exist and are wired into CTest.
- **Project:** AV2 Vulkan encoder, `C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13`
- **Target:** Vulkan compute (SPIR-V), GeForce RTX 30 series and newer.
- **Pinned sources:** AV2 specification v1.0.0 under `spec/av2_v1.0.0/`; AVM v1.0.0 at `third_party/avm/` commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`.
- **Rules reference:** `AGENTS.md` sections 3.3 and 14.

The tools are standalone Python 3 standard-library scripts (Python 3.12.10 on this machine) and are also registered as CTest tests in `tests/CMakeLists.txt`.

## 1. Code generator tool: `tools/codegen/av2_spec_tables.py`

### Purpose
Mechanically derive C++ reference data from the pinned AV2 specification Section 9 tables instead of hand-transcribing them.

### Inputs
All 245 per-table headers under `spec/av2_v1.0.0/attachments/` (excluding the combined `all_tables.h`). The generator:
- parses each table's declaration, declared dimensions, nested initializer structure and every leaf token;
- cross-checks the combined `all_tables.h`: its table banners must equal the 245 individual file names, and its header claim of "245 table definitions" must equal the file count;
- normalizes spaced negative literals such as `- 1` (found in `warped_filters.h`) and strips comments;
- classifies each table as numeric (all leaves are integer literals) or symbolic (identifier tokens such as `TX_4X4` or `reserved`).

### Outputs
- `generated/av2_spec_tables.h` - C++17 header, namespace `av2vk::generated::spec_tables`, one `inline constexpr` array per table:
  - numeric tables: `int32_t` array (or `int64_t` if any value does not fit int32);
  - symbolic tables: `const char *` array of the identifier tokens;
  - each table has a provenance comment naming its source file, declared dimensions, derived shape, leaf count and kind;
  - header preamble names the generator, source tree SHA-256, `all_tables.h` SHA-256 and AVM pin.
- `generated/av2_spec_tables_manifest.json` - schema `av2vk-spec-tables/1`: source inventory (file names, bytes, SHA-256), table count, per-table name, C++ name, shape, leaf count, kind and leaf SHA-256, plus generated header byte count and SHA-256.

`generated/` is reference data only. Per `AGENTS.md` it is not ported encoder behavior, is never hand-edited, and is not counted as conformance progress.

### Commands
```powershell
python tools\codegen\av2_spec_tables.py generate
python tools\codegen\av2_spec_tables.py verify
python tools\codegen\av2_spec_tables.py selftest
python tools\codegen\av2_spec_tables.py benchmark --iterations 5
```

### Measured results (2026-12-27)
- **Completeness / size:** `codegen generate` reported `tables=245 numeric=234 symbolic=11 leaves=288400 header_bytes=1284332 manifest_bytes=133507 elapsed_ms=683.21`.
- **Generated header:** `generated/av2_spec_tables.h`, 1,284,332 bytes, SHA-256 `f5d6752d0caf45d3cc7626cf1549dde53583266c56c1bdc1b9793a2c66a774a4`.
- **Verifier:** `codegen verify` reported `tables=245 numeric=234 symbolic=11 leaves=288400 header_bytes=1284332 elapsed_ms=703.55` and `RESULT PASS: generated tables are complete and match the pinned spec files.`
- **Self-test (tamper detection):**
  - pristine output verified PASS;
  - tampered numeric literal (`8 -> 9`) was REJECTED (detected manifest header SHA-256 mismatch and regenerated-header mismatch);
  - missing table (`Wedge_Bits` removed from manifest) was REJECTED (detected `table_count 244 != source table count 245` and metadata mismatch);
  - restored output verified PASS;
  - final line: `SELFTEST PASS`.
- **Speed (5 iterations):**
  - generate: min 658.56 ms, median 664.86 ms, max 674.52 ms, mean 666.61 ms; samples `[673.34, 664.86, 661.76, 674.52, 658.56]` ms;
  - verify: min 692.22 ms, median 698.27 ms, max 707.81 ms, mean 698.66 ms; samples `[699.9, 707.81, 692.22, 698.27, 695.1]` ms.

### CTest integration
- `spec_tables_compile` (`tests/spec_tables_test.cpp`): includes `generated/av2_spec_tables.h`, compiles and checks known values (`kAdjusted_Tx_Size[0] == "TX_4X4"`, `kAdst_Kernel16[0] == 8`, `kAdst_Kernel16[255] == -8`, `kMode_To_Angle` values, `kWarped_Filters[0..1]`).
- `codegen_spec_tables_verify`: runs `verify` against the pinned attachments.
- `codegen_spec_tables_selftest`: runs the tamper self-test.

## 2. Parity gap tool: `tools/parity_gap/parity_gap.py`

### Purpose
Inventory function DEFINITIONS in the pinned AVM v1.0.0 encoder/common source surface and report which reference functions have no name-matched function definition in this project's `src/` tree.

### Scope and matching
- Reference areas: `av2/encoder` and `av2/common`.
- Excluded directories inside those areas: `x86`, `arm`, `mips`, `ppc` (architecture-specific SIMD files).
- File types: `.c`, `.h`, `.cc`, `.cpp`, `.hpp`.
- Match rule: exact function name, definition only (prototypes, comments, strings and excluded directories are not counted).
- Extraction is a brace-tracking heuristic over comment/literal-stripped text, with `extern "C" {` and namespace braces treated as transparent. It is not a compiler AST, and it does not evaluate `#if` conditionals.
- **Limitation:** unmatched means "no exact name match in project `src/`", a lower bound on ported functionality. Renamed, inlined or rewritten equivalents are not detected. The tool is a locator, not a gate and not proof of absence.

### Commands
```powershell
python tools\parity_gap\parity_gap.py scan
python tools\parity_gap\parity_gap.py selftest
python tools\parity_gap\parity_gap.py benchmark --iterations 3
```

### Measured results (2026-12-27)
- **Self-test:** `selftest reference unique names=4 matched=1 gap=3`; `selftest tamper (remove avm_alpha counterpart): gap detected (good)`; `SELFTEST PASS`.
- **Live scan:**
  - `area av2/encoder  files=162 functions=1911 unique_names=1902`
  - `area av2/common   files=106 functions=1466 unique_names=1464`
  - `reference: files=268 functions=3377 unique_names=3363`
  - `project:   files=24 functions=181 unique_names=167` (re-measured after generalizing the flat-gray tile writer)
  - `matched unique names=0; unmatched unique names=3363`
  - `elapsed_ms=5885.34`
  - JSON report written to `build/reports/parity_gap.json` (463,332 bytes at this run; `build/` is gitignored).
- **Project function names found in `src/`:** 161 unique names from `src/l2_gpurt`, `src/l3_transforms`, `src/l6_pipeline`, `src/l7_entropy` and `src/l8_bitstream`; the full list is in the JSON report. It includes `VulkanCompute`, `Satd`, `Sad`, `Fdct4x4`, `Fwht4x4`, `HighbdFwht4x4`, `HighbdIdtxForward`, `HighbdIdtxForward2D`, `HighbdIdtxInverseAdd2D`, `HighbdIdtxInverseAdd`, `HighbdFdct8x8`, `HighbdFdct16x16`, `HighbdFdct32x32`, `HighbdFdct64x64`, `HighbdFdctRect`, `HighbdIdctRectAdd`, `GetDctRectShifts`, `HighbdDcPredictor`, `HighbdIntraPredictor`, `HighbdDirectionalPredictor`, `HighbdDrIntraPredictor`, `HighbdCflPredict`, `HighbdCflPredictLuma`, `ComputeCflLumaQ3`, `HighbdQuantizeB`, `HighbdIwht4x4`, `HighbdIdct4x4Add`, `HighbdIdct8x8Add`, `HighbdIdct16x16Add`, `HighbdIdct32x32Add`, `HighbdIdct64x64Add`, `BuildQuantizerParams`, `DeriveCflAlpha`, `EncodeIntraBlock4x4`, `EncodeIntraBlock8x8`, `EncodeIntraBlock16x16`, `EncodeIntraBlock32x32`, `EncodeIntraBlock64x64`, `EncodeIntraBlockDr`, `EncodeIntraFrameDc4x4`, `EncodeIntraFrameDc`, `EncodeIntraFrameDr`, `EncodeIntraFrameMode`, `SelectIntraMode`, `SelectDirectionalAngle`, `EncodeIntraFrameSearch`, `EncodeIntraFrameDcYuv420`, `EncodeFlatGray16x16LosslessIvf`, `EncodeFlatGrayLosslessIvf`, `EncodeIntraChromaPlane`, `EntropyWriter`, `EntropyReader`, `OdEcTellFrac`, `BitWriter`, `WriteObuHeader`, `WriteUlebObuSize`, `AppendObu`, `MakeIvfHeader`, `AppendIvfFrame`, `WriteSequenceHeader`, `AppendSequenceHeaderObu`, `KeyFrameHeader`, `WriteKeyFrameHeader`, `AppendTemporalDelimiterObu`, `AppendStillPicturePrefix`, `AppendStillPictureBitstream`, `BuildIvfStillPicture`, `AppendKeyFrameObu`.
- **Live anchor check:** the reference names `avm_strcmp`, `avm_write_one_yuv_frame`, `avm_band_search`, `get_ref_frame`, `frame_is_intra_only` are all present in the inventory.
- **Speed (3 iterations of a full live scan, after adding the tile CDF generator):** min 5,835.95 ms, median 5,872.38 ms, max 5,878.42 ms, mean 5,862.25 ms; samples `[5872.38, 5878.42, 5835.95]` ms.

### CTest integration
- `parity_gap_selftest`: synthetic fixture test (prototypes, comments, strings, inline functions, multiline signatures, `extern "C"` blocks, excluded `x86` directory, namespace-wrapped project code, tamper check).
- `parity_gap_scan`: live scan of the pinned AVM tree against `src/` with `--no-write`.

## 3. Full suite measured after integration
`ctest --test-dir build -C Release --output-on-failure`:

```
1/8 Test #1: bootstrap ........................   Passed    0.01 sec
2/8 Test #2: vk_device ........................   Passed    0.15 sec
3/8 Test #3: vk_compute .......................   Passed    0.27 sec
4/8 Test #4: spec_tables_compile ..............   Passed    0.03 sec
5/8 Test #5: codegen_spec_tables_verify .......   Passed    0.89 sec
6/8 Test #6: codegen_spec_tables_selftest .....   Passed    3.73 sec
7/8 Test #7: parity_gap_selftest ..............   Passed    0.18 sec
8/8 Test #8: parity_gap_scan ..................   Passed    6.07 sec

100% tests passed, 0 tests failed out of 8

Total Test time (real) =  11.37 sec
```

Reference pin verifier at the same time: `SPEC 250 files, 14922187 bytes checked`, `RESULT PASS: reference pin matches the lock.`

## 3. Tile CDF code generator: `tools/codegen/av2_tile_cdfs.py` (added 2026-12-28)

- **Purpose:** mechanically extract the AVM v1.0.0 default CDF subset used by the bootstrap tile writer into `generated/av2_tile_cdfs.h` instead of embedding literals in `tile_writer.cpp`.
- **Inputs:** pinned `third_party/avm/av2/common/entropy_inits_modes.h` and `third_party/avm/av2/common/entropy_inits_coeffs.h`; the parser brace-matches each selected array, counts `AVM_CDFn(` occurrences, and requires the parsed entry count to equal that count plus the declared shapes.
- **Arrays / entries:** `default_dpcm_cdf` 1, `default_dpcm_uv_cdf` 1, `default_fsc_mode_cdf` 24, `default_y_mode_set_cdf` 1, `default_y_mode_idx_cdf` 3, `default_uv_mode_cdf` 2, `default_do_split_cdf` 128, `av2_default_txb_skip_cdfs` 400, `av2_default_v_txb_skip_cdfs` 48; total 608 CDF rows.
- **Measured commands:** `generate` -> `WROTE C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\generated\av2_tile_cdfs.h bytes=19703`; `verify` -> `RESULT PASS: C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\generated\av2_tile_cdfs.h matches the AVM-derived tile CDF subset (19703 bytes)`; `selftest` -> `SELFTEST PASS: pristine output accepted; tampered byte rejected at 2433; missing CDF entry rejected`.
- **Consumer:** `src/l8_bitstream/tile_writer.cpp` includes `av2_tile_cdfs.h` and copies the selected entries for each frame size. Full record: `docs/avm_tile_cdfs_codegen_2026-12-28.md`.
- **CTest entries:** `codegen_tile_cdfs_verify`, `codegen_tile_cdfs_selftest` (both passed 2026-12-28).
