# Vulkan benchmark harness run - expanded to 24 cases (2026-12-28)

- **Status:** PASS. `tools/bench/av2vk_bench` now covers 24 timed paths (the original 15 plus 9 newer kernel cases). Every timed path is verified against its committed AVM golden before timing. All 24 passed on the RTX 3090.
- **Nature of this change:** benchmark-harness coverage expansion only. It is not a performance optimization; no before/after speedup is claimed. All numbers are Phase-1 per-call latencies including Vulkan pipeline/buffer creation and synchronous wait.
- **Device identity from the run:**
  - `device: name="NVIDIA GeForce RTX 3090" api=1.4.325 driver=0x93d58000 vendor=0x10de device=0x2204 discrete=1 compute_queue_family=0 device_local_bytes=25503465472`
  - `nvidia-smi: NVIDIA GeForce RTX 3090, 591.86, 40, 210 MHz, 405 MHz, 20.08 W`
- **New benchmark cases (9):**
  - `vk_fdct32x32`: `HighbdFdct32x32` on golden case 4 (lcg, stride 35), verified against 1,024 AVM coefficients.
  - `vk_fdct64x64`: `HighbdFdct64x64` on golden case 4 (lcg, stride 67), verified against 1,024 packed AVM coefficients.
  - `vk_idct32x32_add`: `HighbdIdct32x32Add` on golden case 2 (bd12, stride 35), verified over the full 32x35 destination plane.
  - `vk_idct64x64_add`: `HighbdIdct64x64Add` on golden case 2 (bd12, stride 67), verified over the full 64x67 destination plane.
  - `vk_idtx_forward_32x32`: `HighbdIdtxForward` on golden case 6 (`idtx_32x32_bd10`, stride 33).
  - `vk_idtx_inverse_32x32`: `HighbdIdtxInverseAdd` on golden case 6, verified over the full 32x33 destination plane.
  - `vk_idtx_forward_8x16`: `HighbdIdtxForward2D` on golden case 6 (`idtx_8x16_bd8`, stride 11).
  - `vk_cfl_luma_32x32`: `HighbdCflPredictLuma` on golden case 4 (`cfl_luma_32x32_f1_bd8_a0`), verified over the full 32x35 destination plane.
  - `vk_intra_directional_64x64`: `HighbdDrIntraPredictor` on golden case 8 (`z2_a157_64x64_bd12_luma`), verified over the full 64x64 prediction.
- **Measured output (complete, command `build\tools\bench\Release\av2vk_bench.exe`, saved copy `build/reports/benchmark_2026-12-28.txt`):**

```
AV2 Vulkan encoder benchmark harness (tools/bench/av2vk_bench)
device: name="NVIDIA GeForce RTX 3090" api=1.4.325 driver=0x93d58000 vendor=0x10de device=0x2204 discrete=1 compute_queue_family=0 device_local_bytes=25503465472
note: Phase-1 per-call latency includes Vulkan pipeline/buffer creation and synchronous wait.
nvidia-smi: NVIDIA GeForce RTX 3090, 591.86, 40, 210 MHz, 405 MHz, 20.08 W

vk_fill_1024                 iters=  20 min=   0.5626 ms median=   0.5951 ms mean=   0.5951 ms max=   0.6777 ms
vk_satd_1024                 iters=  20 min=   0.6958 ms median=   0.7847 ms mean=   0.7797 ms max=   0.8759 ms
vk_sad_256x256               iters=  20 min=   1.2676 ms median=   1.3437 ms mean=   1.3576 ms max=   1.6755 ms
vk_fdct4x4                   iters=  20 min=   0.7855 ms median=   0.8240 ms mean=   0.8449 ms max=   0.9883 ms
vk_fdct8x8                   iters=  20 min=   0.8531 ms median=   0.9829 ms mean=   1.0150 ms max=   1.6500 ms
vk_fwht4x4                   iters=  20 min=   0.7580 ms median=   0.8454 ms mean=   0.8417 ms max=   0.9840 ms
vk_dc_pred_4x4_bd8           iters=  20 min=   0.9019 ms median=   0.9649 ms mean=   0.9624 ms max=   1.0185 ms
vk_intra_paeth_4x4           iters=  20 min=   0.9766 ms median=   1.0214 ms mean=   1.0840 ms max=   2.1101 ms
vk_intra_dc128_4x4_bd8       iters=  20 min=   0.9644 ms median=   1.0174 ms mean=   1.0645 ms max=   1.9404 ms
vk_quantize_adaptive_n16     iters=  20 min=   1.1970 ms median=   1.2533 ms mean=   1.2887 ms max=   1.7982 ms
vk_iwht4x4                   iters=  20 min=   0.7366 ms median=   0.7867 ms mean=   0.7853 ms max=   0.8368 ms
vk_idct4x4_add               iters=  20 min=   0.7527 ms median=   0.7833 ms mean=   0.7885 ms max=   0.8663 ms
vk_idct8x8_add               iters=  20 min=   0.8326 ms median=   0.8624 ms mean=   0.8710 ms max=   0.9686 ms
pipeline_encode_block_4x4    iters=  20 min=   3.7455 ms median=   3.8747 ms mean=   3.9070 ms max=   4.6496 ms
pipeline_encode_frame_16x16  iters=   5 min=  61.1445 ms median=  62.5488 ms mean=  63.0185 ms max=  65.0016 ms
vk_fdct32x32                 iters=  10 min=   0.8931 ms median=   0.9493 ms mean=   0.9381 ms max=   0.9638 ms
vk_fdct64x64                 iters=   5 min=   1.0936 ms median=   1.1261 ms mean=   1.5496 ms max=   3.2633 ms
vk_idct32x32_add             iters=  10 min=   1.1764 ms median=   1.2179 ms mean=   1.4609 ms max=   3.0502 ms
vk_idct64x64_add             iters=   5 min=   1.6974 ms median=   1.7188 ms mean=   1.7196 ms max=   1.7370 ms
vk_idtx_forward_32x32        iters=  10 min=   0.9048 ms median=   0.9316 ms mean=   0.9470 ms max=   1.0151 ms
vk_idtx_inverse_32x32        iters=  10 min=   1.0597 ms median=   1.0978 ms mean=   1.1100 ms max=   1.1911 ms
vk_idtx_forward_8x16         iters=  10 min=   0.7684 ms median=   0.7978 ms mean=   0.7928 ms max=   0.8073 ms
vk_cfl_luma_32x32            iters=   5 min=   1.5222 ms median=   1.5265 ms mean=   1.5519 ms max=   1.6356 ms
vk_intra_directional_64x64   iters=   5 min=   1.6013 ms median=   1.6345 ms mean=   1.6310 ms max=   1.6451 ms
BENCH RESULT: PASS (24 benchmarks, all timed paths verified against AVM goldens)
```

- **Limits:** benchmark cases time primitive dispatches (and the two original composed pipelines); they do not yet include the 8x16/16x8 DCT 2D, 16x16/32x32 IDTX composed paths, or the frame-level mode/directional/YUV encoders. Phase-2 optimization has not started; per-call latency includes Vulkan setup and synchronous wait.
