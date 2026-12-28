# Committed AVM reference artifacts

These binary files were produced by the pinned AVM v1.0.0 reference software (`third_party/avm`, tag `v1.0.0`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`) built on 2026-12-27 per `docs/avm_reference_build_2026-12-27.md`.

| File | Bytes | SHA-256 | What it is |
|---|---:|---|---|
| `avm_ref_64x64_qp40_input.yuv` | 6144 | `0614a5bc6199e6dadbaf8d18eb73a93b7d6d32f653cbf99185a80762518c8d4f` | Deterministic 64x64 I420 one-frame gradient input. |
| `avm_ref_64x64_qp40.ivf` | 182 | `ec3afe0f862af1f565752aeff0a70ea42d384c4c795b3d911c8934ef490da0cb` | IVF output of the reference encode below. |
| `avm_ref_64x64_qp40_fullhdr.ivf` | 191 | `15a81471a24cc8c50da96f71cccc2557405636054f0d8229fb9e3937c6726815` | Same encode with `--full-still-picture-hdr` (single_picture_header_flag = 0; sequence-header payload 19 bytes). |
| `avm_ref_16x16_lossless_input.yuv` | 384 | `5e407cd54438d69dfb4dbe2e473c6628efdfe09d11297628d59e2412a1b05d7a` | Deterministic 16x16 I420 one-frame input used for the lossless header artifact. |
| `avm_ref_16x16_lossless.ivf` | 146 | `ae9e9d20afd4eac5bd787869a34968d5f14e6d4a6b1d9857f37a0ee1242d80b0` | IVF output of the 16x16 `--lossless=1 --qp=0` reference encode (frame header 21 bits, data `ee8000`). |
| `avm_ref_16x16_gray128_lossless_input.yuv` | 384 | `f83545d43c6939ec393b6b8310959b6174fd764b08a12fc22d908408a7e6a43e` | Flat 16x16 I420 input, all bytes 128. |
| `avm_ref_16x16_gray128_lossless.ivf` | 66 | `a4469fa8bf423d278f569a797556fc80729bb6ff7d13347456545a337f17b690` | IVF output of the flat-gray 16x16 lossless encode; frame OBU payload `e200001140` (19-bit header `e20000`, 2 tile bytes `11 40`). |
| `avm_ref_32x32_gray128_lossless_input.yuv` | 1536 | `9b597b9297048e5384369c82edb61b3bb5d3b847d2286c45b8a55afe4f813c0a` | Flat 32x32 I420 input, all bytes 128. |
| `avm_ref_32x32_gray128_lossless.ivf` | 66 | `c0fea9f1ae22073faace3c34fbfbd4e40566cf7caa0960bd5bb374ca5e9fd130` | IVF output of the flat-gray 32x32 lossless encode; tile bytes `1a f4`. |
| `avm_ref_64x64_gray128_lossless_input.yuv` | 6144 | `cb11e05cb5da949c0e0f5b5a7cb310df35a96a22c45d1ada70d950859fe697d1` | Flat 64x64 I420 input, all bytes 128. |
| `avm_ref_64x64_gray128_lossless.ivf` | 67 | `0a7e03a2acbe24a2e1ed3aa09ce059733280df371a30985f513f5ceb945d1dbb` | IVF output of the flat-gray 64x64 lossless encode; tile bytes `1f 97 88`. |

Reference command (run twice on 2026-12-27; both runs produced byte-identical output):

```powershell
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=64 --height=64 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=40 --lag-in-frames=0 --ivf --output=build\avm_ref_smoke\out_1.ivf build\avm_ref_smoke\input_64x64.yuv
build\avm_ref\Release\avmdec.exe --codec=av2 --i420 --output=build\avm_ref_smoke\decoded.yuv build\avm_ref_smoke\out_1.ivf
```

The 182-byte IVF file is 32-byte IVF file header + 12-byte frame header + 138-byte AV2 payload. `dump_obu.exe` reports 3 OBUs in the payload: `OBU_TEMPORAL_DELIMITER`, `OBU_SEQUENCE_HEADER`, `OBU_CLOSED_LOOP_KEY (new frame)`. The payload uses the layout observed from the AVM decoder/encoder: `[ULEB128 size including header+payload][OBU header][payload]`.

The full-header artifact was produced with the same command plus `--full-still-picture-hdr` and `--output=build\avm_ref_smoke\out_fullhdr.ivf`. Its payload is 147 bytes (IVF 32 + frame header 12 + 147 = 191); the sequence-header OBU payload is 19 bytes instead of 11.

The 16x16 lossless artifact was produced on 2026-12-28 with the same pinned `avmenc.exe`:

```powershell
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=16 --height=16 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\out_16_lossless_real.ivf build\avm_exp\in_16x16.yuv
```

It was copied to `tests/goldens/avm_ref_16x16_lossless.ivf` (SHA-256 `ae9e9d20afd4eac5bd787869a34968d5f14e6d4a6b1d9857f37a0ee1242d80b0`). Its `OBU_CLOSED_LOOP_KEY` payload begins with the 21-bit frame header `ee8000` (first_tile_group bit plus the uncompressed header).

The flat-gray 16x16 lossless artifact was produced on 2026-12-28 with the same pinned `avmenc.exe`:

```powershell
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=16 --height=16 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=0 --lossless=1 --lag-in-frames=0 --ivf --output=build\avm_probe\gray16_l0.ivf build\avm_probe\gray16.yuv
```

The input is 384 bytes of value 128. It was copied to `tests/goldens/avm_ref_16x16_gray128_lossless_input.yuv` and the output to `tests/goldens/avm_ref_16x16_gray128_lossless.ivf` (66 bytes; SHA-256 `a4469fa8bf423d278f569a797556fc80729bb6ff7d13347456545a337f17b690`). Its frame payload is `e200001140`. The pinned `avmdec.exe --codec=av2 --i420` decodes it back to the exact 384-byte input (all 128). The project function `av2vk::EncodeFlatGray16x16LosslessIvf` reproduces this IVF byte-for-byte using the project entropy writer and AVM default CDF entries; see `docs/avm_tile_writer_gpu_2026-12-28.md`.

Flat-gray 32x32 and 64x64 artifacts were produced the same way (`--width=32 --height=32` / `--width=64 --height=64`, all-128 input planes; outputs copied to the files in the table). `av2vk::EncodeFlatGrayLosslessIvf` reproduces all three IVF files byte-for-byte, and `tests/cli_flat_gray_test.cpp` runs the built `av2vk_enc` on all three inputs and verifies pinned `avmdec` decodes each to the exact input.
