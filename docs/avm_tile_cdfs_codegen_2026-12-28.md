# Tile CDF code generator (`tools/codegen/av2_tile_cdfs.py`) (2026-12-28)

- **Status:** GREEN. The AVM-derived CDF subset used by the bootstrap tile writer is now mechanically extracted from the pinned AVM headers by a committed generator with a byte-exact verifier and a passing self-test. `tile_writer.cpp` consumes `generated/av2_tile_cdfs.h` instead of embedding literals. Encoder behavior is unchanged (all tile/CLI tests still pass).
- **Generator:** `tools/codegen/av2_tile_cdfs.py`
  - Inputs (pinned, read-only AVM v1.0.0):
    - `third_party/avm/av2/common/entropy_inits_modes.h`
    - `third_party/avm/av2/common/entropy_inits_coeffs.h`
  - Output: `generated/av2_tile_cdfs.h` (19,703 bytes), namespace `av2vk::tile_cdfs`.
  - Commands:
    - `generate` -> `WROTE C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\generated\av2_tile_cdfs.h bytes=19703`
    - `verify` -> `RESULT PASS: C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\generated\av2_tile_cdfs.h matches the AVM-derived tile CDF subset (19703 bytes)`
    - `selftest` -> `SELFTEST PASS: pristine output accepted; tampered byte rejected at 2433; missing CDF entry rejected`
  - Evaluation rules (AVM `avm_dsp/prob.h`): `AVM_CDFn(...)` expands to `32768 - v` for each of the `n-1` arguments followed by `0, 0`; `AVM_PARA2(a,b,c)` -> `(a+2,b+3,c+4)`; `AVM_PARA3..8(a,b,c)` -> `(a+3,b+4,c+5)`. Each generated row has `CDF_SIZE(n)` entries: `n` iCDF values, the adaptation counter (`0`), and three rate parameters.
  - Completeness checks: for each selected array, the generator counts `AVM_CDFn(` occurrences in the brace-matched array body and requires the parsed entry count to equal that count; it also checks declared shapes against the pinned AVM dimensions.
- **Selected AVM arrays (all entries extracted):**
  - `default_dpcm_cdf`: 1 entry
  - `default_dpcm_uv_cdf`: 1 entry
  - `default_fsc_mode_cdf`: 24 entries (`FSC_MODE_CONTEXTS=4`, `FSC_BSIZE_CONTEXTS=6`)
  - `default_y_mode_set_cdf`: 1 entry
  - `default_y_mode_idx_cdf`: 3 entries (`Y_MODE_CONTEXTS`)
  - `default_uv_mode_cdf`: 2 entries (`UV_MODE_CONTEXTS`)
  - `default_do_split_cdf`: 128 entries (`PARTITION_STRUCTURE_NUM=2`, `PARTITION_CONTEXTS=64`)
  - `av2_default_txb_skip_cdfs`: 400 entries (`TOKEN_CDF_Q_CTXS=4`, `TXB_SKIP_PRED_MODE_CTXS=2`, `TX_SIZES=5`, `TXB_SKIP_CONTEXTS=10`)
  - `av2_default_v_txb_skip_cdfs`: 48 entries (`TOKEN_CDF_Q_CTXS=4`, `V_TXB_SKIP_CONTEXTS=12`)
- **Project integration:**
  - `src/l8_bitstream/CMakeLists.txt`: `av2vk_bitstream` adds `${CMAKE_SOURCE_DIR}/generated` as a private include directory.
  - `src/l8_bitstream/tile_writer.cpp` includes `av2_tile_cdfs.h`; the previously embedded CDF arrays are replaced by copies from the generated arrays:
    - do_split luma: `kDefaultDoSplitCdf[4]` (16), `[8]` (32), `[12]` (64)
    - do_split chroma: `kDefaultDoSplitCdf[68]` (16), `[72]` (32)
    - fsc: `kDefaultFscModeCdf[4]` (16), `[5]` (32)
    - dpcm/dpcm_uv: `kDefaultDpcmCdf[0]`, `kDefaultDpcmUvCdf[0]`
    - y_mode_set/y_mode_idx/uv_mode: `[0]`
    - txb_skip Y/U: `kDefaultTxbSkipCdf[1]`, `[6]`
    - v_txb_skip V: `kDefaultVTxbSkipCdf[3]`
- **CTest wiring:** `tests/CMakeLists.txt` adds `codegen_tile_cdfs_verify` and `codegen_tile_cdfs_selftest` invoking the script with `Python3::Interpreter`.

## Build-up failures and fixes (recorded)

- First generator run failed completeness with:
  `RuntimeError: kDefaultTxbSkipCdf: expected 520 entries, got 400`
  The AVM constant `TXB_SKIP_CONTEXTS` is 10 (not 13); correcting the shape check to `4 * 2 * 5 * 10` made the count match 400 parsed entries.
- First self-test attempt failed with:
  `SELFTEST FAIL: missing CDF entry was not rejected`
  The tamper targeted an earlier array's `AVM_CDF2(16384)` and the truncation was not malformed. The self-test now corrupts the `AVM_CDF2(16384)` inside `default_dpcm_cdf` itself, and the completeness guard rejects it.
- Final generator checks:
  ```
  RESULT PASS: C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\generated\av2_tile_cdfs.h matches the AVM-derived tile CDF subset (19703 bytes)
  SELFTEST PASS: pristine output accepted; tampered byte rejected at 2433; missing CDF entry rejected
  ```

## Existing behavior retained (re-run after refactor)

- `tile_writer_test`:
  ```
  case=flat_gray_16x16_lossless got_bytes=66 expected_bytes=66 mismatches=0 MATCH
  case=flat_gray_32x32_lossless got_bytes=66 expected_bytes=66 mismatches=0 MATCH
  case=flat_gray_64x64_lossless got_bytes=67 expected_bytes=67 mismatches=0 MATCH
  reject_case=nonflat_u error=only constant 128 U plane is supported
  tile_writer_test PASS (flat gray 16x16/32x32/64x64 lossless IVF matches pinned AVM byte-for-byte)
  ```
- `cli_flat_gray_test` passed for all three sizes with byte-exact IVF match and pinned `avmdec` decoding to the exact inputs.
- Full suite: `100% tests passed, 0 tests failed out of 166`, `Total Test time (real) = 25.17 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=24 functions=181 unique_names=167`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,872.38 ms; report 463,332 bytes.

## Limits

- The generated table covers only the CDF subset used by the bootstrap flat-gray tile writer, not the complete AVM FRAME_CONTEXT.
- General tile coding (partitions, modes, residual coefficients, full CDF contexts) remains unimplemented.
