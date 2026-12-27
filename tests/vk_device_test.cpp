// First real GPU slice: find the Vulkan loader and enumerate compute devices.
#include <av2vk/vk_runtime.h>

#include <cstdio>
#include <cstdint>
#include <vector>

int main() {
  if (!av2vk::IsVulkanLoaderAvailable()) {
    std::printf("SKIP: Vulkan loader (vulkan-1.dll / libvulkan) not available\n");
    return 0;
  }

  const std::vector<av2vk::VulkanDeviceInfo> devices =
      av2vk::EnumerateVulkanComputeDevices();
  if (devices.empty()) {
    std::printf("SKIP: no Vulkan compute device available\n");
    return 0;
  }

  bool any_valid = false;
  for (const av2vk::VulkanDeviceInfo &d : devices) {
    std::printf(
        "vulkan_device name=\"%s\" api=%u.%u.%u driver=0x%08x vendor=0x%04x "
        "device=0x%04x discrete=%d compute_queue_family=%u "
        "device_local_bytes=%llu\n",
        d.name.c_str(), d.api_version >> 22,
        (d.api_version >> 12) & 0x3ffu, d.api_version & 0xfffu,
        d.driver_version, d.vendor_id, d.device_id, d.discrete_gpu ? 1 : 0,
        d.compute_queue_family,
        static_cast<unsigned long long>(d.device_local_bytes));
    if (d.compute_queue_family != UINT32_MAX && d.device_local_bytes > 0 &&
        d.api_version >= (1u << 22)) {
      any_valid = true;
    }
  }

  if (!any_valid) {
    std::printf("FAIL: no device with a compute queue, device-local memory and Vulkan >= 1.0\n");
    return 1;
  }
  std::printf("vk_device_test PASS (%u device(s))\n",
              static_cast<unsigned>(devices.size()));
  return 0;
}
