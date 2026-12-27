// Second real GPU slice: build-time SPIR-V shader + Vulkan compute dispatch
// writing into a storage buffer, read back and verified on the host.
#include <av2vk/vk_compute.h>
#include <av2vk/vk_runtime.h>

#include <cstdint>
#include <cstdio>
#include <vector>

int main() {
  if (!av2vk::IsVulkanLoaderAvailable()) {
    std::printf("SKIP: Vulkan loader (vulkan-1.dll / libvulkan) not available\n");
    return 0;
  }
  if (av2vk::EnumerateVulkanComputeDevices().empty()) {
    std::printf("SKIP: no Vulkan compute device available\n");
    return 0;
  }

  av2vk::VulkanCompute compute;
  if (!compute.Initialize()) {
    std::printf("FAIL: VulkanCompute::Initialize: %s\n",
                compute.last_error().c_str());
    return 1;
  }
  std::printf("compute_device name=\"%s\"\n", compute.device().name.c_str());

  const int n = 1024;
  const int32_t base = 1000;
  std::vector<int32_t> values(n, -1);
  if (!compute.FillInt32(base, &values)) {
    std::printf("FAIL: VulkanCompute::FillInt32: %s\n",
                compute.last_error().c_str());
    return 1;
  }

  int mismatches = 0;
  for (int i = 0; i < n; ++i) {
    if (values[i] != base + i) {
      mismatches++;
    }
  }
  std::printf("values[0]=%d values[1]=%d values[%d]=%d mismatches=%d\n",
              values[0], values[1], n - 1, values[n - 1], mismatches);
  if (mismatches != 0) {
    std::printf("FAIL: compute shader output mismatch\n");
    return 1;
  }
  std::printf("vk_compute_test PASS (%d elements)\n", n);
  return 0;
}
