# Heuristic intra mode selection (`SelectIntraMode`, `EncodeIntraFrameSearch`) (2026-12-28)

- **Status:** GREEN. The project has a per-block SAD-based mode selector over its AVM-parity intra predictors and a frame-level search encoder that uses it and records the chosen mode per block. Direct selector cases (vertical, horizontal, flat tie-break) and a 32x32 constant frame reach the expected modes and exact reconstruction.
- **Important classification:** this is a heuristic encoder decision, NOT a port of AVM's RD-based mode decision. It does not claim bit-exact mode decisions with AVM. The underlying predictors, transforms and quantization remain AVM-parity.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `bool SelectIntraMode(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int bit_depth, const std::vector<IntraPredictorMode> &candidates, IntraPredictorMode *best_mode, int64_t *best_sad)`.
    - Validates non-null outputs, non-empty candidates, positive dimensions, `src.size() >= width*height`, `above_ext.size() >= width+2`, `left_ext.size() >= height+2`, bit depth 8/10/12.
    - Predicts each candidate with `HighbdIntraPredictor` (stride `width`), computes SAD `sum(abs(src - pred))` as `int64_t`, and returns the minimum. Ties keep the earliest candidate.
  - `IntraFrameMultiBlockResult` gained `std::vector<int32_t> predictor_modes;` (filled by the search encoder; cleared by other frame entry points).
  - `bool EncodeIntraFrameSearch(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, int block_size, const IntraBlock4x4Params &params, IntraFrameMultiBlockResult *result)`.
    - Square block sizes 4/8/16/32/64; non-lossless; transform type `kDctDct` or `kIdtx` (IDTX up to 32); `params.scan` of `ncoeff` entries.
    - Builds the same AVM-availability edge buffers as `EncodeIntraFrameMode`.
    - Candidate list per block: the availability DC mode first (`kDc128` for top-left, `kDcLeft` on top row, `kDcTop` on left column, `kDc` when both exist); `kVertical` when a reconstructed row above exists; `kHorizontal` when a reconstructed column to the left exists; `kPaeth`, `kSmooth`, `kSmoothV`, `kSmoothH` when both top and left exist.
    - Stores the selected mode enum in `result->predictor_modes[block]`, predicts with it, then reconstructs via `EncodeIntraBlockFromPrediction` with reconstructed-pixel feedback.
- **AVM reference for the predictor mechanics:** `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default`; `avm_dsp/intrapred.c` Paeth/Smooth/Smooth-V/Smooth-H/DC/V/H. AVM's RD-based mode decision (`av2/encoder/intra_mode_search.c`, `rdopt.c`) is not ported.

## Test evidence (committed)

- Test: `tests/mode_search_gpu_test.cpp`, CTest name `mode_search_gpu`.
- RED evidence before `SelectIntraMode` / `EncodeIntraFrameSearch` existed:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(50,17): error C2039: 'SelectIntraMode': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(50,17): error C3861: 'SelectIntraMode': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(67,17): error C2039: 'SelectIntraMode': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(67,17): error C3861: 'SelectIntraMode': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28):

```
case=select_vertical mode=8 sad=0 OK
case=select_horizontal mode=9 sad=0 OK
case=select_flat_tie mode=7 sad=0 OK
case=frame_search_flat128 modes=4,5,6,7 recon[last]=128 eob[0]=0 OK
mode_search_gpu_test PASS (heuristic SAD mode selection and frame search)
```

  - `select_vertical`: source equals the vertical predictor from the supplied above row; `SelectIntraMode` returns `kVertical` (8) with SAD 0.
  - `select_horizontal`: source equals the horizontal predictor from the supplied left column; returns `kHorizontal` (9) with SAD 0.
  - `select_flat_tie`: flat 128 source/edges; all candidates tie at SAD 0 and the first candidate `kDc` (7) wins.
  - `frame_search_flat128`: 32x32 constant-128 frame, 16x16 blocks; selected availability DC modes in raster order are `kDc128=4`, `kDcLeft=5`, `kDcTop=6`, `kDc=7`; reconstructed last sample 128 and eob[0]=0.

- Full suite: `100% tests passed, 0 tests failed out of 162`, `Total Test time (real) = 25.44 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=177 unique_names=164`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,863.26 ms; report 463,229 bytes.

## Limits and next steps

- No RD/rate cost, no directional angles in the candidate set, no per-block transform selection, no chroma mode search.
- The selector's tie-break is candidate order; the frame candidate order starts with the availability DC mode.
- Tile-group bitstream coding is still missing.
