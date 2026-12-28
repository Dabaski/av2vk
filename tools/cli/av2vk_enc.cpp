// Bootstrap AV2 Vulkan encoder command-line front end.
//
// Current end-to-end capability: encodes a 16x16 8-bit 4:2:0 flat gray-128
// I420 frame to a complete AV2 IVF file using the project's tile and bitstream
// writers. Other inputs fail with an explicit message until general tile
// coding is implemented.
#include <av2vk/tile_writer.h>

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

void PrintUsage() {
  std::printf(
      "usage: av2vk_enc --input <16x16 I420 YUV> --output <file.ivf>\n"
      "  Encodes a 16x16 8-bit 4:2:0 flat gray-128 frame losslessly to AV2 IVF.\n");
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
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") {
      PrintUsage();
      return 0;
    } else if (arg == "--input" && i + 1 < argc) {
      input_path = argv[++i];
    } else if (arg == "--output" && i + 1 < argc) {
      output_path = argv[++i];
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
  std::vector<uint8_t> input;
  if (!ReadFile(input_path, &input)) {
    std::fprintf(stderr, "av2vk_enc: cannot read input '%s'\n", input_path.c_str());
    return 1;
  }
  if (input.size() != 384) {
    std::fprintf(stderr,
                 "av2vk_enc: bootstrap path expects exactly 384 bytes (16x16 I420), got %zu\n",
                 input.size());
    return 1;
  }
  std::vector<uint16_t> y(256), u(64), v(64);
  for (int i = 0; i < 256; ++i) y[static_cast<size_t>(i)] = input[static_cast<size_t>(i)];
  for (int i = 0; i < 64; ++i) {
    u[static_cast<size_t>(i)] = input[static_cast<size_t>(256 + i)];
    v[static_cast<size_t>(i)] = input[static_cast<size_t>(320 + i)];
  }
  std::vector<uint8_t> ivf;
  std::string error;
  if (!av2vk::EncodeFlatGray16x16LosslessIvf(y, u, v, &ivf, &error)) {
    std::fprintf(stderr, "av2vk_enc: %s\n", error.c_str());
    return 1;
  }
  if (!WriteFile(output_path, ivf)) {
    std::fprintf(stderr, "av2vk_enc: cannot write output '%s'\n", output_path.c_str());
    return 1;
  }
  std::printf("av2vk_enc: encoded 16x16 I420 flat gray lossless, input=%zu bytes, output=%zu bytes\n",
              input.size(), ivf.size());
  return 0;
}
