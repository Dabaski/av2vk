# Committed AVM reference artifacts

These binary files were produced by the pinned AVM v1.0.0 reference software (`third_party/avm`, tag `v1.0.0`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`) built on 2026-12-27 per `docs/avm_reference_build_2026-12-27.md`.

| File | Bytes | SHA-256 | What it is |
|---|---:|---|---|
| `avm_ref_64x64_qp40_input.yuv` | 6144 | `0614a5bc6199e6dadbaf8d18eb73a93b7d6d32f653cbf99185a80762518c8d4f` | Deterministic 64x64 I420 one-frame gradient input. |
| `avm_ref_64x64_qp40.ivf` | 182 | `ec3afe0f862af1f565752aeff0a70ea42d384c4c795b3d911c8934ef490da0cb` | IVF output of the reference encode below. |
| `avm_ref_64x64_qp40_fullhdr.ivf` | 191 | `15a81471a24cc8c50da96f71cccc2557405636054f0d8229fb9e3937c6726815` | Same encode with `--full-still-picture-hdr` (single_picture_header_flag = 0; sequence-header payload 19 bytes). |

Reference command (run twice on 2026-12-27; both runs produced byte-identical output):

```powershell
build\avm_ref\Release\avmenc.exe --codec=av2 --limit=1 --width=64 --height=64 --fps=30/1 --cpu-used=9 --passes=1 --end-usage=q --qp=40 --lag-in-frames=0 --ivf --output=build\avm_ref_smoke\out_1.ivf build\avm_ref_smoke\input_64x64.yuv
build\avm_ref\Release\avmdec.exe --codec=av2 --i420 --output=build\avm_ref_smoke\decoded.yuv build\avm_ref_smoke\out_1.ivf
```

The 182-byte IVF file is 32-byte IVF file header + 12-byte frame header + 138-byte AV2 payload. `dump_obu.exe` reports 3 OBUs in the payload: `OBU_TEMPORAL_DELIMITER`, `OBU_SEQUENCE_HEADER`, `OBU_CLOSED_LOOP_KEY (new frame)`. The payload uses the layout observed from the AVM decoder/encoder: `[ULEB128 size including header+payload][OBU header][payload]`.

The full-header artifact was produced with the same command plus `--full-still-picture-hdr` and `--output=build\avm_ref_smoke\out_fullhdr.ivf`. Its payload is 147 bytes (IVF 32 + frame header 12 + 147 = 191); the sequence-header OBU payload is 19 bytes instead of 11.
