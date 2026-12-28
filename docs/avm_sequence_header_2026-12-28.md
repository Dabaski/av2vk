# AV2 sequence header OBU payload writer (`l8_bitstream`) (2026-12-28)

- **Status:** GREEN. The project writes the complete AV2 sequence-header OBU payload and full OBU bytes bit-exactly for two real AVM v1.0.0 outputs: the default single-picture header and the `--full-still-picture-hdr` (non-single) configuration.
- **Reference (pinned, read-only):** AVM v1.0.0, `third_party/avm/`, commit `966a7d7cd6fcf60360caf5dc413b2aeeb65e144d`:
  - `av2/encoder/bitstream.c:5992` `av2_write_sequence_header_obu`
  - `av2/encoder/bitstream.c:4405` `write_profile`; `:4412` `write_seq_chroma_format`; `:4424` `av2_get_index_from_bitdepth`; `:4435` `write_bitdepth`; `:4444` `av2_write_conformance_window`; `:4457` `write_chroma_format_bitdepth`
  - `av2/encoder/bitstream.c:4520` `write_sequence_tile_config`; `:4541` `write_sb_size`; `:4551` `write_sequence_partition_group_tool_flags`; `:4580` `write_sequence_intra_group_tool_flags`; `:4591` `write_sequence_inter_group_tool_flags`; `:4741` `write_sequence_scc_group_tool_flags`; `:4763` `write_sequence_filter_group_tool_flags`; `:4808` `write_sequence_transform_quant_entropy_group_tool_flags`; `:4886` `write_sequence_segment_tool_flags`; `:4898` `write_sequence_header`
  - Constants: `av2/common/enums.h` (`PROFILE_BITS=5`, `LEVEL_BITS=5`, `TLAYER_BITS=2`, `MLAYER_BITS=3`, `SEQ_LEVEL_4_0=4`, `MIN_MAX_DRL_BITS=1`, `MAX_REF_MV_STACK_SIZE=6`, `MAX_REF_BV_STACK_SIZE=4`, `BLOCK_64X64=12`, `BLOCK_128X128=15`, `BLOCK_256X256=18`, `RESTORE_*`); `av2/common/av2_common_int.h` (`DELTA_DCQUANT_BITS=5`, `DELTA_DCQUANT_MIN=-23`, `CDEF_ON_SKIP_TXFM_*`); `av2/common/blockd.h` (`CHROMA_FORMAT_420=0`, `_400=1`, `_444=2`, `_422=3`); `av2/common/restoration.h` (`DEF_UV_LR_TOOLS_DISABLE_MASK`).
  - AVM is BSD 3-Clause Clear, Copyright (c) 2021, Alliance for Open Media.
- **Project implementation:**
  - `src/l8_bitstream/include/av2vk/sequence_header.h`
  - `src/l8_bitstream/sequence_header.cpp` (added to the `av2vk_bitstream` static library).
  - `struct av2vk::SequenceHeader` containing every field read by the writer. Defaults match the pinned AVM v1.0.0 64x64 QP40 smoke encode (single-picture header, 8-bit 4:2:0, 64x64).
  - `bool av2vk::WriteSequenceHeader(const SequenceHeader &seq, BitWriter *writer, std::string *error = nullptr)` writes the sequence-header OBU payload (no ULEB128 size and no OBU header) using the project's `BitWriter` (MSB-first, ULEB128, trailing bits).
  - `bool av2vk::AppendSequenceHeaderObu(const SequenceHeader &seq, std::vector<uint8_t> *out, std::string *error = nullptr)` wraps the payload as an `OBU_SEQUENCE_HEADER` (type 1, temporal 0, layer 0) with the project's `AppendObu` (ULEB128 size + OBU header + payload).

## AVM reference artifacts used as the oracle

Both files are committed under `tests/goldens/` and were produced by the pinned `avmenc.exe` (see `tests/goldens/README.md`):

| File | Bytes | SHA-256 | Sequence-header location and payload |
|---|---:|---|---|
| `avm_ref_64x64_qp40.ivf` | 182 | `ec3afe0f862af1f565752aeff0a70ea42d384c4c795b3d911c8934ef490da0cb` | OBU at file offset 46: ULEB size 12, header `0x04`, 11-byte payload `82 0a 55 ff f1 c3 9d de 46 e0 91` |
| `avm_ref_64x64_qp40_fullhdr.ivf` | 191 | `15a81471a24cc8c50da96f71cccc2557405636054f0d8229fb9e3937c6726815` | OBU at file offset 46: ULEB size 20, header `0x04`, 19-byte payload `80 0a 10 55 7f fc 1e 1c dd cd 41 35 7e 37 7e a4 dc ca 88` |

The full-header artifact was produced with the same `avmenc` command plus `--full-still-picture-hdr` (output `build\avm_ref_smoke\out_fullhdr.ivf` before being copied to `tests/goldens/`).

The expected per-field values were read from the pinned AVM decoder by a throwaway internal probe (not committed). Confirmed for `avm_ref_64x64_qp40.ivf`: `seq_header_id=0`, `seq_profile_idc=0`, `single_picture_header_flag=1`, `seq_max_level_idx=0`, 8-bit 4:2:0, `max_frame_width=64`, `max_frame_height=64`, `sb_size=BLOCK_64X64`, `single_picture_header_flag=1` constraints hold. For the full-header artifact: `single_picture_header_flag=0`, `enable_extended_sdp=1`, `ref_frames=8`, `def_max_drl_bits=3`, `num_same_ref_compound=2`, `enable_tip=1`, `enable_tip_hole_fill=1`, `enable_mv_traj=1`, `enable_cwp=1`, `enable_imp_msk_bld=1`, `enable_lf_sub_pu=1`, `enable_refinemv=1`, `enable_tip_refinemv=1`, `enable_adaptive_mvd=1`, `enable_mvd_sign_derive=1`, `enable_flex_mvres=1`, `enable_short_refresh_frame_flags=1`, `enable_six_param_warp_delta=1`, `enable_masked_compound=1`, `enable_inter_ddt=1`, `avg_cdf_type=0`, `enable_cdef=1`, `enable_gdf=1`, `enable_cdef_on_skip_txfm=1`.

## Test evidence (committed)

- Test: `tests/sequence_header_test.cpp`, CTest name `sequence_header`. It reads both committed IVF files, parses the OBU stream, extracts the OBU_SEQUENCE_HEADER raw OBU and payload, writes with the project API, and compares payload and full OBU bytes.
- RED evidence before `av2vk/sequence_header.h` existed:

```
sequence_header_test.cpp(6,10): error C1083: Cannot open include file: 'av2vk/sequence_header.h': No such file or directory
```

- GREEN evidence (2026-12-28):

```
case=single_picture_hdr payload=11/11 obu=13/13 MATCH
case=full_still_picture_hdr payload=19/19 obu=21/21 MATCH
sequence_header_test PASS (2 AVM cases, payload and full OBU match)
```

- Full suite: `100% tests passed, 0 tests failed out of 64`, `Total Test time (real) = 16.65 sec`.
- Reference pin verifier: `RESULT PASS` (250 files, 14,922,187 bytes); `-SelfTest` PASS.

## Limits and next steps

- `write_sequence_tile_config` with `seq_tile_info_present_flag == 1` is not implemented (writer returns false with an explicit message). Both golden configurations have this flag set to 0.
- `write_seg_syntax_info` with `seq_seg_info_present_flag == 1` is not implemented (writer returns false).
- Layer-dependency information payloads (`mlayer_dependency_present_flag == 1` or `tlayer_dependency_present_flag == 1`) and sequence-header extensions are not implemented (writer returns false). `max_mlayer_id == 0` and `max_tlayer_id == 0` are covered.
- The AVM defaults were confirmed on two configurations (64x64, 8-bit, single-picture header vs full still-picture header). Other profiles, bit depths, layer counts and resolutions are supported by the writer but not yet exercised by independent AVM golden artifacts.
- The sequence header is only one OBU. Frame header syntax, tile group syntax, frame/mode decisions and actual bitstream assembly remain to be built.
