// Vulkan compute runtime layer (l2_gpurt) for the AV2 Vulkan encoder.
// Dynamically loads the Vulkan loader so that a missing loader yields a clean
// SKIP/error instead of a startup failure.
#include "av2vk/vk_runtime.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <cstring>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace av2vk {
namespace {

void *LoadVulkanLoader() {
#ifdef _WIN32
  static HMODULE loader = nullptr;
  if (loader == nullptr) {
    loader = LoadLibraryA("vulkan-1.dll");
  }
  return static_cast<void *>(loader);
#else
  static void *loader = nullptr;
  if (loader == nullptr) {
    loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (loader == nullptr) {
      loader = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    }
  }
  return loader;
#endif
}

void *LoadSymbol(void *loader, const char *name) {
#ifdef _WIN32
  return reinterpret_cast<void *>(
      GetProcAddress(static_cast<HMODULE>(loader), name));
#else
  return dlsym(loader, name);
#endif
}

template <typename Fn>
Fn ResolveInstanceProc(PFN_vkGetInstanceProcAddr get_proc, VkInstance instance,
                         const char *name) {
  return reinterpret_cast<Fn>(get_proc(instance, name));
}

}  // namespace

bool IsVulkanLoaderAvailable() {
  void *loader = LoadVulkanLoader();
  if (loader == nullptr) {
    return false;
  }
  return LoadSymbol(loader, "vkGetInstanceProcAddr") != nullptr;
}

std::vector<VulkanDeviceInfo> EnumerateVulkanComputeDevices() {
  std::vector<VulkanDeviceInfo> result;
  void *loader = LoadVulkanLoader();
  if (loader == nullptr) {
    return result;
  }
  auto get_instance_proc_addr =
      reinterpret_cast<PFN_vkGetInstanceProcAddr>(
          LoadSymbol(loader, "vkGetInstanceProcAddr"));
  if (get_instance_proc_addr == nullptr) {
    return result;
  }

  auto create_instance = ResolveInstanceProc<PFN_vkCreateInstance>(
      get_instance_proc_addr, VK_NULL_HANDLE, "vkCreateInstance");
  if (create_instance == nullptr) {
    return result;
  }

  VkApplicationInfo app_info;
  std::memset(&app_info, 0, sizeof(app_info));
  app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app_info.pApplicationName = "av2vk";
  app_info.applicationVersion = VK_MAKE_VERSION(0, 0, 1);
  app_info.pEngineName = "av2vk";
  app_info.engineVersion = VK_MAKE_VERSION(0, 0, 1);
  app_info.apiVersion = VK_API_VERSION_1_1;

  VkInstanceCreateInfo create_info;
  std::memset(&create_info, 0, sizeof(create_info));
  create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  create_info.pApplicationInfo = &app_info;

  VkInstance instance = VK_NULL_HANDLE;
  if (create_instance(&create_info, nullptr, &instance) != VK_SUCCESS ||
      instance == VK_NULL_HANDLE) {
    return result;
  }

  auto enumerate_physical_devices =
      ResolveInstanceProc<PFN_vkEnumeratePhysicalDevices>(
          get_instance_proc_addr, instance, "vkEnumeratePhysicalDevices");
  auto get_physical_device_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceProperties>(
          get_instance_proc_addr, instance, "vkGetPhysicalDeviceProperties");
  auto get_queue_family_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
          get_instance_proc_addr, instance,
          "vkGetPhysicalDeviceQueueFamilyProperties");
  auto get_memory_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceMemoryProperties>(
          get_instance_proc_addr, instance,
          "vkGetPhysicalDeviceMemoryProperties");
  auto destroy_instance = ResolveInstanceProc<PFN_vkDestroyInstance>(
      get_instance_proc_addr, instance, "vkDestroyInstance");

  if (enumerate_physical_devices == nullptr ||
      get_physical_device_properties == nullptr ||
      get_queue_family_properties == nullptr ||
      get_memory_properties == nullptr || destroy_instance == nullptr) {
    destroy_instance(instance, nullptr);
    return result;
  }

  uint32_t device_count = 0;
  if (enumerate_physical_devices(instance, &device_count, nullptr) !=
      VK_SUCCESS) {
    destroy_instance(instance, nullptr);
    return result;
  }
  std::vector<VkPhysicalDevice> devices(device_count);
  if (device_count > 0 &&
      enumerate_physical_devices(instance, &device_count, devices.data()) !=
          VK_SUCCESS) {
    destroy_instance(instance, nullptr);
    return result;
  }

  for (VkPhysicalDevice physical : devices) {
    VkPhysicalDeviceProperties props;
    get_physical_device_properties(physical, &props);

    uint32_t queue_family_count = 0;
    get_queue_family_properties(physical, &queue_family_count, nullptr);
    std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
    if (queue_family_count > 0) {
      get_queue_family_properties(physical, &queue_family_count,
                                   queue_families.data());
    }

    uint32_t compute_family = UINT32_MAX;
    for (uint32_t i = 0; i < queue_family_count; ++i) {
      if (queue_families[i].queueCount > 0 &&
          (queue_families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0) {
        compute_family = i;
        break;
      }
    }

    VkPhysicalDeviceMemoryProperties memory_props;
    get_memory_properties(physical, &memory_props);
    uint64_t device_local = 0;
    for (uint32_t i = 0; i < memory_props.memoryHeapCount; ++i) {
      if ((memory_props.memoryHeaps[i].flags &
           VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
        device_local += static_cast<uint64_t>(memory_props.memoryHeaps[i].size);
      }
    }

    VulkanDeviceInfo info;
    info.name = std::string(props.deviceName);
    info.api_version = props.apiVersion;
    info.driver_version = props.driverVersion;
    info.vendor_id = props.vendorID;
    info.device_id = props.deviceID;
    info.discrete_gpu =
        props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    info.compute_queue_family = compute_family;
    info.device_local_bytes = device_local;
    result.push_back(info);
  }

  destroy_instance(instance, nullptr);
  return result;
}

}  // namespace av2vk
