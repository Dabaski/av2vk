# Heuristic intra mode selection (`SelectIntraMode`, `SelectDirectionalAngle`, `EncodeIntraFrameSearch`) (2026-12-28)

- **Status:** GREEN. The project has a per-block SAD-based mode selector over its AVM-parity intra predictors, a directional angle selector using `HighbdDrIntraPredictor`, and a frame-level search encoder that uses both and records the chosen mode/angle per block. Direct selector cases (vertical, horizontal, flat tie, angle 45) and a 32x32 constant frame reach the expected results and exact reconstruction.
- **Important classification:** this is a heuristic encoder decision, NOT a port of AVM's RD-based mode decision. It does not claim bit-exact mode decisions with AVM. The underlying predictors, transforms and quantization remain AVM-parity.
- **Project API:** `src/l6_pipeline/include/av2vk/block_encode.h`, `src/l6_pipeline/block_encode.cpp`:
  - `bool SelectIntraMode(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int bit_depth, const std::vector<IntraPredictorMode> &candidates, IntraPredictorMode *best_mode, int64_t *best_sad)`.
    - Validates non-null outputs, non-empty candidates, positive dimensions, `src.size() >= width*height`, edge sizes `width+2`/`height+2`, bit depth 8/10/12.
    - Predicts each candidate with `HighbdIntraPredictor` (stride `width`), computes SAD `sum(abs(src - pred))` as `int64_t`, and returns the minimum. Ties keep the earliest candidate.
  - `bool SelectDirectionalAngle(VulkanCompute *compute, const std::vector<uint16_t> &src, const std::vector<uint16_t> &above_ext, const std::vector<uint16_t> &left_ext, int width, int height, int bit_depth, bool use_idif, bool disable_edge_filter, int filter_type, const std::vector<int> &angles, int *best_angle, int64_t *best_sad)`.
    - Requires edges of at least `width + height + 3` samples; predicts each angle with `HighbdDrIntraPredictor` and returns the minimum-SAD angle; ties keep the earliest angle.
  - `IntraFrameMultiBlockResult` gained `std::vector<int32_t> predictor_modes;` and `std::vector<int32_t> predictor_angles;` (filled by `EncodeIntraFrameSearch`; cleared by other frame entry points).
  - `bool EncodeIntraFrameSearch(VulkanCompute *compute, const std::vector<uint16_t> &src, int width, int height, int block_size, const IntraBlock4x4Params &params, IntraFrameMultiBlockResult *result)`:
    - Square block sizes 4/8/16/32/64; non-lossless; transform type `kDctDct` or `kIdtx` (IDTX up to 32); `params.scan` of `ncoeff` entries.
    - Builds AVM-availability edge buffers (length `width + height + 3`) using reconstructed pixels: top/left from the reconstructed frame, top-right from the row above when the row extends right (otherwise repeated), bottom-left repeated (unavailable in raster order), top-left shared; missing edges use AVM base defaults (`base = 128 << (bd - 8)`).
    - Non-directional candidates: availability DC mode first (`kDc128` top-left, `kDcLeft` top row, `kDcTop` left column, `kDc` when both exist); `kVertical` when a row above exists; `kHorizontal` when a column to the left exists; `kPaeth`, `kSmooth`, `kSmoothV`, `kSmoothH` when both exist.
    - Directional candidates (luma IDIF enabled, edge filtering enabled, `filter_type=0`): angles 45 and 67 when top exists, 113/135/157 when both top and left exist, and 203 when left exists. A directional angle replaces the non-directional choice only when its SAD is strictly smaller.
    - Stores the best non-directional mode in `result->predictor_modes[block]` and the selected directional angle in `result->predictor_angles[block]` (0 if non-directional). Reconstructs with the selected prediction through `EncodeIntraBlockFromPrediction`.
- **AVM reference for predictor mechanics:** `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default`; `avm_dsp/intrapred.c` Paeth/Smooth/Smooth-V/Smooth-H/DC/V/H; `av2/common/reconintra.c:526-802` directional z1/z2/z3 + IDIF. AVM's RD-based mode decision (`av2/encoder/intra_mode_search.c`, `rdopt.c`) is not ported.

## Test evidence (committed)

- Test: `tests/mode_search_gpu_test.cpp`, CTest name `mode_search_gpu`.
- RED evidence (base mode search API, before `SelectIntraMode` / `EncodeIntraFrameSearch` existed):
```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(50,17): error C2039: 'SelectIntraMode': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(50,17): error C3861: 'SelectIntraMode': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(67,17): error C2039: 'SelectIntraMode': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(67,17): error C3861: 'SelectIntraMode': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
```
- RED evidence (directional extension, before `SelectDirectionalAngle` and `predictor_angles` existed):
```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(113,17): error C2039: 'SelectDirectionalAngle': is not a member of 'av2vk' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(113,17): error C3861: 'SelectDirectionalAngle': identifier not found [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(149,50): error C2039: 'predictor_angles': is not a member of 'av2vk::IntraFrameMultiBlockResult' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\mode_search_gpu_test.cpp(153,15): error C2039: 'predictor_angles': is not a member of 'av2vk::IntraFrameMultiBlockResult' [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\mode_search_gpu_test.vcxproj]
```
- GREEN evidence (2026-12-28):
```
case=select_vertical mode=8 sad=0 OK
case=select_horizontal mode=9 sad=0 OK
case=select_flat_tie mode=7 sad=0 OK
case=select_directional_45 angle=45 sad=0 OK
case=frame_search_flat128 modes=4,5,6,7 angles=0,0,0,0 recon[last]=128 eob[0]=0 OK
mode_search_gpu_test PASS (heuristic SAD mode selection and frame search)
```
  - `select_vertical`: source equals the vertical predictor from the supplied above row; returns `kVertical` (8), SAD 0.
  - `select_horizontal`: source equals the horizontal predictor from the left column; returns `kHorizontal` (9), SAD 0.
  - `select_flat_tie`: flat 128 source/edges; all candidates tie at 0 and the first candidate `kDc` (7) wins.
  - `select_directional_45`: source is generated by `HighbdDrIntraPredictor(45, use_idif=true, disable_edge_filter=false, filter_type=0, 16x16, bd10)`; `SelectDirectionalAngle` over `{45,67,113,135,157,203}` returns 45 with SAD 0.
  - `frame_search_flat128`: 32x32 constant-128 frame, 16x16 blocks; availability DC modes `4,5,6,7`, no directional angles, reconstruction 128, `eob[0]=0`.
- Full suite: `100% tests passed, 0 tests failed out of 162`, `Total Test time (real) = 25.22 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=22 functions=178 unique_names=165`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 5,940.64 ms; report 463,260 bytes.

## Limits and next steps

- No RD/rate cost; directional candidates are the 6 non-axis base angles with luma IDIF, edge filtering on, filter type 0; no angle deltas, no chroma mode search, no per-block transform selection.
- The selector's tie-break is candidate order; the frame candidate order starts with the availability DC mode, and directional angles replace it only on strictly lower SAD.
- Tile-group bitstream coding is still missing.
