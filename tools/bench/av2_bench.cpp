// AV2 Vulkan encoder benchmark harness (tools/bench).
//
// Reports GPU/driver identity and per-operation latency for the ported
// Vulkan kernels and composed pipelines. Every timed path is first verified
// against its committed AVM golden (bit-exact). This is a non-CTest target.
//
// Current Phase-1 structure: each call creates/destroys its Vulkan pipeline,
// descriptor pool, buffers and memory and waits synchronously, so these are
// per-call latencies including Vulkan setup and wait overhead - not the
// steady-state throughput of reusable pipelines.
//
// Usage:
//   build\tools\bench\Release\av2vk_bench.exe [--iterations N] [--warmup W]
//                                               [--filter substring] [--list]
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "av2vk/block_encode.h"
#include "av2vk/vk_compute.h"
#include "av2vk/vk_runtime.h"

#include "avm_block_encode_golden.h"
#include "avm_dc_edge_golden.h"
#include "avm_dc_pred_golden.h"
#include "avm_fdct4x4_golden.h"
#include "avm_fdct8x8_golden.h"
#include "avm_fdct32x32_golden.h"
#include "avm_fdct64x64_golden.h"
#include "avm_idct32x32_golden.h"
#include "avm_idct64x64_golden.h"
#include "avm_idtx_golden.h"
#include "avm_idtx_rect_golden.h"
#include "avm_cfl_luma_golden.h"
#include "avm_dr_intra_golden.h"
#include "avm_frame_encode_golden.h"
#include "avm_fwht4x4_golden.h"
#include "avm_idct4x4_golden.h"
#include "avm_idct8x8_golden.h"
#include "avm_intra_modes_golden.h"
#include "avm_iwht4x4_golden.h"
#include "avm_quantize_adaptive_golden.h"
#include "avm_sad_golden.h"
#include "avm_satd_golden.h"

namespace {

struct BenchCase {
  std::string name;
  int default_iterations = 20;
  std::function<bool()> run;
};

void PrintNvidiaSmi() {
  const char *cmd =
      "nvidia-smi --query-gpu=name,driver_version,temperature.gpu,clocks.sm,clocks.mem,power.draw "
      "--format=csv,noheader";
#ifdef _WIN32
  FILE *pipe = _popen(cmd, "r");
#else
  FILE *pipe = popen(cmd, "r");
#endif
  if (pipe == nullptr) {
    std::printf("nvidia-smi: unavailable (could not start)\n");
    return;
  }
  char line[1024];
  bool any = false;
  while (std::fgets(line, sizeof(line), pipe) != nullptr) {
    std::printf("nvidia-smi: %s", line);
    any = true;
  }
#ifdef _WIN32
  _pclose(pipe);
#else
  pclose(pipe);
#endif
  if (!any) {
    std::printf("nvidia-smi: unavailable (no output)\n");
  }
}

bool CheckGpuAvailable() {
  if (!av2vk::IsVulkanLoaderAvailable()) {
    std::printf("SKIP: Vulkan loader (vulkan-1.dll / libvulkan) not available\n");
    return false;
  }
  if (av2vk::EnumerateVulkanComputeDevices().empty()) {
    std::printf("SKIP: no Vulkan compute device available\n");
    return false;
  }
  return true;
}

template <typename T>
bool EqualVec(const std::vector<T> &got, const T *expected, size_t count) {
  if (got.size() != count) return false;
  for (size_t i = 0; i < count; ++i) {
    if (got[i] != expected[i]) return false;
  }
  return true;
}

}  // namespace

int main(int argc, char **argv) {
  int forced_iterations = -1;
  int warmup = 3;
  std::string filter;
  bool list_only = false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--iterations" && i + 1 < argc) {
      forced_iterations = std::atoi(argv[++i]);
    } else if (arg == "--warmup" && i + 1 < argc) {
      warmup = std::atoi(argv[++i]);
    } else if (arg == "--filter" && i + 1 < argc) {
      filter = argv[++i];
    } else if (arg == "--list") {
      list_only = true;
    } else {
      std::printf("unknown or incomplete argument: %s\n", arg.c_str());
      return 2;
    }
  }

  if (!CheckGpuAvailable()) {
    return 0;
  }

  av2vk::VulkanCompute compute;
  if (!compute.Initialize()) {
    std::printf("FAIL: VulkanCompute::Initialize: %s\n",
                compute.last_error().c_str());
    return 1;
  }

  const av2vk::VulkanDeviceInfo &dev = compute.device();
  std::printf("AV2 Vulkan encoder benchmark harness (tools/bench/av2vk_bench)\n");
  std::printf("device: name=\"%s\" api=%u.%u.%u driver=0x%08x vendor=0x%04x device=0x%04x discrete=%d compute_queue_family=%u device_local_bytes=%llu\n",
              dev.name.c_str(), dev.api_version >> 22,
              (dev.api_version >> 12) & 0x3ffu, dev.api_version & 0xfffu,
              dev.driver_version, dev.vendor_id, dev.device_id,
              dev.discrete_gpu ? 1 : 0, dev.compute_queue_family,
              static_cast<unsigned long long>(dev.device_local_bytes));
  std::printf("note: Phase-1 per-call latency includes Vulkan pipeline/buffer creation and synchronous wait.\n");
  PrintNvidiaSmi();
  std::printf("\n");

  std::vector<BenchCase> benches;
  bool verification_failed = false;

  // -------------------------------------------------------------------------
  // fill_1024
  {
    std::vector<int32_t> values(1024, -1);
    if (!compute.FillInt32(1000, &values)) {
      std::printf("VERIFY FAIL: fill_1024: %s\n", compute.last_error().c_str());
      verification_failed = true;
    } else {
      for (int i = 0; i < 1024; ++i) {
        if (values[static_cast<size_t>(i)] != 1000 + i) {
          std::printf("VERIFY FAIL: fill_1024 mismatch at %d\n", i);
          verification_failed = true;
          break;
        }
      }
    }
    BenchCase b;
    b.name = "vk_fill_1024";
    b.default_iterations = 20;
    b.run = [&compute]() {
      std::vector<int32_t> v(1024, -1);
      return compute.FillInt32(1000, &v);
    };
    benches.push_back(b);
  }

  // -------------------------------------------------------------------------
  // satd_1024 (golden case len1024_lcg = index 3)
  {
    const av2vk::golden::AvmSatdGoldenCase &c =
        av2vk::golden::kSatdGoldenCases[3];
    const std::vector<int32_t> coeff(c.coeff, c.coeff + c.length);
    int32_t got = 0;
    if (!compute.Satd(coeff, &got) || got != c.expected) {
      std::printf("VERIFY FAIL: satd_1024 expected=%d got=%d\n", c.expected, got);
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_satd_1024";
    b.default_iterations = 20;
    b.run = [&compute, coeff]() {
      int32_t out = 0;
      return compute.Satd(coeff, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // sad_256x256 (golden case index 0)
  {
    const av2vk::golden::AvmSadGoldenCase &c =
        av2vk::golden::kSadGoldenCases[0];
    std::vector<uint16_t> src(static_cast<size_t>(c.height) * c.src_stride);
    std::vector<uint16_t> ref(static_cast<size_t>(c.height) * c.ref_stride);
    for (int y = 0; y < c.height; ++y) {
      for (int x = 0; x < c.src_stride; ++x) {
        src[static_cast<size_t>(y) * c.src_stride + x] =
            av2vk::golden::AvmSadInput(c.src_seed, y * c.src_stride + x);
      }
      for (int x = 0; x < c.ref_stride; ++x) {
        ref[static_cast<size_t>(y) * c.ref_stride + x] =
            av2vk::golden::AvmSadInput(c.ref_seed, y * c.ref_stride + x);
      }
    }
    uint32_t got = 0;
    if (!compute.Sad(src, c.src_stride, ref, c.ref_stride, c.width, c.height,
                      &got) || got != c.expected) {
      std::printf("VERIFY FAIL: sad_256x256 expected=%u got=%u\n", c.expected, got);
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_sad_256x256";
    b.default_iterations = 20;
    b.run = [&compute, src, ref, c]() {
      uint32_t out = 0;
      return compute.Sad(src, c.src_stride, ref, c.ref_stride, c.width, c.height, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // fdct4x4 (golden case index 4: lcg_12bit_stride5)
  {
    const av2vk::golden::AvmFdct4x4GoldenCase &c =
        av2vk::golden::kFdct4x4GoldenCases[4];
    const std::vector<int16_t> input(c.input, c.input + 4 * c.stride);
    std::vector<int32_t> got;
    if (!compute.Fdct4x4(input, c.stride, &got) ||
        !EqualVec(got, c.expected, 16)) {
      std::printf("VERIFY FAIL: fdct4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_fdct4x4";
    b.default_iterations = 20;
    b.run = [&compute, input, c]() {
      std::vector<int32_t> out;
      return compute.Fdct4x4(input, c.stride, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // fdct8x8 (golden case index 4: lcg_12bit_stride11)
  {
    const av2vk::golden::AvmFdct8x8GoldenCase &c =
        av2vk::golden::kFdct8x8GoldenCases[4];
    const std::vector<int16_t> input(c.input, c.input + 8 * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdFdct8x8(input, c.stride, &got) ||
        !EqualVec(got, c.expected, 64)) {
      std::printf("VERIFY FAIL: fdct8x8\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_fdct8x8";
    b.default_iterations = 20;
    b.run = [&compute, input, c]() {
      std::vector<int32_t> out;
      return compute.HighbdFdct8x8(input, c.stride, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // fwht4x4 (golden case index 4: lcg_12bit_stride5)
  {
    const av2vk::golden::AvmFwht4x4GoldenCase &c =
        av2vk::golden::kFwht4x4GoldenCases[4];
    const std::vector<int16_t> input(c.input, c.input + 4 * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdFwht4x4(input, c.stride, &got) ||
        !EqualVec(got, c.expected, 16)) {
      std::printf("VERIFY FAIL: fwht4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_fwht4x4";
    b.default_iterations = 20;
    b.run = [&compute, input, c]() {
      std::vector<int32_t> out;
      return compute.HighbdFwht4x4(input, c.stride, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // dc predictor 4x4 bd8 (golden case index 0: dc_4x4_bd8)
  {
    const av2vk::golden::AvmDcPredGoldenCase &c =
        av2vk::golden::kDcPredGoldenCases[0];
    std::vector<uint16_t> above(static_cast<size_t>(c.width));
    std::vector<uint16_t> left(static_cast<size_t>(c.height));
    for (int x = 0; x < c.width; ++x)
      above[static_cast<size_t>(x)] = av2vk::golden::AvmDcInput(c.above_seed, x);
    for (int y = 0; y < c.height; ++y)
      left[static_cast<size_t>(y)] = av2vk::golden::AvmDcInput(c.left_seed, y);
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.dst_stride, 0xBEEFu);
    if (!compute.HighbdDcPredictor(above, left, c.width, c.height, c.bit_depth,
                                    c.dst_stride, &dst)) {
      std::printf("VERIFY FAIL: dc_pred_4x4_bd8: %s\n", compute.last_error().c_str());
      verification_failed = true;
    } else {
      for (int y = 0; y < c.height; ++y)
        for (int x = 0; x < c.width; ++x)
          if (dst[static_cast<size_t>(y) * c.dst_stride + x] !=
              c.expected[static_cast<size_t>(y) * c.width + x]) {
            std::printf("VERIFY FAIL: dc_pred_4x4_bd8 mismatch\n");
            verification_failed = true;
            y = c.height;
            break;
          }
    }
    BenchCase b;
    b.name = "vk_dc_pred_4x4_bd8";
    b.default_iterations = 20;
    b.run = [&compute, above, left, c]() {
      std::vector<uint16_t> out(static_cast<size_t>(c.height) * c.dst_stride, 0xBEEFu);
      return compute.HighbdDcPredictor(above, left, c.width, c.height, c.bit_depth,
                                        c.dst_stride, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // intra predictor (golden case index 0: paeth_4x4) and dc_edge (first case)
  {
    const av2vk::golden::AvmIntraModeGoldenCase &c =
        av2vk::golden::kIntraModeGoldenCases[0];
    std::vector<uint16_t> above_ext(static_cast<size_t>(c.width) + 2);
    std::vector<uint16_t> left_ext(static_cast<size_t>(c.height) + 2);
    for (int k = 0; k < c.width + 2; ++k)
      above_ext[static_cast<size_t>(k)] = av2vk::golden::AvmIntraEdgeInput(c.seed, k);
    for (int k = 0; k < c.height + 2; ++k)
      left_ext[static_cast<size_t>(k)] =
          av2vk::golden::AvmIntraEdgeInput(c.seed ^ 0xA5A5A5A5u, k);
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.dst_stride, 0xBEEFu);
    bool paeth_ok = compute.HighbdIntraPredictor(
        static_cast<av2vk::IntraPredictorMode>(c.mode), above_ext, left_ext,
        c.width, c.height, c.dst_stride, &dst);
    if (paeth_ok) {
      for (int y = 0; y < c.height && paeth_ok; ++y) {
        for (int x = 0; x < c.width; ++x) {
          if (dst[static_cast<size_t>(y) * c.dst_stride + x] !=
              c.expected[static_cast<size_t>(y) * c.width + x]) {
            paeth_ok = false;
            break;
          }
        }
      }
    }
    if (!paeth_ok) {
      std::printf("VERIFY FAIL: intra_paeth_4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_intra_paeth_4x4";
    b.default_iterations = 20;
    b.run = [&compute, above_ext, left_ext, c]() {
      std::vector<uint16_t> out(static_cast<size_t>(c.height) * c.dst_stride, 0xBEEFu);
      return compute.HighbdIntraPredictor(static_cast<av2vk::IntraPredictorMode>(c.mode),
                                           above_ext, left_ext, c.width, c.height,
                                           c.dst_stride, &out);
    };
    benches.push_back(b);
  }
  {
    const av2vk::golden::AvmDcEdgeGoldenCase &c =
        av2vk::golden::kDcEdgeGoldenCases[0];
    std::vector<uint16_t> above_ext(static_cast<size_t>(c.width) + 2);
    std::vector<uint16_t> left_ext(static_cast<size_t>(c.height) + 2);
    for (int k = 0; k < c.width + 2; ++k)
      above_ext[static_cast<size_t>(k)] = av2vk::golden::AvmDcEdgeInput(c.seed, k);
    for (int k = 0; k < c.height + 2; ++k)
      left_ext[static_cast<size_t>(k)] =
          av2vk::golden::AvmDcEdgeInput(c.seed ^ 0xA5A5A5A5u, k);
    std::vector<uint16_t> dst(static_cast<size_t>(c.height) * c.stride, 0xBEEFu);
    if (!compute.HighbdIntraPredictor(static_cast<av2vk::IntraPredictorMode>(c.mode),
                                       above_ext, left_ext, c.width, c.height,
                                       c.stride, &dst, c.bit_depth)) {
      std::printf("VERIFY FAIL: intra_dc128_4x4_bd8: %s\n", compute.last_error().c_str());
      verification_failed = true;
    } else {
      for (int y = 0; y < c.height; ++y)
        for (int x = 0; x < c.width; ++x)
          if (dst[static_cast<size_t>(y) * c.stride + x] != c.expected) {
            std::printf("VERIFY FAIL: intra_dc128_4x4_bd8 mismatch\n");
            verification_failed = true;
            y = c.height;
            break;
          }
    }
    BenchCase b;
    b.name = "vk_intra_dc128_4x4_bd8";
    b.default_iterations = 20;
    b.run = [&compute, above_ext, left_ext, c]() {
      std::vector<uint16_t> out(static_cast<size_t>(c.height) * c.stride, 0xBEEFu);
      return compute.HighbdIntraPredictor(static_cast<av2vk::IntraPredictorMode>(c.mode),
                                           above_ext, left_ext, c.width, c.height,
                                           c.stride, &out, c.bit_depth);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // quantize adaptive n16 (golden case index 0)
  {
    const av2vk::golden::AvmQuantizeAdaptiveGoldenCase &c =
        av2vk::golden::kQuantizeAdaptiveGoldenCases[0];
    const std::vector<int32_t> coeff(c.coeff, c.coeff + c.n_coeffs);
    const std::vector<int32_t> scan(c.scan, c.scan + c.n_coeffs);
    std::vector<int32_t> q, dq;
    uint16_t eob = 0;
    if (!compute.HighbdQuantizeB(
            coeff, scan, c.n_coeffs, {c.zbin[0], c.zbin[1]},
            {c.rnd[0], c.rnd[1]}, {c.quant[0], c.quant[1]},
            {c.quant_shift[0], c.quant_shift[1]},
            {c.dequant[0], c.dequant[1]}, c.log_scale, &q, &dq, &eob,
            c.adaptive != 0) ||
        !EqualVec(q, c.qcoeff, static_cast<size_t>(c.n_coeffs)) ||
        !EqualVec(dq, c.dqcoeff, static_cast<size_t>(c.n_coeffs)) || eob != c.eob) {
      std::printf("VERIFY FAIL: quantize_adaptive_n16\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_quantize_adaptive_n16";
    b.default_iterations = 20;
    b.run = [&compute, coeff, scan, c]() {
      std::vector<int32_t> q2, dq2;
      uint16_t eob2 = 0;
      return compute.HighbdQuantizeB(
          coeff, scan, c.n_coeffs, {c.zbin[0], c.zbin[1]},
          {c.rnd[0], c.rnd[1]}, {c.quant[0], c.quant[1]},
          {c.quant_shift[0], c.quant_shift[1]},
          {c.dequant[0], c.dequant[1]}, c.log_scale, &q2, &dq2, &eob2,
          c.adaptive != 0);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // iwht4x4 (golden case index 2: eob2 bd8), idct4x4 (case 2), idct8x8 (case 2)
  {
    const av2vk::golden::AvmIwht4x4GoldenCase &c =
        av2vk::golden::kIwht4x4GoldenCases[2];
    const std::vector<int32_t> input(c.input, c.input + 16);
    const size_t dest_size = static_cast<size_t>(4) * c.stride;
    std::vector<uint16_t> dest(c.dest_before, c.dest_before + dest_size);
    if (!compute.HighbdIwht4x4(input, c.eob, c.bit_depth, c.stride, &dest) ||
        !EqualVec(dest, c.dest_after, dest_size)) {
      std::printf("VERIFY FAIL: iwht4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_iwht4x4";
    b.default_iterations = 20;
    b.run = [&compute, input, c, dest_size]() {
      std::vector<uint16_t> out(c.dest_before, c.dest_before + dest_size);
      return compute.HighbdIwht4x4(input, c.eob, c.bit_depth, c.stride, &out);
    };
    benches.push_back(b);
  }
  {
    const av2vk::golden::AvmIdct4x4GoldenCase &c =
        av2vk::golden::kIdct4x4GoldenCases[2];
    const std::vector<int32_t> input(c.input, c.input + 16);
    const size_t dest_size = static_cast<size_t>(4) * c.stride;
    std::vector<uint16_t> dest(c.before, c.before + dest_size);
    if (!compute.HighbdIdct4x4Add(input, c.bit_depth, c.stride, &dest) ||
        !EqualVec(dest, c.after, dest_size)) {
      std::printf("VERIFY FAIL: idct4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idct4x4_add";
    b.default_iterations = 20;
    b.run = [&compute, input, c, dest_size]() {
      std::vector<uint16_t> out(c.before, c.before + dest_size);
      return compute.HighbdIdct4x4Add(input, c.bit_depth, c.stride, &out);
    };
    benches.push_back(b);
  }
  {
    const av2vk::golden::AvmIdct8x8GoldenCase &c =
        av2vk::golden::kIdct8x8GoldenCases[2];
    const std::vector<int32_t> input(c.input, c.input + 64);
    const size_t dest_size = static_cast<size_t>(8) * c.stride;
    std::vector<uint16_t> dest(c.before, c.before + dest_size);
    if (!compute.HighbdIdct8x8Add(input, c.bit_depth, c.stride, &dest) ||
        !EqualVec(dest, c.after, dest_size)) {
      std::printf("VERIFY FAIL: idct8x8\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idct8x8_add";
    b.default_iterations = 20;
    b.run = [&compute, input, c, dest_size]() {
      std::vector<uint16_t> out(c.before, c.before + dest_size);
      return compute.HighbdIdct8x8Add(input, c.bit_depth, c.stride, &out);
    };
    benches.push_back(b);
  }
  // -------------------------------------------------------------------------
  // Composed block and frame pipeline (golden block case 6, frame case 0)
  {
    const av2vk::golden::AvmBlockEncodeGoldenCase &c =
        av2vk::golden::kBlockEncodeGoldenCases[6];
    const std::vector<uint16_t> src(c.src, c.src + 16);
    const std::vector<uint16_t> above(c.above, c.above + 4);
    const std::vector<uint16_t> left(c.left, c.left + 4);
    av2vk::IntraBlock4x4Params params;
    params.bit_depth = c.bit_depth;
    params.log_scale = c.log_scale;
    params.lossless = c.lossless != 0;
    params.adaptive_quant = c.adaptive != 0;
    params.zbin = {c.zbin[0], c.zbin[1]};
    params.rnd = {c.rnd[0], c.rnd[1]};
    params.quant = {c.quant[0], c.quant[1]};
    params.quant_shift = {c.quant_shift[0], c.quant_shift[1]};
    params.dequant = {c.dequant[0], c.dequant[1]};
    params.scan.assign(av2vk::golden::kBlock4x4Scan,
                        av2vk::golden::kBlock4x4Scan + 16);
    av2vk::IntraBlock4x4Result r;
    if (!av2vk::EncodeIntraBlock4x4(&compute, src, above, left, params, &r) ||
        !EqualVec(r.coeff, c.coeff, 16) || !EqualVec(r.qcoeff, c.qcoeff, 16) ||
        !EqualVec(r.dqcoeff, c.dqcoeff, 16) || r.eob != c.eob ||
        !EqualVec(r.recon, c.recon, 16)) {
      std::printf("VERIFY FAIL: block_encode_4x4\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "pipeline_encode_block_4x4";
    b.default_iterations = 20;
    b.run = [&compute, src, above, left, params]() {
      av2vk::IntraBlock4x4Result out;
      return av2vk::EncodeIntraBlock4x4(&compute, src, above, left, params, &out);
    };
    benches.push_back(b);
  }
  {
    const av2vk::golden::AvmFrameEncodeGoldenCase &c =
        av2vk::golden::kFrameEncodeGoldenCases[0];
    const size_t plane = static_cast<size_t>(c.width) * c.height;
    const std::vector<uint16_t> src(c.src, c.src + plane);
    av2vk::IntraBlock4x4Params params;
    params.bit_depth = c.bit_depth;
    params.log_scale = c.log_scale;
    params.lossless = c.lossless != 0;
    params.adaptive_quant = c.adaptive != 0;
    params.zbin = {c.zbin[0], c.zbin[1]};
    params.rnd = {c.rnd[0], c.rnd[1]};
    params.quant = {c.quant[0], c.quant[1]};
    params.quant_shift = {c.quant_shift[0], c.quant_shift[1]};
    params.dequant = {c.dequant[0], c.dequant[1]};
    params.scan.assign(av2vk::golden::kFrameEncodeScan,
                        av2vk::golden::kFrameEncodeScan + 16);
    av2vk::IntraFrameEncodeResult r;
    if (!av2vk::EncodeIntraFrameDc4x4(&compute, src, c.width, c.height, params, &r) ||
        !EqualVec(r.recon, c.recon, plane)) {
      std::printf("VERIFY FAIL: frame_encode_16x16\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "pipeline_encode_frame_16x16";
    b.default_iterations = 5;
    b.run = [&compute, src, c, params]() {
      av2vk::IntraFrameEncodeResult out;
      return av2vk::EncodeIntraFrameDc4x4(&compute, src, c.width, c.height, params, &out);
    };
    benches.push_back(b);
  }

  // -------------------------------------------------------------------------
  // fdct32x32 (golden case 4: lcg)
  {
    const av2vk::golden::AvmFdct32x32GoldenCase &c = av2vk::golden::kFdct32x32GoldenCases[4];
    const std::vector<int16_t> input(c.input, c.input + 32 * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdFdct32x32(input, c.stride, &got) || !EqualVec(got, c.expected, 1024)) {
      std::printf("VERIFY FAIL: fdct32x32\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_fdct32x32";
    b.default_iterations = 10;
    b.run = [&compute, input, c]() { std::vector<int32_t> out; return compute.HighbdFdct32x32(input, c.stride, &out); };
    benches.push_back(b);
  }
  // fdct64x64 (golden case 4: lcg)
  {
    const av2vk::golden::AvmFdct64x64GoldenCase &c = av2vk::golden::kFdct64x64GoldenCases[4];
    const std::vector<int16_t> input(c.input, c.input + 64 * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdFdct64x64(input, c.stride, &got) || !EqualVec(got, c.expected, 1024)) {
      std::printf("VERIFY FAIL: fdct64x64\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_fdct64x64";
    b.default_iterations = 5;
    b.run = [&compute, input, c]() { std::vector<int32_t> out; return compute.HighbdFdct64x64(input, c.stride, &out); };
    benches.push_back(b);
  }
  // idct32x32_add (golden case 2: bd12)
  {
    const av2vk::golden::AvmIdct32x32GoldenCase &c = av2vk::golden::kIdct32x32GoldenCases[2];
    const std::vector<int32_t> input(c.input, c.input + 1024);
    const size_t dest_size = static_cast<size_t>(32) * c.stride;
    std::vector<uint16_t> before(c.before, c.before + dest_size);
    std::vector<uint16_t> got = before;
    if (!compute.HighbdIdct32x32Add(input, c.bit_depth, c.stride, &got) || !EqualVec(got, c.after, dest_size)) {
      std::printf("VERIFY FAIL: idct32x32_add\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idct32x32_add";
    b.default_iterations = 10;
    b.run = [&compute, input, c, before]() { std::vector<uint16_t> d = before; return compute.HighbdIdct32x32Add(input, c.bit_depth, c.stride, &d); };
    benches.push_back(b);
  }
  // idct64x64_add (golden case 2: bd12)
  {
    const av2vk::golden::AvmIdct64x64GoldenCase &c = av2vk::golden::kIdct64x64GoldenCases[2];
    const std::vector<int32_t> input(c.input, c.input + 1024);
    const size_t dest_size = static_cast<size_t>(64) * c.stride;
    std::vector<uint16_t> before(c.before, c.before + dest_size);
    std::vector<uint16_t> got = before;
    if (!compute.HighbdIdct64x64Add(input, c.bit_depth, c.stride, &got) || !EqualVec(got, c.after, dest_size)) {
      std::printf("VERIFY FAIL: idct64x64_add\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idct64x64_add";
    b.default_iterations = 5;
    b.run = [&compute, input, c, before]() { std::vector<uint16_t> d = before; return compute.HighbdIdct64x64Add(input, c.bit_depth, c.stride, &d); };
    benches.push_back(b);
  }
  // idtx_forward_32x32 (golden case 6: idtx_32x32_bd10)
  {
    const av2vk::golden::AvmIdtxGoldenCase &c = av2vk::golden::kIdtxGoldenCases[6];
    const std::vector<int16_t> input(c.input, c.input + 32 * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdIdtxForward(input, c.stride, 32, &got) || !EqualVec(got, c.fwd_expected, 1024)) {
      std::printf("VERIFY FAIL: idtx_forward_32x32\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idtx_forward_32x32";
    b.default_iterations = 10;
    b.run = [&compute, input, c]() { std::vector<int32_t> out; return compute.HighbdIdtxForward(input, c.stride, 32, &out); };
    benches.push_back(b);
  }
  // idtx_inverse_32x32 (golden case 6: idtx_32x32_bd10)
  {
    const av2vk::golden::AvmIdtxGoldenCase &c = av2vk::golden::kIdtxGoldenCases[6];
    const std::vector<int32_t> inv_input(c.inv_input, c.inv_input + 1024);
    const size_t dest_size = static_cast<size_t>(32) * c.stride;
    const std::vector<uint16_t> before(c.before, c.before + dest_size);
    std::vector<uint16_t> got = before;
    if (!compute.HighbdIdtxInverseAdd(inv_input, 32, c.bit_depth, c.stride, &got) || !EqualVec(got, c.after, dest_size)) {
      std::printf("VERIFY FAIL: idtx_inverse_32x32\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idtx_inverse_32x32";
    b.default_iterations = 10;
    b.run = [&compute, inv_input, c, before]() { std::vector<uint16_t> d = before; return compute.HighbdIdtxInverseAdd(inv_input, 32, c.bit_depth, c.stride, &d); };
    benches.push_back(b);
  }
  // idtx_forward_8x16 (golden case 6: idtx_8x16_bd8)
  {
    const av2vk::golden::AvmIdtxRectGoldenCase &c = av2vk::golden::kIdtxRectGoldenCases[6];
    const std::vector<int16_t> input(c.input, c.input + c.height * c.stride);
    std::vector<int32_t> got;
    if (!compute.HighbdIdtxForward2D(input, c.stride, c.width, c.height, &got) || !EqualVec(got, c.fwd_expected, c.width * c.height)) {
      std::printf("VERIFY FAIL: idtx_forward_8x16\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_idtx_forward_8x16";
    b.default_iterations = 10;
    b.run = [&compute, input, c]() { std::vector<int32_t> out; return compute.HighbdIdtxForward2D(input, c.stride, c.width, c.height, &out); };
    benches.push_back(b);
  }
  // cfl_luma_32x32 (golden case 4: cfl_luma_32x32_f1_bd8_a0)
  {
    const av2vk::golden::AvmCflLumaGoldenCase &c = av2vk::golden::kCflLumaGoldenCases[4];
    const std::vector<uint16_t> luma(c.luma, c.luma + static_cast<size_t>(2 * c.chroma_height) * c.luma_stride);
    const size_t dst_size = static_cast<size_t>(c.chroma_height) * c.dst_stride;
    const std::vector<uint16_t> before(c.before, c.before + dst_size);
    std::vector<uint16_t> got = before;
    if (!compute.HighbdCflPredictLuma(luma, c.luma_stride, c.chroma_width, c.chroma_height, c.filter_type, c.alpha_q3, c.bit_depth, c.dst_stride, &got) || !EqualVec(got, c.after, dst_size)) {
      std::printf("VERIFY FAIL: cfl_luma_32x32\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_cfl_luma_32x32";
    b.default_iterations = 5;
    b.run = [&compute, luma, c, before]() { std::vector<uint16_t> d = before; return compute.HighbdCflPredictLuma(luma, c.luma_stride, c.chroma_width, c.chroma_height, c.filter_type, c.alpha_q3, c.bit_depth, c.dst_stride, &d); };
    benches.push_back(b);
  }
  // intra_directional_64x64 (golden case 8: z2_a157_64x64_bd12_luma)
  {
    const av2vk::golden::AvmDrIntraGoldenCase &c = av2vk::golden::kDrIntraGoldenCases[8];
    const size_t edge_len = static_cast<size_t>(c.width + c.height + 3);
    const std::vector<uint16_t> above(c.above, c.above + edge_len);
    const std::vector<uint16_t> left(c.left, c.left + edge_len);
    std::vector<uint16_t> got;
    if (!compute.HighbdDrIntraPredictor(c.angle, c.use_idif != 0, c.disable_edge_filter != 0, c.filter_type, above, left, c.width, c.height, c.width, c.bit_depth, &got) || !EqualVec(got, c.expected, static_cast<size_t>(c.width) * c.height)) {
      std::printf("VERIFY FAIL: intra_directional_64x64\n");
      verification_failed = true;
    }
    BenchCase b;
    b.name = "vk_intra_directional_64x64";
    b.default_iterations = 5;
    b.run = [&compute, above, left, c]() { std::vector<uint16_t> out; return compute.HighbdDrIntraPredictor(c.angle, c.use_idif != 0, c.disable_edge_filter != 0, c.filter_type, above, left, c.width, c.height, c.width, c.bit_depth, &out); };
    benches.push_back(b);
  }

  if (list_only) {
    for (const BenchCase &b : benches) std::printf("%s\n", b.name.c_str());
    return verification_failed ? 1 : 0;
  }

  bool any_bench_failed = verification_failed;
  int ran = 0;
  for (const BenchCase &b : benches) {
    if (!filter.empty() && b.name.find(filter) == std::string::npos) continue;
    const int iters =
        forced_iterations > 0 ? forced_iterations : b.default_iterations;
    // Warmup (also catches runtime failures).
    for (int i = 0; i < warmup; ++i) {
      if (!b.run()) {
        std::printf("%-28s FAIL: runtime error during warmup\n", b.name.c_str());
        any_bench_failed = true;
        break;
      }
    }
    std::vector<double> samples_ms;
    samples_ms.reserve(static_cast<size_t>(iters));
    bool runtime_ok = true;
    for (int i = 0; i < iters; ++i) {
      const auto t0 = std::chrono::steady_clock::now();
      const bool ok = b.run();
      const auto t1 = std::chrono::steady_clock::now();
      const double ms =
          std::chrono::duration<double, std::milli>(t1 - t0).count();
      if (!ok) {
        runtime_ok = false;
        break;
      }
      samples_ms.push_back(ms);
    }
    if (!runtime_ok) {
      std::printf("%-28s FAIL: runtime error\n", b.name.c_str());
      any_bench_failed = true;
      continue;
    }
    std::sort(samples_ms.begin(), samples_ms.end());
    double sum = 0.0;
    for (double v : samples_ms) sum += v;
    const double min_ms = samples_ms.front();
    const double median_ms = samples_ms[samples_ms.size() / 2];
    const double mean_ms = sum / static_cast<double>(samples_ms.size());
    const double max_ms = samples_ms.back();
    std::printf("%-28s iters=%4d min=%9.4f ms median=%9.4f ms mean=%9.4f ms max=%9.4f ms\n",
                b.name.c_str(), iters, min_ms, median_ms, mean_ms, max_ms);
    ++ran;
  }
  if (ran == 0) {
    std::printf("no benchmark matched filter '%s'\n", filter.c_str());
    return 2;
  }
  if (any_bench_failed) {
    std::printf("BENCH RESULT: FAIL (verification or runtime failure)\n");
    return 1;
  }
  std::printf("BENCH RESULT: PASS (%d benchmarks, all timed paths verified against AVM goldens)\n",
              ran);
  return 0;
}
