# Vertical and horizontal intra predictors on Vulkan (`HighbdIntraPredictor` modes 8/9) (2026-12-28)

- **Status:** GREEN. The core intra predictor now supports `V_PRED` (vertical) and `H_PRED` (horizontal) for all 25 AVM block sizes (4x4 through 64x4, square and rectangular). All 50 AVM golden cases (25 sizes x 2 modes) match bit-exactly on the RTX 3090.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `avm_dsp/intrapred.c:238` `highbd_v_predictor`
  - `avm_dsp/intrapred.c:250` `highbd_h_predictor`
  - `av2/common/reconintra.c:1420` `av2_build_intra_predictors_high_default` (called by the golden generator with `V_PRED`/`p_angle=90` and `H_PRED`/`p_angle=180`)
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l2_gpurt/include/av2vk/vk_compute.h`: `IntraPredictorMode` gained `kVertical = 8` and `kHorizontal = 9`.
  - `shaders/intra_modes.comp`: mode 8 writes `above[1 + c]` to every output pixel of a row; mode 9 writes `left[1 + r]` to every output pixel of a row. Existing edge layout is unchanged (`above[0]`/`left[0]` top-left, `above[1..w]`, `left[1..h]`, top-right at `above[w+1]`, bottom-left at `left[h+1]`).
  - `src/l2_gpurt/vk_compute.cpp`: `HighbdIntraPredictor` accepts mode values 0..9.
  - Because `EncodeIntraBlock4x4`, `EncodeIntraBlock8x8`, `EncodeIntraBlock16x16`, `EncodeIntraBlock32x32` and `EncodeIntraBlock64x64` dispatch through `HighbdIntraPredictor`, callers can select `kVertical` or `kHorizontal` with `IntraBlock4x4Params::predictor_mode`. `EncodeIntraFrameDc` still selects the DC family by availability and does not use these modes.
- **Golden generator (`tools/golden_gen/avm_intra_vh_golden.cpp`):**
  - Includes `av2/common/reconintra.h`, links `avm.lib` plus the reference link list, builds a minimal `MACROBLOCKD` and a deterministic reference buffer, and calls real `av2_init_intra_predictors()` and `av2_build_intra_predictors_high_default` for `V_PRED` (90) and `H_PRED` (180).
  - Sizes covered (all 25): 4x4, 8x8, 16x16, 32x32, 64x64, 4x8, 8x4, 8x16, 16x8, 16x32, 32x16, 32x64, 64x32, 4x16, 16x4, 8x32, 32x8, 16x64, 64x16, 4x32, 32x4, 8x64, 64x8, 4x64, 64x4.
  - Output: `generated/avm_intra_vh_golden.h` (174,976 bytes, 50 cases), committed.
  - Commands and measured output:
    - `--write`: `WROTE generated\avm_intra_vh_golden.h bytes=174976 cases=50`
    - `--verify`: `RESULT PASS: generated\avm_intra_vh_golden.h matches AVM v1.0.0 V/H predictor output (174976 bytes, 50 cases)`
    - `--selftest`: `SELFTEST PASS: pristine golden accepted; tampered byte detected at 170889`

## Test evidence (committed)

- Test: `tests/intra_vh_gpu_test.cpp`, CTest name `intra_vh_gpu`.
- RED evidence before the modes existed in `IntraPredictorMode`:

```
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\intra_vh_gpu_test.cpp(37,50): error C2838: 'kVertical': illegal qualified name in member declaration [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\intra_vh_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\intra_vh_gpu_test.cpp(37,50): error C2065: 'kVertical': undeclared identifier [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\intra_vh_gpu_test.vcxproj]
C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\tests\intra_vh_gpu_test.cpp(38,51): error C2838: 'kHorizontal': illegal qualified name in member declaration [C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\tests\intra_vh_gpu_test.vcxproj]
```

- GREEN evidence (2026-12-28; all 50 cases reported `mismatches=0`, representative lines below):

```
case=v_4x4 4x4 mode=8 expected[0]=30 got[0]=30 expected[15]=69 got[15]=69 mismatches=0 OK
case=h_4x4 4x4 mode=9 expected[0]=55 got[0]=55 expected[15]=112 got[15]=112 mismatches=0 OK
case=v_64x64 64x64 mode=8 expected[0]=30 got[0]=30 expected[4095]=81 got[4095]=81 mismatches=0 OK
case=h_64x64 64x64 mode=9 expected[0]=55 got[0]=55 expected[4095]=228 got[4095]=228 mismatches=0 OK
case=v_4x64 4x64 mode=8 expected[0]=30 got[0]=30 expected[255]=69 got[255]=69 mismatches=0 OK
case=h_4x64 4x64 mode=9 expected[0]=55 got[0]=55 expected[255]=228 got[255]=228 mismatches=0 OK
case=v_64x4 64x4 mode=8 expected[0]=30 got[0]=30 expected[255]=81 got[255]=81 mismatches=0 OK
case=h_64x4 64x4 mode=9 expected[0]=55 got[0]=55 expected[255]=112 got[255]=112 mismatches=0 OK
intra_vh_gpu_test PASS (50 cases, bit-exact with AVM v1.0.0 V/H predictors)
```

- Full suite: `100% tests passed, 0 tests failed out of 125`, `Total Test time (real) = 25.55 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.
- Parity gap re-measured: project `files=20 functions=150 unique_names=138`; reference `files=268 functions=3377 unique_names=3363`; 0 matched; 3-iteration median 6,133.71 ms; report 462,501 bytes.

## Limits and next steps

- Vertical and horizontal prediction are available as `HighbdIntraPredictor` modes; the frame loop still chooses the DC family by availability.
- No availability-aware default edge filling is performed inside `HighbdIntraPredictor`; callers supply the top-left/above/left edge buffer directly.
