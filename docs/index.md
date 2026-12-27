# Documentation index

Every project doc gets exactly one one-line description here, per `AGENTS.md`.
At bootstrap this tree contains the root `README.md` (the front door) and the
record documents below; the other readable docs (`docs/development.md`,
`docs/project_status.md`) and the remaining record docs are planned and do not
exist yet.

| Doc | What it is |
|---|---|
| [README.md](../README.md) | The front door: what av2vk is, where it stands today, and how to build and test it. |
| [cuda_toolchain_compatibility_2026-12-27.md](cuda_toolchain_compatibility_2026-12-27.md) | Historical: evidence-based investigation of CUDA 12.9 vs CUDA 13.x, preceding the owner's 2026-12-27 decision to target Vulkan. It records what CUDA the project actually used (none), measured CUDA 12.9.41 runtime/driver probes on the RTX 3090, documented CUDA 13.x differences, and whether CUDA 13+ was a technical dependency or a chosen minimum toolchain. The current GPU API target is Vulkan compute (see `AGENTS.md` sections 1 and 9). |
| [reference_tooling_2026-12-27.md](reference_tooling_2026-12-27.md) | Record for the spec-table code generator (`tools/codegen/av2_spec_tables.py`) and parity gap locator (`tools/parity_gap/parity_gap.py`): what they generate/inventory, how completeness and tamper detection are verified, and measured generation/scan speeds. |
| [avm_satd_golden_2026-12-27.md](avm_satd_golden_2026-12-27.md) | First real AV2 primitive on Vulkan: `avm_satd_c` bit-exact parity, AVM-linked golden generator, 6 golden cases, RED/GREEN evidence and limits. |
| [avm_sad_gpu_2026-12-27.md](avm_sad_gpu_2026-12-27.md) | Second AV2 primitive family on Vulkan: AVM high-bit-depth SAD (`avm_highbd_sad<W>x<H>_c`) bit-exact for all 35 AVM sizes, with AVM-linked golden generator and measured RED/GREEN evidence. |
| [avm_entropy_writer_2026-12-27.md](avm_entropy_writer_2026-12-27.md) | First host-side codec component: `l7_entropy` `EntropyWriter` port of AVM's `od_ec` range encoder, `update_cdf` and `avm_writer` helpers, verified byte- and bit-exact on 4 AVM golden cases. |
| [avm_fdct4x4_gpu_2026-12-27.md](avm_fdct4x4_gpu_2026-12-27.md) | First AV2 transform on Vulkan: `avm_fdct4x4_c` bit-exact parity, AVM-linked golden generator with 6 cases, 64-bit shader arithmetic, and RED/GREEN evidence. |
| [avm_dc_pred_gpu_2026-12-27.md](avm_dc_pred_gpu_2026-12-27.md) | AV2 high-bit-depth DC intra prediction on Vulkan: all 25 AVM sizes x bit depths 8/10/12 bit-exact, with square/rectangular AVM semantics, AVM-linked golden generator, and RED/GREEN evidence. |
| [avm_bitwriter_2026-12-27.md](avm_bitwriter_2026-12-27.md) | `l8_bitstream`: port of AVM `bitwriter_buffer` (all `avm_wb_*` functions), OBU header/ULEB-size/trailing-bit helpers, with AVM-linked golden generator (6 byte cases, 29 count cases) and measured RED/GREEN evidence. |
| [avm_quantize_gpu_2026-12-27.md](avm_quantize_gpu_2026-12-27.md) | Quantization on Vulkan: `avm_highbd_quantize_b_c` bit-exact for qcoeff, dqcoeff and eob on 5 AVM golden cases (16-1024 coefficients, log_scale 0-2), with 64-bit shader math and RED/GREEN evidence. |
| [avm_quantize_adaptive_gpu_2026-12-27.md](avm_quantize_adaptive_gpu_2026-12-27.md) | Adaptive quantization on Vulkan: AVM adaptive/32x32/64x64 variants, rounded-zbin fix, odd-zbin cases, all-zero and crafted `SKIP_EOB_FACTOR_ADJUST` cases, 7 golden cases bit-exact. |
| [avm_reference_build_2026-12-27.md](avm_reference_build_2026-12-27.md) | Record of building the pinned AVM v1.0.0 CPU oracle on this machine: no-space junction workaround, measured configure/build results, `avmenc`/`avmdec` smoke run with reproducible hashes, and historical first-attempt failures. |
| [avm_iwht4x4_gpu_2026-12-27.md](avm_iwht4x4_gpu_2026-12-27.md) | First inverse transform on Vulkan: lossless 4x4 inverse Walsh-Hadamard (`av2_highbd_iwht4x4_16_add_c` / `_1_add_c`) bit-exact on 12 AVM cases (eob 0/1/2/16 x bit depth 8/10/12), with AVM-linked golden generator and RED/GREEN evidence. |
| [avm_idct4x4_gpu_2026-12-27.md](avm_idct4x4_gpu_2026-12-27.md) | General non-lossless 4x4 inverse DCT_DCT + add on Vulkan: `inv_txfm_c` TX_4X4 path bit-exact on 6 AVM cases (bd 8/10/12, zero, clip hi/lo), with `TxfmParam` AVM golden generator and RED/GREEN evidence. |
| [avm_fdct8x8_gpu_2026-12-27.md](avm_fdct8x8_gpu_2026-12-27.md) | Forward 8x8 DCT on Vulkan: `avm_highbd_fdct8x8_c` bit-exact on 6 AVM golden cases with 64-bit intermediates, AVM-linked golden generator and RED/GREEN evidence. |
| [avm_idct8x8_gpu_2026-12-27.md](avm_idct8x8_gpu_2026-12-27.md) | General 8x8 inverse DCT_DCT + add on Vulkan: `inv_txfm_c` TX_8X8 path bit-exact on 6 AVM cases (bd 8/10/12, zero, clip hi/lo), with `TxfmParam` AVM golden generator and RED/GREEN evidence. |
| [avm_bitstream_container_2026-12-27.md](avm_bitstream_container_2026-12-27.md) | `l8_bitstream` OBU framing (`AppendObu`) and IVF container (`MakeIvfHeader`, `AppendIvfFrame`), verified by reproducing the pinned AVM 182-byte IVF output and its 3-OBU 138-byte AV2 payload exactly. |
| [avm_block_encode_2026-12-27.md](avm_block_encode_2026-12-27.md) | Composed Vulkan encoder path (`l6_pipeline` `EncodeIntraBlock4x4`): DC predict -> residual -> FDCT4x4 -> non-adaptive/adaptive quantize -> IWHT4x4 or IDCT4x4 reconstruct, bit-exact with an AVM CPU composition on 10 cases (lossless/non-lossless, eob 16/15/1/0). |
| [avm_intra_modes_gpu_2026-12-27.md](avm_intra_modes_gpu_2026-12-27.md) | Additional AV2 intra predictors on Vulkan: Paeth, Smooth, Smooth-V, Smooth-H across all 25 AVM sizes (100 cases) bit-exact, with edge layout, AVM-linked golden generator and RED/GREEN evidence. |
| [avm_dc_edge_gpu_2026-12-27.md](avm_dc_edge_gpu_2026-12-27.md) | Availability-aware DC boundary predictors on Vulkan: `dc_128`, `dc_left`, `dc_top` across all 25 AVM sizes and bit depths (125 cases) bit-exact, with AVM-linked golden generator and RED/GREEN evidence. |
