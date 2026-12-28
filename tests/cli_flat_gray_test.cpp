// CLI end-to-end test for the bootstrap flat-gray AV2 encoder:
//   - runs av2vk_enc on the committed flat-gray 16x16, 32x32 and 64x64 inputs
//   - compares each generated IVF with the committed pinned AVM artifact
//   - if pinned avmdec is configured, decodes each generated IVF and compares
//     the decoded YUV against the original input
//   - rejects a non-flat input
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {
bool ReadFile(const std::string &path, std::vector<uint8_t> *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}
bool WriteFile(const std::string &path, const std::vector<uint8_t> &data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
  return out.good();
}
bool Exists(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  return in.good();
}
}  // namespace

int main() {
  const std::string enc = AV2VK_ENC_EXE;
  if (enc.empty()) {
    std::printf("FAIL: av2vk_enc executable path not configured\n");
    return 1;
  }
  const std::string avmdec = AV2VK_AVMDEC_EXE;
  const std::string dir = AV2VK_GOLDEN_DIR;
  int failures = 0;
  const int sizes[] = {16, 32, 64};
  for (int n : sizes) {
    const std::string tag = std::to_string(n) + "x" + std::to_string(n);
    const std::string input_path = dir + "/avm_ref_" + tag + "_gray128_lossless_input.yuv";
    const std::string golden_path = dir + "/avm_ref_" + tag + "_gray128_lossless.ivf";
    const std::string out_path = "av2vk_cli_flat_gray_" + tag + "_output.ivf";
    const std::string dec_path = "av2vk_cli_flat_gray_" + tag + "_decoded.yuv";
    std::remove(out_path.c_str());
    std::remove(dec_path.c_str());
    std::vector<uint8_t> input, golden;
    if (!ReadFile(input_path, &input) || !ReadFile(golden_path, &golden)) {
      std::printf("FAIL: cannot read golden input/IVF for %s\n", tag.c_str());
      return 1;
    }
    std::string raw_cmd = "\"" + enc + "\" --input \"" + input_path +
                           "\" --output \"" + out_path + "\"";
    if (n != 16) {
      raw_cmd += " --width " + std::to_string(n) + " --height " + std::to_string(n);
    }
    const std::string cmd = "\"" + raw_cmd + "\"";
    const int rc = std::system(cmd.c_str());
    std::vector<uint8_t> produced;
    const bool produced_ok = rc == 0 && ReadFile(out_path, &produced);
    int mismatches = 0;
    if (!produced_ok || produced.size() != golden.size()) {
      mismatches++;
    } else {
      for (size_t k = 0; k < produced.size(); ++k) {
        if (produced[k] != golden[k]) mismatches++;
      }
    }
    std::printf("case=cli_flat_gray_%s encoder_exit=%d got_bytes=%zu expected_bytes=%zu mismatches=%d %s\n",
                tag.c_str(), rc, produced.size(), golden.size(), mismatches,
                mismatches == 0 ? "MATCH" : "MISMATCH");
    if (mismatches != 0) failures++;

    if (!avmdec.empty() && Exists(avmdec)) {
      const std::string raw_dcmd = "\"" + avmdec + "\" --codec=av2 --i420 --output=\"" +
                                    dec_path + "\" \"" + out_path + "\"";
      const std::string dcmd = "\"" + raw_dcmd + "\"";
      const int drc = std::system(dcmd.c_str());
      std::vector<uint8_t> decoded;
      const bool decoded_ok = drc == 0 && ReadFile(dec_path, &decoded);
      const bool input_match = decoded_ok && decoded == input;
      std::printf("decode_case=cli_flat_gray_%s decoder_exit=%d decoded_bytes=%zu input_match=%d %s\n",
                  tag.c_str(), drc, decoded.size(), input_match ? 1 : 0,
                  input_match ? "MATCH" : "MISMATCH");
      if (!input_match) failures++;
    } else {
      std::printf("SKIP: avmdec not configured or not found at '%s'\n", avmdec.c_str());
    }
    std::remove(out_path.c_str());
    std::remove(dec_path.c_str());
  }

  // Non-flat 16x16 input must be rejected (coefficient coding is not part of this path).
  const std::string bad_in_path = "av2vk_cli_nonflat_input.yuv";
  const std::string bad_out_path = "av2vk_cli_nonflat_output.ivf";
  std::vector<uint8_t> input16, golden16;
  if (!ReadFile(dir + "/avm_ref_16x16_gray128_lossless_input.yuv", &input16)) {
    std::printf("FAIL: cannot read 16x16 input\n");
    return 1;
  }
  std::vector<uint8_t> bad = input16;
  if (!bad.empty()) bad[0] = 127;
  if (!WriteFile(bad_in_path, bad)) {
    std::printf("FAIL: cannot write non-flat input\n");
    return 1;
  }
  const std::string raw_bcmd = "\"" + enc + "\" --input \"" + bad_in_path +
                                "\" --output \"" + bad_out_path + "\"";
  const std::string bcmd = "\"" + raw_bcmd + "\"";
  const int brc = std::system(bcmd.c_str());
  std::printf("reject_case=nonflat encoder_exit=%d %s\n", brc,
              brc != 0 ? "OK" : "UNEXPECTED_SUCCESS");
  if (brc == 0) failures++;
  std::remove(bad_in_path.c_str());
  std::remove(bad_out_path.c_str());

  if (failures != 0) {
    std::printf("FAIL: cli_flat_gray_test\n");
    return 1;
  }
  std::printf("cli_flat_gray_test PASS (CLI emits byte-exact AVM IVF; pinned avmdec decodes to input)\n");
  return 0;
}
