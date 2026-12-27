// Vulkan compute execution (l2_gpurt) for the AV2 Vulkan encoder.
// First compute slice: create a logical device and run the build-time-compiled
// SPIR-V fill shader over an int32 buffer.
#ifndef AV2VK_VK_COMPUTE_H_
#define AV2VK_VK_COMPUTE_H_

#include <cstdint>
#include <string>
#include <vector>

#include "av2vk/vk_runtime.h"

namespace av2vk {

class VulkanCompute {
 public:
  VulkanCompute();
  ~VulkanCompute();

  VulkanCompute(const VulkanCompute &) = delete;
  VulkanCompute &operator=(const VulkanCompute &) = delete;

  // Creates a Vulkan instance, selects the first suitable compute device
  // (preferring a discrete GPU), and creates a logical device and queue.
  // Returns false with last_error() set when Vulkan is unavailable or fails.
  bool Initialize();

  bool is_initialized() const;

  // Valid after Initialize() returns true.
  const VulkanDeviceInfo &device() const;

  const std::string &last_error() const;

  // Dispatches the build-time SPIR-V shader shaders/fill.comp.spv over
  // values->size() int32 elements. On success values[i] == base + i.
  // Returns false with last_error() set on any failure.
  bool FillInt32(int32_t base, std::vector<int32_t> *values);

  // Dispatches the build-time SPIR-V shader shaders/satd.comp.spv over coeff
  // and writes sum(abs(coeff[i])) to *result. coeff must be non-empty and
  // *result must be non-null. Mirrors AVM v1.0.0 avm_satd_c. Returns false
  // with last_error() set on any failure.
  bool Satd(const std::vector<int32_t> &coeff, int32_t *result);

  // Dispatches the build-time SPIR-V shader shaders/sad.comp.spv over a
  // width x height block. src and ref are 16-bit samples with src_stride and
  // ref_stride in samples; both vectors must hold at least height * stride
  // samples. Writes sum(abs(src - ref)) to *result. Mirrors AVM v1.0.0
  // avm_highbd_sad<W>x<H>_c. Returns false with last_error() set on failure.
  bool Sad(const std::vector<uint16_t> &src, int src_stride,
            const std::vector<uint16_t> &ref, int ref_stride, int width,
            int height, uint32_t *result);

  // Dispatches the build-time SPIR-V shader shaders/fdct4x4.comp.spv over a
  // 4x4 int16 residual block. input must hold at least 3 * stride + 4
  // samples; output is resized to 16 int32 coefficients. Mirrors AVM v1.0.0
  // avm_fdct4x4_c (avm_dsp/fwd_txfm.c). Returns false on failure.
  bool Fdct4x4(const std::vector<int16_t> &input, int stride,
                std::vector<int32_t> *output);

 private:
  struct Impl;
  Impl *impl_;
};

}  // namespace av2vk

#endif  // AV2VK_VK_COMPUTE_H_
