# AVM v1.0.0 reference build record (2026-12-27)

- **Reference:** `third_party/avm/`, tag `v1.0.0`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`.
- **Status:** VERIFIED on 2026-12-27: configure exit 0, build exit 0, `avmenc`/`avmdec` run and produce reproducible output.
- **Upstream docs/README facts:** CMake 3.16 or higher; Git; Perl; yasm (preferred) or nasm for x86; Python for unit tests; Visual Studio 2019 (16.7) or later on Windows. Upstream apps are `avmenc` (`apps/avmenc.c`) and `avmdec` (`apps/avmdec.c`), created only when `ENABLE_EXAMPLES=ON` (upstream `CMakeLists.txt:415-480`). Upstream unit tests are the gtest binary `test_libavm` (`test/test.cmake`, `test/test_libavm.cc`), with `runtests` and `testdata` targets; the README mentions `LIBAVM_TEST_DATA_PATH` for downloaded test data. Upstream unit tests have not been run here yet.

## Working build procedure (measured 2026-12-27)

Two environment workarounds are needed on this machine because upstream's CMake extraction script is not space-safe and relies on Unix shell tools:

1. The repository path `...\Av2_cuda 13` contains a space. Upstream `CMakeLists.txt:579-628` interpolates `${CMAKE_CURRENT_SOURCE_DIR}` and `${CMAKE_BINARY_DIR}` into `bash -c "cd ...; tar ... -C ..."` without quoting, which fails with `bash: line 1: cd: too many arguments` and `patch: **** Can't open patch file 13/third_party/avm/third_party/...`. Use no-space NTFS junctions to the same pinned tree and build directory.
2. `bash`, `patch`, `perl` and `tar` are not on PATH. Git's copies under `C:\Program Files\Git\usr\bin\` and `C:\Program Files\Git\bin\` work when prepended for this command only.

```powershell
# One-time junctions (no files are copied; they point at this repo's pinned tree/build dir).
cmd /c mklink /J C:\av2ref_src "C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\third_party\avm"
cmd /c mklink /J C:\av2ref_build "C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13\build\avm_ref"

$env:PATH = "C:\Program Files\Git\usr\bin;C:\Program Files\Git\bin;" + $env:PATH
cmake -S C:/av2ref_src -B C:/av2ref_build -G "Visual Studio 17 2022" -A x64 -DAVM_TARGET_CPU=generic -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=ON -DENABLE_DOCS=OFF
cmake --build C:/av2ref_build --config Release --target avmenc avmdec --parallel
```

Measured results:

- Configure exit 0 (95.8 s, including extracting the stored TFLite and dependency archives); build exit 0.
- `build/avm_ref/Release/avmenc.exe` 32,480,768 bytes; `build/avm_ref/Release/avmdec.exe` 32,408,576 bytes; `build/avm_ref/Release/avm.lib` 37,915,768 bytes.
- The upstream configure extracts archives into `third_party/avm/third_party/` (untracked generated files). They are never committed. The reference pin verifier ignores untracked files but fails on any tracked modification.
- `-DAVM_TARGET_CPU=generic` selects AVM's portable C path (no yasm/nasm needed). Any bit-exact oracle run must name this configuration.

## Reference smoke run (measured 2026-12-27)

A deterministic 64x64 I420 gradient input was written to `build/avm_ref_smoke/input_64x64.yuv` (6,144 bytes, SHA-256 `0614a5bc6199e6dadbaf8d18eb73a93b7d6d32f653cbf99185a80762518c8d4f`). The same encode was run twice:

```powershell
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=64 --height=64 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=40 --lag-in-frames=0 --ivf --output=build\avm_ref_smoke\out_1.ivf build\avm_ref_smoke\input_64x64.yuv
build\avm_ref\Release\avmdec.exe --codec=av2 --i420 --output=build\avm_ref_smoke\decoded.yuv build\avm_ref_smoke\out_1.ivf
```

The encode command was run a second time with `--output=...\out_2.ivf`.

Results:

- Encode runs: exit 0 in 728 ms and 721 ms; both reported `138 Bytes` for the KEY frame and produced 182-byte `out_1.ivf`/`out_2.ivf` with identical SHA-256 `ec3afe0f862af1f565752aeff0a70ea42d384c4c795b3d911c8934ef490da0cb`.
- Decode: exit 0; `decoded.yuv` is 6,144 bytes.

## Historical first attempts (2026-12-27)

Direct configure failed at `CMakeLists.txt:673` (AVM forces `CONFIG_TENSORFLOW_LITE` on; its unchecked `bash -c` extraction needs `bash`/`patch`), then on the space-containing path (`bash: line 1: cd: too many arguments`). The no-space junction solved both without editing `third_party/avm/`.
