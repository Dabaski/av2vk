// Bootstrap AV2 Vulkan encoder command-line front end.
//
// Current end-to-end capability: encodes a 16x16 8-bit 4:2:0 flat gray-128
// I420 frame to a complete AV2 IVF file using the project's tile and bitstream
// writers. Other inputs fail with an explicit message until general tile
// coding is implemented.
#include <av2vk/tile_writer.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

void PrintUsage() {
  std::printf(
      "usage: av2vk_enc --input <I420 YUV> --output <file.ivf> [--width N --height N]\n"
      "  Encodes a flat gray-128 8-bit 4:2:0 frame losslessly to AV2 IVF.\n"
      "  N must be 16, 32 or 64 (square; both default to 16).\n");
}

bool ReadFile(const std::string &path, std::vector<uint8_t> *out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  return true;
}

bool WriteFile(const std::string &path, const std::vector<uint8_t> &data) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(reinterpret_cast<const char *>(data.data()),
            static_cast<std::streamsize>(data.size()));
  return out.good();
}

}  // namespace

int main(int argc, char **argv) {
  std::string input_path;
  std::string output_path;
  int width = 16;
  int height = 16;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      PrintUsage();
      return 0;
    } else if (arg == "--input" && i + 1 < argc) {
      input_path = argv[++i];
    } else if (arg == "--output" && i + 1 < argc) {
      output_path = argv[++i];
    } else if (arg == "--width" && i + 1 < argc) {
      width = std::atoi(argv[++i]);
    } else if (arg == "--height" && i + 1 < argc) {
      height = std::atoi(argv[++i]);
    } else {
      std::fprintf(stderr, "av2vk_enc: unknown or incomplete argument '%s'\n", arg.c_str());
      PrintUsage();
      return 2;
    }
  }
  if (input_path.empty() || output_path.empty()) {
    PrintUsage();
    return 2;
  }
  if (width != height || (width != 16 && width != 32 && width != 64)) {
    std::fprintf(stderr, "av2vk_enc: --width/--height must both be 16, 32 or 64\n");
    return 2;
  }
  std::vector<uint8_t> input;
  if (!ReadFile(input_path, &input)) {
    std::fprintf(stderr, "av2vk_enc: cannot read input '%s'\n", input_path.c_str());
    return 1;
  }
  const size_t luma_count = static_cast<size_t>(width) * static_cast<size_t>(height);
  const size_t chroma_count = static_cast<size_t>(width / 2) * static_cast<size_t>(height / 2);
  const size_t expected_input = luma_count + 2 * chroma_count;
  if (input.size() != expected_input) {
    std::fprintf(stderr,
                 "av2vk_enc: bootstrap path expects exactly %zu bytes (%dx%d I420), got %zu\n",
                 expected_input, width, height, input.size());
    return 1;
  }
  std::vector<uint16_t> y(luma_count), u(chroma_count), v(chroma_count);
  for (size_t i = 0; i < luma_count; ++i) {
    y[i] = input[i];
  }
  for (size_t i = 0; i < chroma_count; ++i) {
    u[i] = input[luma_count + i];
    v[i] = input[luma_count + chroma_count + i];
  }
  std::vector<uint8_t> ivf;
  std::string error;
  if (!av2vk::EncodeFlatGrayLosslessIvf(y, u, v, width, height, &ivf, &error)) {
    std::fprintf(stderr, "av2vk_enc: %s\n", error.c_str());
    return 1;
  }
  if (!WriteFile(output_path, ivf)) {
    std::fprintf(stderr, "av2vk_enc: cannot write output '%s'\n", output_path.c_str());
    return 1;
  }
  std::printf("av2vk_enc: encoded %dx%d I420 flat gray lossless, input=%zu bytes, output=%zu bytes\n",
              width, height, input.size(), ivf.size());
  return 0;
}
