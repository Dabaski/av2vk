// l8_bitstream sequence header writer test against real AVM v1.0.0 outputs.
// Reads the committed AVM IVF artifacts, extracts the OBU_SEQUENCE_HEADER
// payload, and compares with av2vk::WriteSequenceHeader for both the
// single-picture header and the --full-still-picture-hdr configuration.
#include <av2vk/bit_writer.h>
#include <av2vk/sequence_header.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

bool ReadFile(const std::string &path, std::vector<uint8_t> *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in),
              std::istreambuf_iterator<char>());
  return true;
}

// Finds the first OBU with the requested type in an IVF file and returns its
// raw OBU bytes [size field .. payload] and its payload.
bool FindObu(const std::vector<uint8_t> &ivf, int wanted_type,
              std::vector<uint8_t> *raw_obu, std::vector<uint8_t> *payload) {
  if (ivf.size() < 44) return false;
  size_t pos = 44;
  while (pos < ivf.size()) {
    const size_t start = pos;
    uint64_t size = 0;
    int shift = 0;
    size_t q = pos;
    while (true) {
      if (q >= ivf.size() || shift > 63) return false;
      const uint8_t byte = ivf[q++];
      size |= static_cast<uint64_t>(byte & 0x7f) << shift;
      if ((byte & 0x80) == 0) break;
      shift += 7;
    }
    if (q + size > ivf.size() || size < 1) return false;
    const uint8_t hdr = ivf[q];
    const int ext = (hdr >> 7) & 1;
    const int type = (hdr >> 2) & 0x1f;
    const size_t header_size = ext ? 2u : 1u;
    if (size >= header_size && type == wanted_type) {
      raw_obu->assign(ivf.begin() + static_cast<std::ptrdiff_t>(start),
                       ivf.begin() + static_cast<std::ptrdiff_t>(q + size));
      payload->assign(ivf.begin() + static_cast<std::ptrdiff_t>(q + header_size),
                       ivf.begin() + static_cast<std::ptrdiff_t>(q + size));
      return true;
    }
    pos = q + static_cast<size_t>(size);
  }
  return false;
}

void PrintHex(const char *label, const std::vector<uint8_t> &v) {
  std::printf("%s (%zu):", label, v.size());
  for (uint8_t b : v) std::printf(" %02x", static_cast<unsigned>(b));
  std::printf("\n");
}

}  // namespace

int main() {
  const std::string dir = AV2VK_GOLDEN_DIR;
  int failures = 0;

  // ---- Case 1: default single-picture header ----
  {
    std::vector<uint8_t> ivf;
    if (!ReadFile(dir + "/avm_ref_64x64_qp40.ivf", &ivf)) {
      std::printf("FAIL: cannot read avm_ref_64x64_qp40.ivf\n");
      return 1;
    }
    std::vector<uint8_t> raw_obu, payload;
    if (!FindObu(ivf, 1, &raw_obu, &payload)) {
      std::printf("FAIL: no sequence header OBU in avm_ref_64x64_qp40.ivf\n");
      return 1;
    }
    av2vk::SequenceHeader seq;
    av2vk::BitWriter writer;
    std::string error;
    if (!av2vk::WriteSequenceHeader(seq, &writer, &error)) {
      std::printf("FAIL: WriteSequenceHeader(single): %s\n", error.c_str());
      return 1;
    }
    const std::vector<uint8_t> &got = writer.buffer();
    std::vector<uint8_t> got_obu;
    if (!av2vk::AppendSequenceHeaderObu(seq, &got_obu, &error)) {
      std::printf("FAIL: AppendSequenceHeaderObu(single): %s\n", error.c_str());
      return 1;
    }
    const bool ok = got == payload && got_obu == raw_obu;
    std::printf("case=single_picture_hdr payload=%zu/%zu obu=%zu/%zu %s\n",
                got.size(), payload.size(), got_obu.size(), raw_obu.size(),
                ok ? "MATCH" : "MISMATCH");
    if (!ok) {
      PrintHex("  got payload", got);
      PrintHex("  exp payload", payload);
      PrintHex("  got obu", got_obu);
      PrintHex("  exp obu", raw_obu);
      failures++;
    }
  }

  // ---- Case 2: --full-still-picture-hdr (single_picture_header_flag = 0) ----
  {
    std::vector<uint8_t> ivf;
    if (!ReadFile(dir + "/avm_ref_64x64_qp40_fullhdr.ivf", &ivf)) {
      std::printf("FAIL: cannot read avm_ref_64x64_qp40_fullhdr.ivf\n");
      return 1;
    }
    std::vector<uint8_t> raw_obu, payload;
    if (!FindObu(ivf, 1, &raw_obu, &payload)) {
      std::printf("FAIL: no sequence header OBU in fullhdr ivf\n");
      return 1;
    }
    av2vk::SequenceHeader seq;
    // Values observed by parsing the AVM decoder's SequenceHeader for the
    // --full-still-picture-hdr encode (docs/avm_sequence_header_2026-12-28.md).
    seq.single_picture_header_flag = false;
    seq.enable_extended_sdp = true;
    seq.seq_enabled_motion_modes = 0x1d;
    seq.enable_six_param_warp_delta = true;
    seq.enable_masked_compound = true;
    seq.order_hint_enable_ref_frame_mvs = true;
    seq.order_hint_bits_minus_1 = 6;
    seq.ref_frames = 8;
    seq.def_max_drl_bits = 3;
    seq.num_same_ref_compound = 2;
    seq.enable_tip = 1;
    seq.enable_tip_hole_fill = true;
    seq.enable_mv_traj = true;
    seq.enable_cwp = true;
    seq.enable_imp_msk_bld = true;
    seq.enable_lf_sub_pu = true;
    seq.enable_refinemv = true;
    seq.enable_tip_refinemv = true;
    seq.enable_adaptive_mvd = true;
    seq.enable_mvd_sign_derive = true;
    seq.enable_flex_mvres = true;
    seq.enable_short_refresh_frame_flags = true;
    seq.enable_inter_ddt = true;
    seq.avg_cdf_type = false;
    seq.enable_cdef = true;
    seq.enable_gdf = true;
    seq.enable_cdef_on_skip_txfm = 1;
    av2vk::BitWriter writer;
    std::string error;
    if (!av2vk::WriteSequenceHeader(seq, &writer, &error)) {
      std::printf("FAIL: WriteSequenceHeader(fullhdr): %s\n", error.c_str());
      return 1;
    }
    const std::vector<uint8_t> &got = writer.buffer();
    std::vector<uint8_t> got_obu;
    if (!av2vk::AppendSequenceHeaderObu(seq, &got_obu, &error)) {
      std::printf("FAIL: AppendSequenceHeaderObu(fullhdr): %s\n", error.c_str());
      return 1;
    }
    const bool ok = got == payload && got_obu == raw_obu;
    std::printf("case=full_still_picture_hdr payload=%zu/%zu obu=%zu/%zu %s\n",
                got.size(), payload.size(), got_obu.size(), raw_obu.size(),
                ok ? "MATCH" : "MISMATCH");
    if (!ok) {
      PrintHex("  got payload", got);
      PrintHex("  exp payload", payload);
      PrintHex("  got obu", got_obu);
      PrintHex("  exp obu", raw_obu);
      failures++;
    }
  }

  if (failures != 0) {
    std::printf("FAIL: %d sequence header case(s) failed\n", failures);
    return 1;
  }
  std::printf("sequence_header_test PASS (2 AVM cases, payload and full OBU match)\n");
  return 0;
}
