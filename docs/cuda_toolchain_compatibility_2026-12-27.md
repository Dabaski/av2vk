# CUDA 12.9 vs CUDA 13.x compatibility investigation

- **Date:** 2026-12-27
- **Project:** AV2 CUDA encoder, `C:\Users\Dabaski\Documents\Programming Projects\Av2_cuda 13`
- **Project commit measured:** `b5a65b5` ("Bootstrap AV2 CUDA project: pin AV2 spec v1.0.0 and AVM v1.0.0"), working tree clean before this report was added.
- **Request:** Investigate whether the AV2 project's CUDA 13+ requirement is based on actual technical dependencies or is simply a chosen minimum toolchain version. Compare CUDA 12.9 against CUDA 13.x for every CUDA feature, compiler capability, PTX requirement, library dependency, and API used by the project.
- **Constraint honored:** the project's CUDA 13+ requirement was NOT changed. This is an investigation record only.
- **Method:** read the project tree, the pinned AVM v1.0.0 reference, the installed CUDA 12.9 toolkit and driver, ran throwaway compile/run probes under `build/cuda_probe/` (gitignored, not project source), and fetched NVIDIA's official CUDA Toolkit and PTX release notes. CUDA 13.x is not installed on this machine, so no CUDA 13 compile or run was performed; all CUDA 13.x behavior statements are from NVIDIA documentation and are cited.

## 0. Answers to the five questions

| # | Question | Evidence-based answer |
|---|---|---|
| 1 | Which specific CUDA 13 features does AV2 require? | **None in the current tree.** The project contains zero CUDA source files, zero CUDA build rules, zero CUDA library dependencies and zero CUDA tests. The only CUDA mentions in project-owned files are policy text in `AGENTS.md`, the project name in `reference.lock.json` and the generator/verifier schema string `av2-cuda-refpin/1`. The pinned AVM v1.0.0 reference is CPU-only C/C++. |
| 2 | Does equivalent functionality exist in CUDA 12.9? | **Yes for everything used today**, because nothing CUDA is used. For the one planned CUDA layer named in `AGENTS.md` (`l2_gpurt`: "NVRTC JIT and driver API"), both are standard CUDA 12.9 facilities. Measured: CUDA 12.9.41 compiled and ran an `sm_86` kernel and a driver-API PTX JIT kernel on the RTX 3090 (both PASS). NVRTC is a standard CUDA 12.9 component but is **missing from this machine's partial 12.9 install**, so only that local install could not compile the NVRTC probe. |
| 3 | Do any dependencies explicitly require CUDA 13? | **No.** The AVM reference has no CUDA dependency (`LANGUAGES C CXX ASM`; no `.cu`/`.cuh` files; no CUDA tokens in C/C++/CMake source). The project itself has no dependencies or build manifest yet. The installed driver 591.86 reports `CUDA Version: 13.1`, which is newer than both 12.9 and 13.0. |
| 4 | Can CUDA 12.9 compile and run the current AV2 implementation on the RTX 3090? | **There is no CUDA AV2 implementation yet to compile.** The only current "AV2 implementation" is the CPU-only AVM reference, which does not use CUDA at all. As a technical capability test, CUDA 12.9.41 compiled an `sm_86` kernel (`0 bytes spill stores`, `0 bytes spill loads`, 8 registers) and it ran PASS on the RTX 3090 (runtime 12090, driver API 13010, compute capability 8.6, 82 SMs). A driver-API PTX JIT probe also passed. So CUDA 12.9 is technically capable of compiling and running ordinary CUDA code on this GPU, but using it for the project would violate the owner's CUDA 13+ policy. |
| 5 | What would actually break if CUDA 12.9 were used? | **Today: no technical breakage in existing code** (there is no project CUDA code, and AVM is CPU-only). The only break is policy: `AGENTS.md` section 9 sets a CUDA 13.0+ software floor, and a 12.9 build would be non-compliant. **In the future:** code adopting CUDA 13-only features would fail to compile or run under 12.9 (for example PTX ISA 9.0+ features, CUDA 13.0 aligned vector types, CUDA 13.1 CUDA Tile); none is used now. **Locally:** the installed 12.9 is a partial install lacking NVRTC, so the planned NVRTC path would fail with `fatal error C1083: Cannot open include file: 'nvrtc.h'` until that component is installed. This is an install-completeness issue, not a CUDA 12.9 version limitation. |

**Bottom line:** At commit `b5a65b5`, the CUDA 13+ requirement is a **chosen minimum toolchain version** (declared by the owner and recorded in `AGENTS.md`), **not** a technical dependency that the current code or the pinned AVM reference forces. The RTX 3090 target (compute capability 8.6) is supported by both CUDA 12.9 and CUDA 13.x, and the currently planned NVRTC + driver API surface exists in both. The requirement stays in force until the owner changes it.

## 1. Project inventory evidence

### 1.1 Every tracked file outside `spec/`

Command:

```powershell
git ls-files | Where-Object { $_ -notmatch '^spec/' }
```

Output:

```
.gitignore
AGENTS.md
reference.lock.json
tools/refpin/New-ReferenceLock.ps1
tools/refpin/Test-ReferenceLock.ps1
```

The repository has 255 tracked files: 250 pinned specification files under `spec/` plus these 5 project-owned files. There is no `CMakeLists.txt`, no `src/`, no `.cu`, `.cuh`, `.cpp`, `.hpp`, `.c` or `.h` file owned by this project outside `spec/`.

### 1.2 CUDA source/build/API token search in project-owned files

Project-owned source/build file search (excluding `spec/`):

```powershell
git ls-files | Where-Object { $_ -notmatch '^spec/' -and ($_ -match '\.(cu|cuh|cpp|hpp|c|h|cmake)$' -or $_ -match '(^|/)CMakeLists\.txt$') }
```

Output:

```
NONE
```

CUDA build/API tokens:

```powershell
git grep -n -i -E 'find_package\( *CUDA|CUDAToolkit|enable_language\( *CUDA|CMAKE_CUDA_ARCHITECTURES|cuda_runtime|cuda\.h|__CUDA_ARCH__|CUDA::[A-Za-z]|nvcc' -- ':!spec/'
```

Output (all policy prose, no code):

```
AGENTS.md:429:  `clang-format`, and `nvcc`. `cmake` is 4.3.2, `git` 2.53.0, Python 3.12.10,
AGENTS.md:538:  `v12.9\bin\nvcc.exe` exists. **CUDA 13.x is NOT installed**, and `nvcc` is
AGENTS.md:595:  The exact `CMAKE_CUDA_ARCHITECTURES` list is pinned in the project's CMake
AGENTS.md:629:  check (for example `nvcc --ptxas-options=-v` register/spill output) was
```

CUDA library/API names:

```powershell
git grep -n -i -E 'cublas|cufft|curand|cusparse|cusolver|nvrtc|nvJitLink|cudaMalloc|cudaMemcpy|cudaStream|cudaGraph' -- ':!spec/'
```

Output (the only hit is the planned-layer description):

```
AGENTS.md:682:| `l2_gpurt` | CUDA 13+ runtime: NVRTC JIT and driver API (context, buffers, kernels); synchronous launches, no batching yet. | new (no AVM counterpart) |
```

**Finding:** no CUDA feature, compiler capability, PTX instruction, CUDA library, or CUDA API is used by the project at this commit. The planned layer map in `AGENTS.md` section 11.1 names `l2_gpurt` with NVRTC JIT and the driver API, and that is explicitly labeled PROPOSED; no such code exists.

### 1.3 The pinned AVM v1.0.0 reference is CPU-only

Commands run in `third_party/avm/`:

```powershell
git ls-files '*.cu' '*.cuh'
```

Output:

```
NONE
```

```powershell
git grep -n -i -E '\bcuda\b|nvcc|__CUDA_ARCH__|cuda_runtime|cuda\.h|CUDAToolkit' -- '*.c' '*.h' '*.cc' '*.cpp' '*.cmake' 'CMakeLists.txt'
```

Output:

```
NONE
```

`third_party/avm/CMakeLists.txt` lines 28-31:

```
project(
  AVM
  LANGUAGES C CXX ASM
  VERSION 1.0.0)
```

A case-insensitive grep over every tracked file also hits only binary archives and `tools/cpplint.py:74`, which is generic lint text ("Default linted extensions are .cc, .cpp, .cu, .cuh and .h"). AVM's ML tooling uses bundled CPU TensorFlow Lite sources/archives; AVM has no CUDA kernels, CUDA calls or CUDA library links. **The reference cannot require CUDA 13.**

## 2. Installed environment evidence

Measured 2026-12-27 on this machine.

### 2.1 GPU and driver

Command:

```powershell
nvidia-smi --query-gpu=name,driver_version,memory.total --format=csv,noheader
```

Output:

```
NVIDIA GeForce RTX 3090, 591.86, 24576 MiB
```

`nvidia-smi` header line:

```
| NVIDIA-SMI 591.86                 Driver Version: 591.86         CUDA Version: 13.1     |
```

Interpretation: the installed display driver is 591.86. Its maximum supported CUDA version is 13.1 (the `CUDA Version` field). That is a driver capability, not an installed toolkit. The GPU is an RTX 3090: compute capability 8.6, 82 SMs, 24,576 MiB (confirmed by the runtime probe in section 3).

### 2.2 Installed CUDA toolkits

Directories under `C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\`:

```
v12.2
v12.9
```

**CUDA 13.x is not installed.** `nvcc` is also not on PATH; it was invoked by full path.

### 2.3 CUDA 12.9 compiler identity

Command:

```powershell
& 'C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.9\bin\nvcc.exe' --version
```

Output:

```
nvcc: NVIDIA (R) Cuda compiler driver
Copyright (c) 2005-2025 NVIDIA Corporation
Built on Wed_Apr__9_19:29:17_Pacific_Daylight_Time_2025
Cuda compilation tools, release 12.9, V12.9.41
Build cuda_12.9.r12.9/compiler.35813241_0
```

`third_party/avm`-independent version macros in the installed headers:

```
C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.9\include\cuda.h:
#define CUDA_VERSION 12090
C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.9\include\cuda_runtime_api.h:
#define CUDART_VERSION  12090
```

`ptxas --version`:

```
ptxas: NVIDIA (R) Ptx optimizing assembler
Copyright (c) 2005-2025 NVIDIA Corporation
Built on Wed_Apr__9_19:27:47_Pacific_Daylight_Time_2025
Cuda compilation tools, release 12.9, V12.9.41
Build cuda_12.9.r12.9/compiler.35813241_0
```

### 2.4 CUDA 12.9 supported targets and components

`nvcc --list-gpu-code` (CUDA 12.9) output, in order:

```
sm_50
sm_52
sm_53
sm_60
sm_61
sm_62
sm_70
sm_72
sm_75
sm_80
sm_86
sm_87
sm_89
sm_90
sass_90
sm_100
sass_100
sm_101
sass_101
sm_103
sass_103
sm_120
sass_120
sm_121
sass_121
```

`nvcc --list-gpu-arch` likewise includes `compute_86` (list: compute_50, 52, 53, 60, 61, 62, 70, 72, 75, 80, 86, 87, 89, 90, 100, 101, 103, 120, 121). **`sm_86`/`compute_86` is a first-class target in CUDA 12.9.**

The installed CUDA 12.9 is a partial toolkit. Its `bin` DLLs are only:

```
cublas64_12.dll
cublasLt64_12.dll
cudart64_12.dll
nvblas64_12.dll
```

Its `lib\x64` files are only:

```
cublas.lib
cublasLt.lib
cuda.lib
cudadevrt.lib
cudart_static.lib
cudart.lib
nvblas.lib
nvptxcompiler_static.lib
```

It has 92 header files. **No `nvrtc.h`, no `nvrtc64_*.dll`, no `nvrtc.lib`, no `nvrtc_static.lib`.** By contrast the older `v12.2` install on the same machine does contain `bin\nvrtc64_120_0.dll`, `bin\nvrtc-builtins64_122.dll`, `include\nvrtc.h`, `lib\x64\nvrtc.lib` and `lib\x64\nvrtc_static.lib`. The missing NVRTC in 12.9 is therefore an installation-completeness fact, not evidence that CUDA 12.9 lacks NVRTC: NVIDIA publishes NVRTC 12.9 documentation at `https://docs.nvidia.com/cuda/archive/12.9.0/nvrtc/index.html` (HTTP 200, title `1. Introduction &mdash; NVRTC 12.9 documentation`).

### 2.5 Host compiler

Visual Studio Community 2022, version 17.14.33, with MSVC tools 14.44.35207 (cl.exe located at `C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe`). The CUDA 12.9 probes below compiled with this host compiler.

## 3. Runtime probes on CUDA 12.9.41

All probes are throwaway files under `build/cuda_probe/` (gitignored) and are not project source. They were created only to measure this machine's toolchain.

### 3.1 Probe 1: nvcc compiles an `sm_86` kernel and it runs on the RTX 3090

Source `build/cuda_probe/probe.cu` (kernel `add_one(int*, int)` plus runtime API calls `cudaRuntimeGetVersion`, `cudaDriverGetVersion`, `cudaGetDeviceCount`, `cudaGetDeviceProperties`, `cudaDeviceGetAttribute`, `cudaMalloc`, `cudaMemcpy`, `cudaGetLastError`, `cudaDeviceSynchronize`, `cudaFree`). Note it reads clocks through `cudaDeviceGetAttribute`, not through the `cudaDeviceProp.clockRate`/`memoryClockRate` fields that CUDA 13.0 removed.

Command:

```powershell
$cuda='C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA\v12.9'
$msvc='C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64'
$env:PATH = "$cuda\bin;$msvc;" + $env:PATH
& "$cuda\bin\nvcc.exe" -arch=sm_86 --ptxas-options=-v -o build\cuda_probe\probe.exe build\cuda_probe\probe.cu
```

Output (exit 0):

```
ptxas info    : 0 bytes gmem
ptxas info    : Compiling entry function '_Z7add_onePii' for 'sm_86'
ptxas info    : Function properties for _Z7add_onePii
    0 bytes stack frame, 0 bytes spill stores, 0 bytes spill loads
ptxas info    : Used 8 registers, used 0 barriers, 364 bytes cmem[0]
ptxas info    : Compile time = 0.000 ms
probe.cu
tmpxft_0000a1d8_00000000-10_probe.cudafe1.cpp
   Creating library build\cuda_probe\probe.lib and object build\cuda_probe\probe.exp
nvcc exit: 0
```

Produced `probe.exe`, 320,512 bytes. Run output:

```
device_count=1
runtime_version=12090 driver_version=13010
device_name=NVIDIA GeForce RTX 3090
compute_capability=8.6
total_global_memory=25769279488
multi_processor_count=82
sm_clock_khz=1695000 mem_clock_khz=9751000
kernel_result=PASS (mismatches=0)
probe exit: 0
```

Interpretation: CUDA 12.9 runtime reports itself as 12090; the installed driver exposes driver API version 13010 (13.1); the RTX 3090 is compute capability 8.6 with 82 SMs and 25,769,279,488 bytes (24,576 MiB) of global memory; the kernel ran and produced correct results. **CUDA 12.9 is technically capable of compiling and running CUDA code on this RTX 3090.**

### 3.2 PTX emitted by CUDA 12.9.41

Command:

```powershell
& "$cuda\bin\nvcc.exe" -arch=sm_86 -ptx build\cuda_probe\probe.cu -o build\cuda_probe\probe.ptx
```

First lines of `probe.ptx`:

```
//
// Generated by NVIDIA NVVM Compiler
//
// Compiler Build ID: CL-35813241
// Cuda compilation tools, release 12.9, V12.9.41
// Based on NVVM 7.0.1
//

.version 8.8
.target sm_86
.address_size 64
```

So the installed CUDA 12.9.41 emits **PTX ISA 8.8** targeting `sm_86`.

### 3.3 Probe 2: driver API + PTX JIT under CUDA 12.9

Source `build/cuda_probe/probe_driver.cu` loads `build/cuda_probe/probe.ptx` through the driver API (`cuInit`, `cuDriverGetVersion`, `cuDeviceGet`, `cuDeviceGetName`, `cuDeviceGetAttribute`, `cuCtxCreate`, `cuModuleLoadData`, `cuModuleGetFunction`, `cuMemAlloc`, `cuMemcpyHtoD`, `cuLaunchKernel`, `cuCtxSynchronize`, `cuMemcpyDtoH`, `cuMemFree`, `cuModuleUnload`, `cuCtxDestroy`) and launches the JIT-compiled kernel.

Command:

```powershell
& "$cuda\bin\nvcc.exe" -arch=sm_86 -o build\cuda_probe\probe_driver.exe build\cuda_probe\probe_driver.cu -lcuda
```

Output (exit 0):

```
probe_driver.cu
tmpxft_0000c124_00000000-10_probe_driver.cudafe1.cpp
   Creating library build\cuda_probe\probe_driver.lib and object build\cuda_probe\probe_driver.exp
nvcc exit: 0
```

Run output (`build\cuda_probe\probe_driver.exe build\cuda_probe\probe.ptx`):

```
driver_api_version=13010 device=NVIDIA GeForce RTX 3090 compute_capability=8.6
driver_ptx_jit_result=PASS (mismatches=0)
driver probe exit: 0
```

Interpretation: the driver-API path (the planned `l2_gpurt` building block) works with CUDA 12.9-generated PTX 8.8 on the installed 591.86 driver and the RTX 3090.

### 3.4 Probe 3: NVRTC could not be compiled against this partial 12.9 install

Source `build/cuda_probe/probe_nvrtc.cu` includes `<nvrtc.h>` and `<cuda.h>` to test the other half of the planned `l2_gpurt` (NVRTC JIT compiling a kernel for `compute_86`, then loading it with the driver API).

Command:

```powershell
& "$cuda\bin\nvcc.exe" -arch=sm_86 -o build\cuda_probe\probe_nvrtc.exe build\cuda_probe\probe_nvrtc.cu -lnvrtc
```

Output (exit 2):

```
build/cuda_probe/probe_nvrtc.cu(6): fatal error C1083: Cannot open include file: 'nvrtc.h': No such file or directory
nvcc nvrtc probe exit: 2
```

Cause: the installed CUDA 12.9 has no NVRTC headers, import library, or DLL (section 2.4). This is a partial installation on this machine, not a ceiling of CUDA 12.9. Because the component is absent, NVRTC 12.9 itself was not executed here and no claim is made that it was measured; NVIDIA's 12.9 NVRTC documentation exists at the URL in section 2.4.

### 3.5 No CUDA 13 probe was possible

CUDA 13.x is not installed, so there is no CUDA 13 compile/run output in this report. All CUDA 13.x statements below are documented NVIDIA behavior.

## 4. CUDA 12.9 vs CUDA 13.x: documented differences

Sources fetched 2026-12-27:

- Current CUDA Toolkit Release Notes (covers the CUDA 13.5 release at the top and historical tables): `https://docs.nvidia.com/cuda/cuda-toolkit-release-notes/index.html`
- Archived CUDA 13.0.0 Release Notes: `https://docs.nvidia.com/cuda/archive/13.0.0/cuda-toolkit-release-notes/index.html`
- Archived CUDA 13.1.0 Release Notes: `https://docs.nvidia.com/cuda/archive/13.1.0/cuda-toolkit-release-notes/index.html`
- Archived CUDA 12.9.0 Release Notes: `https://docs.nvidia.com/cuda/archive/12.9.0/cuda-toolkit-release-notes/index.html`
- Archived CUDA 13.0.0 PTX ISA: `https://docs.nvidia.com/cuda/archive/13.0.0/parallel-thread-execution/index.html`
- Archived CUDA 12.9.0 PTX ISA: `https://docs.nvidia.com/cuda/archive/12.9.0/parallel-thread-execution/index.html`

### 4.1 Toolchain, PTX and driver generations

| Item | CUDA 12.9 | CUDA 13.x | Source |
|---|---|---|---|
| PTX ISA | 8.8 (measured: `.version 8.8` from 12.9.41; 12.9 release notes links to PTX ISA 8.8) | 9.0 at 13.0; 9.1 at 13.1; 9.5 in the current 13.5 release notes | 12.9/13.0/13.1/current release notes; PTX 13.0 doc |
| Driver branch | CUDA 12.9 GA needs Windows driver >=576.02; 12.9 Update 1 >=576.57 | CUDA 13.0 = R580, 13.1 = R590, 13.2 = R595, 13.3 = R610, 13.4 = R615, 13.5 = R620; 13.x minimum >=580 | Current and 13.0 release notes, Table 2/3/4 |
| Installed driver compatibility | Driver 591.86 > 576.02; probe ran runtime 12090 | `nvidia-smi` reports `CUDA Version: 13.1` (R590 class). 13.0/13.1 features are covered; newer 13.x features requiring R595-R620 would need a newer driver | `nvidia-smi`; release-note driver tables |
| ABI statement | 12.x series | 13.0: "CUDA 13.0 is a new major version... guarantees ABI stability within the major version series"; 13.x is ABI-compatible with r580 and newer drivers | 13.0 release notes |
| Python / tooling generators | Project generators use PowerShell and Python 3.12.10 only; no CUDA binding | same | local environment |

### 4.2 Architecture support (the RTX 3090 is `sm_86`)

- CUDA 12.9: `nvcc --list-gpu-code` includes `sm_86` (measured, full list in section 2.4). It also supports much older architectures (sm_50 onward) and newer ones (sm_100, sm_101, sm_103, sm_120, sm_121).
- CUDA 13.0: "CUDA 13.0 supports all NVIDIA architectures from Turing through Grace Blackwell." (13.0 release notes). RTX 30 (Ampere, 8.6) is within that range.
- CUDA 13.0 removed offline compilation and library support only for **Maxwell, Pascal and Volta** ("Architecture support for Maxwell, Pascal, and Volta is considered feature-complete... Offline compilation and library support for these architectures have been removed in CUDA Toolkit 13.0"). This does not affect RTX 30 (Ampere).
- **Finding:** no architecture feature of the RTX 3090 requires CUDA 13. `sm_86` is supported by both lines, and CUDA 12.9 actually supports a wider set of older targets than CUDA 13.0.

### 4.3 PTX requirements and PTX 9.0 changes

- CUDA 12.9 emits PTX ISA 8.8 (measured). PTX 8.8 added targets `sm_103`, `sm_121`, family-specific targets (`sm_100f`, `sm_101f`, `sm_103f`, `sm_120f`, `sm_121f`), 256-bit `ld`/`st` operations and `tcgen05` extensions (PTX 13.0 doc, section 13.2).
- CUDA 13.0 uses PTX ISA 9.0. The PTX 9.0 change list (PTX ISA 13.0 doc, section 13.1 "Changes in PTX ISA Version 9.0") is: support for `sm_88`, `sm_110`, `sm_110f`, `sm_110a`; the `pragma enable_smem_spilling` pragma for shared-memory spilling of registers; the `pragma frequency` pragma; the `.blocksareclusters` directive; 32-bit length for `st.bulk`; and the `.abi_preserve` / `.abi_preserve_control` performance-tuning directives. It also renames `sm_{101,101f,101a}` to `sm_{110,110f,110a}`.
- CUDA 13.1 adds PTX ISA 9.1; the current CUDA 13.5 notes state "PTX ISA 9.5 is supported."
- **Used by the project:** none. No PTX is written or embedded in the project. The only PTX generated during this investigation was the throwaway probe's `.version 8.8` / `.target sm_86`, which the 12.9 driver loaded and ran. No CUDA 13 PTX requirement exists today.

### 4.4 Compiler capabilities and changes in CUDA 13.0

From the archived CUDA 13.0.0 release notes (section 2.3.2 "CUDA Compiler" and elsewhere):

- New in 13.0: `nvcc` `-jobserver` option (Linux only) to control thread usage under GNU Make; default fatbin compression changed to `--compress-mode=balance` using Zstd instead of LZ4; host compiler support added for Clang 20 and GCC 15; `libNVVM` updated to LLVM 20; `libNVPTXCompiler` and CUDA CRT split from NVCC; `ctadvisor` compile-time advisor tool added.
- Removed in 13.0: the deprecated `fatbinary -image` option; multi-device cooperative launch APIs (`cudaLaunchCooperativeKernelMultiDevice`, `cudaLaunchParam`, `this_multi_grid`, `multi_grid_group`); legacy texture/surface reference headers (`cuda_surface_types.h`, `cuda_texture_types.h`, `surface_functions.h`, `texture_fetch_functions.h`); several `cudaDeviceProp` fields (`clockRate`, `deviceOverlap`, `kernelExecTimeoutEnabled`, `computeMode`, `maxTexture1DLinear`, `memoryClockRate`, `singleToDoublePrecisionPerfRatio`, `cooperativeMultiDeviceLaunch`) and the `cudaDeviceAttr` types `cudaDevAttrCooperativeMultiDeviceLaunch` and `cudaDevAttrMaxTimelineSemaphoreInteropSupported`; host compilers Intel ICC 2021.7 and Microsoft Visual Studio 2017.
- Prototype changes: `cudaGraphKernelNodeCopyAttributes` now takes `hDst` then `hSrc`; `nvJitLinkCreate` options parameter is `const char * const *` instead of `const char **`.
- Legacy vector types `double4`, `long4`, `ulong4`, `longlong4`, `ulonglong4` are deprecated in favor of aligned variants `*_16a` / `*_32a` (planned for removal in CUDA 14.0).
- General changes: registers can additionally spill to shared memory (opt-in via `pragma enable_smem_spilling`); CUDA Runtime now uses contextless loading; CUDA Runtime rich error reporting added; all Windows userspace `.exe`/`.dll` files are signed; 32-byte alignment updates for vector types are described as improving load/store performance on Blackwell.

**Used by the project:** none of these are used. The probe deliberately avoids the removed `cudaDeviceProp` clock fields by calling `cudaDeviceGetAttribute(cudaDevAttrClockRate/...)`, which exists in both 12.9 and 13.x. The MSVC 14.44 / VS 2022 host compiler is newer than the dropped VS 2017 and compiled the 12.9 probe without error.

### 4.5 CUDA 13.1 and later additions

- CUDA 13.1 release notes ("New Features"): introduces **CUDA Tile** (CUDA Tile IR and the `cuTile` Python DSL), a new virtual instruction set for tile-based GPU code generation, including compiler pipeline, FATBIN format and driver updates. "The initial release targets Blackwell GPUs, with broader architecture support planned across the CUDA 13.x series." It also adds `CU_MEMCPY_FLAG_PREFER_OVERLAP_WITH_COMPUTE` for batched memcpy APIs, `tileiras` (Tile IR-to-SASS compiler), and the new CUDA Programming Guide.
- CUDA 13.2 and 13.3 archived release notes list new features under CUDA Developer Tools, CCCL, CUDA Python and CUDA Tile, plus library release notes (cuBLAS, cuFFT, cuSOLVER, cuSPARSE, Math, NPP, nvJPEG, etc.).
- CUDA 13.x library notes add new cuBLAS/cuFFT/cuSOLVER/cuSPARSE/Math/NPP/nvJPEG capabilities across 13.x. The project uses no CUDA math libraries, so none of this is a dependency.
- **Used by the project:** none. CUDA Tile's initial release targets Blackwell, not RTX 30 / `sm_86`; the project is not a tile-IR consumer.

### 4.6 Windows packaging

The archived CUDA 13.0.0 release notes state "Starting with CUDA 13.0, the Windows display driver is no longer bundled with the CUDA Toolkit." The current (13.5) release notes say "The NVIDIA driver is no longer bundled with the CUDA Toolkit - on Windows starting with CUDA 13.1, and on Linux starting with CUDA 13.4." Either way, it is an installer/packaging change, not a runtime requirement: this machine already has driver 591.86 installed, and CUDA 12.9's probe ran against it.

## 5. Feature-by-feature compatibility matrix for this project

"Used now?" is measured against commit `b5a65b5` (section 1). CUDA 12.9 status is measured where indicated; CUDA 13.x status is from NVIDIA documentation (not run here).

| Capability / API / library | Used by project now? | CUDA 12.9 | CUDA 13.x | Would CUDA 12.9 break anything? |
|---|---|---|---|---|
| AV2 encoder algorithm (pinned AVM v1.0.0) | Yes, CPU reference under `third_party/avm/` | No CUDA involved; AVM is `LANGUAGES C CXX ASM` | No CUDA involved | No |
| CUDA C/C++ compiler (`nvcc`) targeting `sm_86` | No | Measured PASS: V12.9.41, `-arch=sm_86`, 8 registers, 0 spills | Supports Turing through Grace Blackwell, includes `sm_86` (docs) | No technical blocker measured |
| CUDA Runtime API (memory, kernel launch, device query) | No (throwaway probe only) | Measured PASS with 12.9.41 runtime 12090 | Available (CUDA 13 docs); not run here | No |
| CUDA Driver API (`cuInit`, `cuCtxCreate`, `cuModuleLoadData`, `cuLaunchKernel`, `cuCtxSynchronize`, memory APIs) | Planned `l2_gpurt` only; not implemented | Measured PASS with driver API 13010 | Available; CUDA 13.0 notes mention CUDA Runtime contextless loading, not removal of driver APIs used here (not run) | No |
| PTX generation and PTX JIT (`cuModuleLoadData`) | No; planned by `l2_gpurt` via NVRTC/driver API | Measured PASS: 12.9.41 emits PTX 8.8 (`sm_86`), driver JIT loads and runs it | PTX 9.0 at 13.0, 9.1 at 13.1, 9.5 at 13.5 (docs) | No |
| NVRTC (`nvrtc.h`, `nvrtc64_*`) | Planned `l2_gpurt` only; not implemented | Standard CUDA 12.9 component (NVRTC 12.9 docs). NOT present in this machine's partial 12.9 install: probe fails `C1083: Cannot open include file: 'nvrtc.h'` | Available (NVRTC 13.0 docs fetched) | Only local install gap today; version itself supports NVRTC |
| Target GPU `sm_86` (RTX 3090, 24 GiB, CC 8.6) | Yes, target hardware | Listed in `nvcc --list-gpu-code`; probe ran PASS | Supported ("Turing through Grace Blackwell") | No |
| CUDA Runtime version check >= 13.0 (policy gate) | Yes, as policy in `AGENTS.md` section 9 | Runtime 12090 fails a `>= 13000` check | Satisfies it | Policy gate would report non-compliance; no compile/runtime error in hardware |
| CUDA 13.0 PTX 9.0 features (sm_88/sm_110 targets, smem spilling pragma, frequency pragma, `.blocksareclusters`, 32-bit `st.bulk`, ABI preserve directives) | No | Not available (PTX 8.8) | Available in 13.0+ | Only if future code adopts them; not used today |
| CUDA 13.0 aligned vector types (`*_16a`, `*_32a`) | No | Absent from CUDA 12.9 include tree (searched `double4_16a`/`double4_32a`: NONE) | New aligned variants per 13.0 release notes | Only if future code uses them; not used today |
| CUDA 13.0 removed legacy APIs (old texture/surface reference headers, multi-device cooperative launch, removed `cudaDeviceProp` fields) | No | Present in 12.9 (headers measured present) | Removed | Code written to old 12.9 APIs can break on 13, not the reverse; project uses none |
| CUDA 13.1 CUDA Tile / cuTile / `tileiras` | No | Not available | Introduced 13.1; initial release targets Blackwell only | No impact on RTX 30; not used |
| cuBLAS / cuBLASLt | No | Local 12.9 has `cublas64_12.dll`, `cublasLt64_12.dll`, `nvblas64_12.dll` and import libs; not used | Shipped in 13.x with new features (docs) | No |
| cuFFT, cuRAND, cuSOLVER, cuSPARSE, NPP, nvJPEG, CUDA Math | No | Standard 12.9 libraries; not installed locally (partial install) and not used | Shipped in 13.x with new features (docs) | No |
| CCCL / CUB / Thrust / libcu++ | No | `include\cub\cub.cuh` present in 12.9; not used | Shipped in 13.x (13.x release notes mention CCCL updates) | No |
| Cooperative Groups | No | `include\cooperative_groups.h` present; not used | Shipped; multi-device launch APIs removed in 13.0 | No |
| WMMA / Tensor Core headers (`mma.h`) | No | `include\mma.h` present; RTX 3090 is Ampere and supports Tensor Cores; not used | Shipped; no project code uses it | No |
| CUDA Graphs | No | Available in 12.9; not used | Available; 13.0 changed `cudaGraphKernelNodeCopyAttributes` prototype | No |
| BF16/FP16 intrinsics (`cuda_fp16.h`, `cuda_bf16.h`) | No | Present in 12.9 include tree; not used | Shipped | No |
| NVML | No | Driver-provided NVML; not used by project | Same; not used | No |
| Nsight / profilers / Compute Sanitizer | No | Developer tools; not runtime dependencies | Updated; not runtime dependencies | No |
| Windows display driver | Driver 591.86 already installed | CUDA 12.9 GA requires >=576.02 Windows; 591.86 satisfies | 13.x requires >=580; installed driver reports CUDA 13.1. Newer 13.2-13.5 features may need R595-R620 drivers per current notes | No for 13.0/13.1; driver update may be needed for latest 13.x features |
| Host compiler (VS 2022 17.14.33, MSVC 14.44) | Yes for host/CPU builds | Measured: nvcc 12.9.41 + cl 14.44 compiled both probes | VS 2017/ICC dropped; VS 2022 is supported (docs; not run) | No |
| Python 3.12 / PowerShell generators | Yes, tooling | Independent of CUDA | Independent of CUDA | No |

## 6. What would actually break if CUDA 12.9 were used

### 6.1 Today (commit `b5a65b5`)

1. **Project build:** nothing. There is no project CMake, no `.cu` source, no CUDA target, no test.
2. **Reference AVM build/run:** nothing CUDA-related. AVM is CPU-only C/C++; its configure failure on this machine is about missing `bash`/`patch`/`perl`/`yasm` on PATH (recorded in `AGENTS.md` section 6.2), not about CUDA.
3. **Hardware/runtime:** nothing technical. CUDA 12.9.41 compiled and ran `sm_86` code on the RTX 3090; driver 591.86 is newer than the >=576.02 minimum.
4. **Policy:** a CUDA 12.9 build would violate the owner-declared CUDA 13.0+ floor in `AGENTS.md` section 9 ("Software floor: CUDA 13.0 or higher, per the owner. CUDA 12.2/12.9 present on this machine are NOT the project target. Do not silently build with CUDA 12.9 and call it compliant."). Any CUDA test run without a >=13 toolkit is required to print a `SKIP:` line rather than silently fall back. Therefore "nothing breaks technically" is NOT permission to downgrade the requirement.

### 6.2 Future code that would actually break on 12.9

These are CUDA 13-only capabilities confirmed from NVIDIA's release notes (section 4). None is used now:

- PTX ISA 9.0+ features listed in section 4.3 (for example shared-memory register spilling via `pragma enable_smem_spilling`, `.blocksareclusters`, 32-bit `st.bulk`, `.abi_preserve*`, `pragma frequency`), or any later 13.x PTX feature (9.1/9.5). PTX 9.0 also adds `sm_88` and `sm_110*` targets, which are not RTX 30 hardware anyway.
- CUDA 13.0 aligned vector types (`double4_16a`, `double4_32a`, etc.) and any other API surface introduced after 12.9.
- CUDA 13.1+ CUDA Tile / cuTile / `tileiras`; initial release targets Blackwell GPUs, not `sm_86`.
- Anything relying on a 13.x library fix or feature in cuBLAS/cuFFT/cuSOLVER/cuSPARSE/NPP/nvJPEG/CCCL. The project uses none of those libraries today.

Conversely, code written from CUDA 13-only headers may use APIs removed or changed in 13.0 (section 4.4) and therefore may fail to compile on 12.9; keeping the project on 13+ avoids that class of drift.

### 6.3 Local installation gaps that would break a build today

- **No CUDA 13.x toolkit** is installed, so the project's own CUDA 13+ tests could not build or run on this machine yet.
- **The installed CUDA 12.9 lacks NVRTC**, so even a 12.9 experiment with the planned `l2_gpurt` NVRTC path would fail at `#include <nvrtc.h>` until the NVRTC component is installed. The driver API + PTX JIT path works (probe PASS).
- **Driver 591.86 reports CUDA 13.1.** It satisfies the CUDA 13.0 floor and can run 13.x applications through minor-version compatibility, but per the current release notes, features introduced in 13.2/13.3/13.4/13.5 may require the R595/R610/R615/R620 driver branches.
- **Perl, yasm, nasm, bash, patch, sh, clang-format** are not on PATH; this blocks the AVM reference build (not CUDA).

## 7. Direct conclusions

1. **The CUDA 13+ requirement is a policy/chosen minimum toolchain version at this time, not an established technical dependency.** Evidence: zero CUDA source/build/library/API usage in the project (section 1.2); CPU-only AVM reference (section 1.3); both CUDA 12.9 and CUDA 13.x support `sm_86` (sections 2.4, 4.2); CUDA 12.9 compiled and ran both a runtime-API kernel and a driver-API PTX JIT kernel on the RTX 3090 (section 3).
2. **There are no "specific CUDA 13 features AV2 requires" yet.** The list is empty because no CUDA code exists. When the first CUDA slice is written, its report must name any CUDA 13-specific feature it uses; until then the requirement rests on the owner's directive.
3. **CUDA 12.9 has equivalent core functionality for the planned `l2_gpurt` shape** (NVRTC + driver API), with the caveat that this machine's 12.9 install is missing the NVRTC component and no NVRTC 12.9 execution was measured here.
4. **The requirement is not changed.** `AGENTS.md` section 9 continues to require CUDA 13.0+ and to forbid silently treating CUDA 12.9 as compliant. This report records that the evidence does not show a technical impossibility for 12.9; it does not authorize a downgrade.
5. **Before any CUDA 13 project slice**, install a CUDA 13.x toolkit (not done here; global toolchain changes are outside a slice), then record `nvcc --version`, `nvcc --list-gpu-code`, and a CUDA 13 build/run of the same probes under `build/cuda_probe/`. If the owner later wants to evaluate 12.9 as a supported minimum, that is a separate explicit decision that would need the partial install completed (NVRTC) and a re-check of every CUDA 13-only feature actually adopted.

## 8. Addendum 2026-12-27: owner decision to target Vulkan

After this report was produced, the owner directed the project to target **Vulkan** instead of CUDA. The project working agreement (`AGENTS.md` sections 1 and 9) now specifies Vulkan compute with SPIR-V shaders on RTX 30 series and newer GPUs. The CUDA 13+ requirement discussed in sections 0-7 is therefore superseded by that owner decision, and the conclusion "the requirement stays in force until the owner changes it" now applies to the Vulkan target.

No measurements or findings in sections 1-7 were rewritten. This addendum is fixed forward so the earlier evidence remains intact. For the record, measured on the same day: `vulkan-1.dll` 1.4.321.0 and `vulkaninfo.exe` 1.4.321.0 are present; `vulkaninfo --summary` reports Vulkan Instance Version 1.4.321 and GPU0 apiVersion 1.4.325, driverVersion 591.86.0.0, driverInfo 591.86, discrete GPU, `NVIDIA GeForce RTX 3090`. Vulkan build tools (`glslc`, `glslangValidator`, `dxc`) and `VULKAN_SDK` were not installed.
