# av2vk

An experimental **AV2 video encoder** accelerated with **Vulkan compute**.

## What is this?

**AV2** is the next-generation video codec from the Alliance for Open Media
(AOMedia), the organization behind AV1. A codec is a set of rules for
compressing video into a bitstream and decompressing it again. **AVM** (AOMedia
Video Model) is AOMedia's official reference software for AV2.

This project's goal is a real software AV2 encoder that runs its heavy work on
a graphics card with **Vulkan** compute shaders, targeting NVIDIA GeForce RTX
30 series (Ampere) and newer GPUs. **Vulkan** is the cross-vendor graphics and
compute API; **SPIR-V** is the bytecode format its shaders are compiled to.
The earlier CUDA target is superseded (see the historical report in `docs/`).

The strategy is **correctness first, optimizations later**: the encoder aims
for bit-exact 1:1 parity with the pinned AVM `v1.0.0` reference before any
speed work. The current slowness is expected and is not a defect. The binding
rules and detailed plan live in [AGENTS.md](AGENTS.md).

## Where it stands today

Read this honestly: **this is the bootstrap stage. There is no AV2 encoder
pipeline yet.**

What exists as of 2026-12-27:

- A root CMake/CTest harness.
- `src/l2_gpurt`: the first Vulkan compute slice. It loads the Vulkan loader
  at run time (`vulkan-1.dll` on Windows), enumerates compute-capable physical
  devices, compiles a small GLSL compute shader (`shaders/fill.comp`) to
  SPIR-V at build time with `glslc`, creates a logical device, and dispatches
  `av2vk::VulkanCompute::FillInt32`, which writes `base + i` into an `int32`
  buffer and reads it back for verification.
- Pinned reference inputs: the AV2 specification v1.0.0 and AVM v1.0.0.

What does **not** exist yet (planned, described in [AGENTS.md](AGENTS.md)):
the AV2 encoder layers (`l0_core`, `l1_pixels`, `l3_transforms` onward), the
golden generator, the benchmark harness, the CLI, and the remaining docs.

Measured on 2026-12-27:

- **Tests:** 3 CTest tests (`bootstrap`, `vk_device`, `vk_compute`), 3/3
  passed in 0.71 s.
- **Reference pin:** `tools/refpin/Test-ReferenceLock.ps1` reported
  `RESULT PASS` (AVM v1.0.0 commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`,
  250 spec files, 14,922,187 bytes). Its `-SelfTest` also passed.
- **First GPU device found on the development machine (RTX 3090):**
  `NVIDIA GeForce RTX 3090`, Vulkan API 1.4.325, discrete GPU, compute queue
  family 0, 25,503,465,472 bytes of device-local memory.
- **First compute dispatch:** 1024 `int32` elements filled, 0 mismatches.

These are point-in-time observations, not permanent facts; re-run the
commands below to check them.

## Pinned inputs

| Input | Version | Location |
|---|---|---|
| AV2 specification | v1.0.0, "Current release", 28 May 2026 | `spec/av2_v1.0.0/` |
| AV2 Common Test Conditions | v9 | `spec/ctc/CWG-G082_AV2_CTC_v9.pdf` |
| Reference software (AVM) | tag `v1.0.0`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d` | `third_party/avm/` (not tracked in git) |
| Machine-readable pin | schema `av2-cuda-refpin/1` | `reference.lock.json` |

The specification snapshot under `spec/` is tracked in git. The AVM checkout
under `third_party/avm/` is deliberately **not** tracked (it is a large
upstream repository with its own `.git`); re-create it with:

```powershell
git clone --depth 1 --branch v1.0.0 https://github.com/AOMediaCodec/avm.git third_party/avm
```

Verify the pin against the working directory:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\refpin\Test-ReferenceLock.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\refpin\Test-ReferenceLock.ps1 -SelfTest
```

The pin is authoritative: never edit files under `third_party/avm/` or `spec/`,
and never build in-source into `third_party/avm/`.

## Building and testing

What the build needs (measured on the development machine on 2026-12-27):

- Windows with Visual Studio 2022 (measured 17.14.37314.3) and a C++17 compiler
- CMake 4.3.2 (the build files require 3.21 or newer)
- Vulkan SDK 1.4.370.0 for the Vulkan headers and the `glslc` shader compiler;
  end users only need the Vulkan loader and a driver at run time
- A Vulkan-capable GPU for the device tests; tests that need one print a line
  starting with `SKIP:` instead of failing when it is absent

From the repository root:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The last command measured `100% tests passed, 0 tests failed out of 3`
(0.71 s) on 2026-12-27.

## Repository layout

| Path | What it is |
|---|---|
| `AGENTS.md` | Binding working agreement: project identity, rules, measured state |
| `README.md` | This front door |
| `CMakeLists.txt` | Root build configuration |
| `src/l2_gpurt/` | Vulkan compute runtime: loader, device enumeration, SPIR-V dispatch |
| `shaders/fill.comp` | First compute shader (GLSL, compiled to SPIR-V at build time) |
| `tests/` | CTest tests: `bootstrap`, `vk_device`, `vk_compute` |
| `tools/refpin/` | Reference pin generator and verifier |
| `spec/` | Pinned AV2 specification v1.0.0 and CTC v9 documents |
| `third_party/avm/` | Pinned AVM v1.0.0 checkout (not tracked, gitignored) |
| `reference.lock.json` | Machine-readable hashes of the pinned inputs |
| `docs/` | Project documentation; see `docs/index.md` |

## Documentation

- [docs/index.md](docs/index.md) - the map of every project doc.
- [AGENTS.md](AGENTS.md) - the working agreement: what the project is, the
  layer plan, and how `third_party/avm/` maps to planned layers.
- [docs/cuda_toolchain_compatibility_2026-12-27.md](docs/cuda_toolchain_compatibility_2026-12-27.md)
  - historical CUDA 12.9 vs 13.x investigation; it predates the 2026-12-27
  decision to target Vulkan compute and no longer defines the GPU API target.

## License

No project license has been chosen yet. Reference material keeps its own
terms: AVM is distributed under the BSD 3-Clause Clear License with the
Alliance for Open Media Patent License 1.0, and `spec/` holds AOMedia's
published AV2 specification documents.
