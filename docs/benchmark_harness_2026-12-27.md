# Benchmark harness and first measured baseline (2026-12-27)

- **Tool:** `tools/bench/av2_bench.cpp`, CMake target `av2vk_bench` (defined in `tools/bench/CMakeLists.txt`, added from the root [CMakeLists.txt](../../CMakeLists.txt)).
- **Status:** EXISTS and PASS. **Not a CTest target**, per `AGENTS.md` section 10.
- **Build:** `cmake --build build --config Release --target av2vk_bench`
- **Run:** `build\tools\bench\Release\av2vk_bench.exe [--iterations N] [--warmup W] [--filter substring] [--list]`
- **Device identity printed at run time:** Vulkan device name, API version, driver version, vendor/device IDs, discrete flag, compute queue family, device-local bytes; plus `nvidia-smi --query-gpu=name,driver_version,temperature.gpu,clocks.sm,clocks.mem,power.draw --format=csv,noheader`.
- **Correctness before timing:** every benchmark's operation is run once and compared against its committed AVM v1.0.0 golden before timing starts. A verification failure fails the whole run (`BENCH RESULT: FAIL`). The benchmark covers 15 operations: `vk_fill_1024`, `vk_satd_1024`, `vk_sad_256x256`, `vk_fdct4x4`, `vk_fdct8x8`, `vk_fwht4x4`, `vk_dc_pred_4x4_bd8`, `vk_intra_paeth_4x4`, `vk_intra_dc128_4x4_bd8`, `vk_quantize_adaptive_n16`, `vk_iwht4x4`, `vk_idct4x4_add`, `vk_idct8x8_add`, `pipeline_encode_block_4x4`, `pipeline_encode_frame_16x16`.
- **Important caveat:** these are Phase-1 per-call latencies. Each call currently creates and destroys its Vulkan pipeline, descriptor pool, buffers and memory, and waits synchronously for the queue. They include Vulkan setup and wait overhead and do NOT represent steady-state kernel throughput or the speed of reusable command buffers/pipelines. They are the "before" baseline for Phase 2 optimization.

## Full measured output (2026-12-27)

Command: `& build\tools\bench\Release\av2vk_bench.exe`

```
AV2 Vulkan encoder benchmark harness (tools/bench/av2vk_bench)
device: name="NVIDIA GeForce RTX 3090" api=1.4.325 driver=0x93d58000 vendor=0x10de device=0x2204 discrete=1 compute_queue_family=0 device_local_bytes=25503465472
note: Phase-1 per-call latency includes Vulkan pipeline/buffer creation and synchronous wait.
nvidia-smi: NVIDIA GeForce RTX 3090, 591.86, 43, 1695 MHz, 9751 MHz, 37.73 W

vk_fill_1024                 iters=  20 min=   0.6086 ms median=   0.6863 ms mean=   0.7150 ms max=   0.9206 ms
vk_satd_1024                 iters=  20 min=   0.7933 ms median=   0.9576 ms mean=   0.9781 ms max=   1.3098 ms
vk_sad_256x256               iters=  20 min=   1.2023 ms median=   1.5796 ms mean=   1.6127 ms max=   2.4237 ms
vk_fdct4x4                   iters=  20 min=   0.9127 ms median=   1.1903 ms mean=   1.2497 ms max=   2.2903 ms
vk_fdct8x8                   iters=  20 min=   0.9930 ms median=   1.1879 ms mean=   1.2383 ms max=   1.5556 ms
vk_fwht4x4                   iters=  20 min=   0.8913 ms median=   1.0503 ms mean=   1.0818 ms max=   1.3829 ms
vk_dc_pred_4x4_bd8           iters=  20 min=   1.0723 ms median=   1.2817 ms mean=   1.3237 ms max=   1.7871 ms
vk_intra_paeth_4x4           iters=  20 min=   1.0788 ms median=   1.2678 ms mean=   1.3442 ms max=   1.9190 ms
vk_intra_dc128_4x4_bd8       iters=  20 min=   1.1038 ms median=   1.4058 ms mean=   1.4552 ms max=   2.4222 ms
vk_quantize_adaptive_n16     iters=  20 min=   1.4350 ms median=   1.6202 ms mean=   1.6646 ms max=   2.0807 ms
vk_iwht4x4                   iters=  20 min=   0.8144 ms median=   1.1348 ms mean=   1.1411 ms max=   2.1345 ms
vk_idct4x4_add               iters=  20 min=   0.8744 ms median=   1.0370 ms mean=   1.0913 ms max=   1.4462 ms
vk_idct8x8_add               iters=  20 min=   0.8814 ms median=   1.1279 ms mean=   1.1258 ms max=   1.6667 ms
pipeline_encode_block_4x4    iters=  20 min=   4.6165 ms median=   5.4373 ms mean=   5.4018 ms max=   6.2962 ms
pipeline_encode_frame_16x16  iters=   5 min=  84.4248 ms median=  87.0292 ms mean=  86.4091 ms max=  87.9320 ms
BENCH RESULT: PASS (15 benchmarks, all timed paths verified against AVM goldens)
```

Summary of medians: a single Vulkan kernel dispatch currently costs roughly 0.69-1.62 ms per call (dominated by per-call Vulkan setup/wait in this Phase-1 design); the 4x4 composed encode path is 5.44 ms per block; the 16x16 frame loop (16 blocks) is 87.03 ms. The measured SM clock was 1695 MHz and memory clock 9751 MHz during this run; no clock locking was applied.

## Notes for future optimization rounds

- These numbers are deliberately from the unoptimized, correctness-first design. `AGENTS.md` section 10 still requires a before/after measurement with this harness (same config, same machine, clocks recorded) for every performance change.
- There is no bitstream-level or full encoder benchmark yet because the encoder does not yet emit an AV2 bitstream.
