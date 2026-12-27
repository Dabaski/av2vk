// Vulkan compute runtime layer (l2_gpurt) for the AV2 Vulkan encoder.
// See AGENTS.md section 9: GPU API target is Vulkan compute (SPIR-V).
#ifndef AV2VK_VK_RUNTIME_H_
#define AV2VK_VK_RUNTIME_H_

#include <cstdint>
#include <string>
#include <vector>

namespace av2vk {

// Information about one Vulkan compute-capable physical device.
struct VulkanDeviceInfo {
  std::string name;
  uint32_t api_version = 0;       // VkPhysicalDeviceProperties::apiVersion
  uint32_t driver_version = 0;    // VkPhysicalDeviceProperties::driverVersion
  uint32_t vendor_id = 0;
  uint32_t device_id = 0;
  bool discrete_gpu = false;
  uint32_t compute_queue_family = UINT32_MAX;
  uint64_t device_local_bytes = 0;
};

// Returns true when the platform Vulkan loader (vulkan-1.dll on Windows,
// libvulkan.so.1 on Linux) can be loaded and vkGetInstanceProcAddr resolved.
// Never throws.
bool IsVulkanLoaderAvailable();

// Creates a temporary Vulkan instance, enumerates physical devices that have
// at least one compute queue, and returns their properties. Returns an empty
// vector when the loader or Vulkan instance is unavailable. Never throws.
// The name is historical: this is the device discovery primitive used by the
// runtime.
std::vector<VulkanDeviceInfo> EnumerateVulkanComputeDevices();

}  // namespace av2vk

#endif  // AV2VK_VK_RUNTIME_H_
