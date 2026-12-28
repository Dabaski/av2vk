// Vulkan compute execution (l2_gpurt) for the AV2 Vulkan encoder.
#include "av2vk/vk_compute.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "vk_loader.h"

#ifndef AV2VK_SHADER_DIR
#define AV2VK_SHADER_DIR "."
#endif

namespace av2vk {
namespace {

struct PushConstants {
  int32_t count;
  int32_t base;
};
static_assert(sizeof(PushConstants) == 8, "push constants must be 8 bytes");

template <typename Fn>
Fn ResolveInstanceProc(PFN_vkGetInstanceProcAddr get_proc, VkInstance instance,
                         const char *name) {
  return reinterpret_cast<Fn>(get_proc(instance, name));
}

template <typename Fn>
Fn ResolveDeviceProc(PFN_vkGetDeviceProcAddr get_proc, VkDevice device,
                       const char *name) {
  return reinterpret_cast<Fn>(get_proc(device, name));
}

bool ReadSpirvFile(const std::string &path, std::vector<uint32_t> *words,
                     std::string *error) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) {
    *error = "cannot open SPIR-V shader: " + path;
    return false;
  }
  const std::streamsize bytes = in.tellg();
  if (bytes <= 0 || (bytes % 4) != 0) {
    *error = "invalid SPIR-V shader size: " + std::to_string(bytes);
    return false;
  }
  words->resize(static_cast<size_t>(bytes) / sizeof(uint32_t));
  in.seekg(0, std::ios::beg);
  if (!in.read(reinterpret_cast<char *>(words->data()), bytes)) {
    *error = "failed reading SPIR-V shader: " + path;
    return false;
  }
  return true;
}

uint32_t FindHostVisibleCoherentMemoryType(
    const VkPhysicalDeviceMemoryProperties &mem_props, uint32_t type_bits) {
  uint32_t fallback_type = UINT32_MAX;
  for (uint32_t i = 0; i < mem_props.memoryTypeCount; ++i) {
    if ((type_bits & (1u << i)) == 0) {
      continue;
    }
    const VkMemoryPropertyFlags flags = mem_props.memoryTypes[i].propertyFlags;
    if ((flags & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                   VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) !=
        (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
         VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
      continue;
    }
    if ((flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0) {
      return i;
    }
    if (fallback_type == UINT32_MAX) {
      fallback_type = i;
    }
  }
  return fallback_type;
}

}  // namespace

struct VulkanCompute::Impl {
  bool initialized = false;
  std::string last_error;
  VulkanDeviceInfo device_info;

  PFN_vkGetInstanceProcAddr get_instance_proc_addr = nullptr;
  PFN_vkGetDeviceProcAddr get_device_proc_addr = nullptr;
  PFN_vkDestroyInstance destroy_instance = nullptr;
  PFN_vkDestroyDevice destroy_device = nullptr;
  PFN_vkGetDeviceQueue get_device_queue = nullptr;
  PFN_vkCreateBuffer create_buffer = nullptr;
  PFN_vkDestroyBuffer destroy_buffer = nullptr;
  PFN_vkGetBufferMemoryRequirements get_buffer_memory_requirements = nullptr;
  PFN_vkAllocateMemory allocate_memory = nullptr;
  PFN_vkFreeMemory free_memory = nullptr;
  PFN_vkBindBufferMemory bind_buffer_memory = nullptr;
  PFN_vkMapMemory map_memory = nullptr;
  PFN_vkUnmapMemory unmap_memory = nullptr;
  PFN_vkCreateShaderModule create_shader_module = nullptr;
  PFN_vkDestroyShaderModule destroy_shader_module = nullptr;
  PFN_vkCreateDescriptorSetLayout create_descriptor_set_layout = nullptr;
  PFN_vkDestroyDescriptorSetLayout destroy_descriptor_set_layout = nullptr;
  PFN_vkCreatePipelineLayout create_pipeline_layout = nullptr;
  PFN_vkDestroyPipelineLayout destroy_pipeline_layout = nullptr;
  PFN_vkCreateComputePipelines create_compute_pipelines = nullptr;
  PFN_vkDestroyPipeline destroy_pipeline = nullptr;
  PFN_vkCreateDescriptorPool create_descriptor_pool = nullptr;
  PFN_vkDestroyDescriptorPool destroy_descriptor_pool = nullptr;
  PFN_vkAllocateDescriptorSets allocate_descriptor_sets = nullptr;
  PFN_vkUpdateDescriptorSets update_descriptor_sets = nullptr;
  PFN_vkCreateCommandPool create_command_pool = nullptr;
  PFN_vkDestroyCommandPool destroy_command_pool = nullptr;
  PFN_vkAllocateCommandBuffers allocate_command_buffers = nullptr;
  PFN_vkFreeCommandBuffers free_command_buffers = nullptr;
  PFN_vkBeginCommandBuffer begin_command_buffer = nullptr;
  PFN_vkEndCommandBuffer end_command_buffer = nullptr;
  PFN_vkCmdBindPipeline cmd_bind_pipeline = nullptr;
  PFN_vkCmdBindDescriptorSets cmd_bind_descriptor_sets = nullptr;
  PFN_vkCmdPushConstants cmd_push_constants = nullptr;
  PFN_vkCmdDispatch cmd_dispatch = nullptr;
  PFN_vkCmdPipelineBarrier cmd_pipeline_barrier = nullptr;
  PFN_vkQueueSubmit queue_submit = nullptr;
  PFN_vkQueueWaitIdle queue_wait_idle = nullptr;
  PFN_vkGetPhysicalDeviceMemoryProperties get_memory_properties = nullptr;

  VkInstance instance = VK_NULL_HANDLE;
  VkPhysicalDevice physical_device = VK_NULL_HANDLE;
  VkDevice device = VK_NULL_HANDLE;
  VkQueue queue = VK_NULL_HANDLE;
  uint32_t queue_family = 0;
  VkPhysicalDeviceMemoryProperties memory_properties = {};
};

VulkanCompute::VulkanCompute() : impl_(new Impl()) {}

VulkanCompute::~VulkanCompute() {
  if (impl_ != nullptr) {
    if (impl_->device != VK_NULL_HANDLE && impl_->destroy_device != nullptr) {
      impl_->destroy_device(impl_->device, nullptr);
    }
    if (impl_->instance != VK_NULL_HANDLE && impl_->destroy_instance != nullptr) {
      impl_->destroy_instance(impl_->instance, nullptr);
    }
    delete impl_;
    impl_ = nullptr;
  }
}

bool VulkanCompute::Initialize() {
  Impl &s = *impl_;
  s.last_error.clear();
  if (s.initialized) {
    return true;
  }

  if (internal::LoadVulkanLibrary() == nullptr) {
    s.last_error = "Vulkan loader not available";
    return false;
  }
  auto get_proc = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
      internal::LoadVulkanSymbol("vkGetInstanceProcAddr"));
  if (get_proc == nullptr) {
    s.last_error = "vkGetInstanceProcAddr not found";
    return false;
  }
  s.get_instance_proc_addr = get_proc;

  auto create_instance = ResolveInstanceProc<PFN_vkCreateInstance>(
      get_proc, VK_NULL_HANDLE, "vkCreateInstance");
  if (create_instance == nullptr) {
    s.last_error = "vkCreateInstance not found";
    return false;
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

  VkResult vr = create_instance(&create_info, nullptr, &s.instance);
  if (vr != VK_SUCCESS || s.instance == VK_NULL_HANDLE) {
    s.instance = VK_NULL_HANDLE;
    s.last_error = "vkCreateInstance failed, VkResult=" + std::to_string(vr);
    return false;
  }

  s.destroy_instance = ResolveInstanceProc<PFN_vkDestroyInstance>(
      get_proc, s.instance, "vkDestroyInstance");
  auto enumerate_physical_devices =
      ResolveInstanceProc<PFN_vkEnumeratePhysicalDevices>(
          get_proc, s.instance, "vkEnumeratePhysicalDevices");
  auto get_physical_device_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceProperties>(
          get_proc, s.instance, "vkGetPhysicalDeviceProperties");
  auto get_queue_family_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>(
          get_proc, s.instance, "vkGetPhysicalDeviceQueueFamilyProperties");
  auto get_memory_properties =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceMemoryProperties>(
          get_proc, s.instance, "vkGetPhysicalDeviceMemoryProperties");
  auto create_device = ResolveInstanceProc<PFN_vkCreateDevice>(
      get_proc, s.instance, "vkCreateDevice");
  s.get_device_proc_addr = ResolveInstanceProc<PFN_vkGetDeviceProcAddr>(
      get_proc, s.instance, "vkGetDeviceProcAddr");

  if (!s.destroy_instance || !enumerate_physical_devices ||
      !get_physical_device_properties || !get_queue_family_properties ||
      !get_memory_properties || !create_device || !s.get_device_proc_addr) {
    s.last_error = "required Vulkan instance functions are missing";
    s.destroy_instance(s.instance, nullptr);
    s.instance = VK_NULL_HANDLE;
    return false;
  }

  uint32_t device_count = 0;
  vr = enumerate_physical_devices(s.instance, &device_count, nullptr);
  if (vr != VK_SUCCESS || device_count == 0) {
    s.last_error = "no Vulkan physical devices, VkResult=" + std::to_string(vr);
    s.destroy_instance(s.instance, nullptr);
    s.instance = VK_NULL_HANDLE;
    return false;
  }
  std::vector<VkPhysicalDevice> physical_devices(device_count);
  vr = enumerate_physical_devices(s.instance, &device_count,
                                   physical_devices.data());
  if (vr != VK_SUCCESS) {
    s.last_error = "vkEnumeratePhysicalDevices failed, VkResult=" +
                    std::to_string(vr);
    s.destroy_instance(s.instance, nullptr);
    s.instance = VK_NULL_HANDLE;
    return false;
  }

  // Choose a discrete GPU with a compute queue and the most device-local
  // memory; otherwise the first compute-capable device.
  uint64_t best_score = 0;
  bool found = false;
  for (VkPhysicalDevice phys : physical_devices) {
    VkPhysicalDeviceProperties props;
    get_physical_device_properties(phys, &props);
    uint32_t family_count = 0;
    get_queue_family_properties(phys, &family_count, nullptr);
    std::vector<VkQueueFamilyProperties> families(family_count);
    if (family_count > 0) {
      get_queue_family_properties(phys, &family_count, families.data());
    }
    uint32_t compute_family = UINT32_MAX;
    for (uint32_t i = 0; i < family_count; ++i) {
      if (families[i].queueCount > 0 &&
          (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0) {
        compute_family = i;
        break;
      }
    }
    if (compute_family == UINT32_MAX) {
      continue;
    }
    VkPhysicalDeviceMemoryProperties mem_props;
    get_memory_properties(phys, &mem_props);
    uint64_t device_local = 0;
    for (uint32_t i = 0; i < mem_props.memoryHeapCount; ++i) {
      if ((mem_props.memoryHeaps[i].flags &
           VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0) {
        device_local += static_cast<uint64_t>(mem_props.memoryHeaps[i].size);
      }
    }
    bool discrete = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    uint64_t score = device_local + (discrete ? (1ull << 62) : 0);
    if (!found || score > best_score) {
      found = true;
      best_score = score;
      s.physical_device = phys;
      s.queue_family = compute_family;
      s.device_info.name = std::string(props.deviceName);
      s.device_info.api_version = props.apiVersion;
      s.device_info.driver_version = props.driverVersion;
      s.device_info.vendor_id = props.vendorID;
      s.device_info.device_id = props.deviceID;
      s.device_info.discrete_gpu = discrete;
      s.device_info.compute_queue_family = compute_family;
      s.device_info.device_local_bytes = device_local;
    }
  }
  if (!found) {
    s.last_error = "no Vulkan compute-capable physical device";
    s.destroy_instance(s.instance, nullptr);
    s.instance = VK_NULL_HANDLE;
    return false;
  }

  float priority = 1.0f;
  VkDeviceQueueCreateInfo queue_info;
  std::memset(&queue_info, 0, sizeof(queue_info));
  queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
  queue_info.queueFamilyIndex = s.queue_family;
  queue_info.queueCount = 1;
  queue_info.pQueuePriorities = &priority;

  // Enable 64-bit integer arithmetic when the device supports it (the RTX
  // 3090 reports shaderInt64 = true). Required by fdct4x4.comp's int64
  // intermediates, which mirror AVM's tran_high_t arithmetic.
  auto get_physical_device_features =
      ResolveInstanceProc<PFN_vkGetPhysicalDeviceFeatures>(
          get_proc, s.instance, "vkGetPhysicalDeviceFeatures");
  VkPhysicalDeviceFeatures supported_features;
  std::memset(&supported_features, 0, sizeof(supported_features));
  if (get_physical_device_features != nullptr) {
    get_physical_device_features(s.physical_device, &supported_features);
  }
  VkPhysicalDeviceFeatures enabled_features;
  std::memset(&enabled_features, 0, sizeof(enabled_features));
  enabled_features.shaderInt64 = supported_features.shaderInt64;

  VkDeviceCreateInfo device_info;
  std::memset(&device_info, 0, sizeof(device_info));
  device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
  device_info.queueCreateInfoCount = 1;
  device_info.pQueueCreateInfos = &queue_info;
  device_info.pEnabledFeatures = &enabled_features;

  vr = create_device(s.physical_device, &device_info, nullptr, &s.device);
  if (vr != VK_SUCCESS || s.device == VK_NULL_HANDLE) {
    s.device = VK_NULL_HANDLE;
    s.last_error = "vkCreateDevice failed, VkResult=" + std::to_string(vr);
    s.destroy_instance(s.instance, nullptr);
    s.instance = VK_NULL_HANDLE;
    return false;
  }

#define AV2VK_RESOLVE_DEVICE(member, name)                                  \
  s.member = ResolveDeviceProc<decltype(s.member)>(                         \
      s.get_device_proc_addr, s.device, name);                              \
  if (s.member == nullptr) {                                               \
    s.last_error = std::string("missing Vulkan device function: ") + name; \
    s.destroy_device(s.device, nullptr);                                   \
    s.device = VK_NULL_HANDLE;                                             \
    s.destroy_instance(s.instance, nullptr);                               \
    s.instance = VK_NULL_HANDLE;                                           \
    return false;                                                           \
  }
  AV2VK_RESOLVE_DEVICE(destroy_device, "vkDestroyDevice")
  AV2VK_RESOLVE_DEVICE(get_device_queue, "vkGetDeviceQueue")
  AV2VK_RESOLVE_DEVICE(create_buffer, "vkCreateBuffer")
  AV2VK_RESOLVE_DEVICE(destroy_buffer, "vkDestroyBuffer")
  AV2VK_RESOLVE_DEVICE(get_buffer_memory_requirements,
                        "vkGetBufferMemoryRequirements")
  AV2VK_RESOLVE_DEVICE(allocate_memory, "vkAllocateMemory")
  AV2VK_RESOLVE_DEVICE(free_memory, "vkFreeMemory")
  AV2VK_RESOLVE_DEVICE(bind_buffer_memory, "vkBindBufferMemory")
  AV2VK_RESOLVE_DEVICE(map_memory, "vkMapMemory")
  AV2VK_RESOLVE_DEVICE(unmap_memory, "vkUnmapMemory")
  AV2VK_RESOLVE_DEVICE(create_shader_module, "vkCreateShaderModule")
  AV2VK_RESOLVE_DEVICE(destroy_shader_module, "vkDestroyShaderModule")
  AV2VK_RESOLVE_DEVICE(create_descriptor_set_layout,
                        "vkCreateDescriptorSetLayout")
  AV2VK_RESOLVE_DEVICE(destroy_descriptor_set_layout,
                        "vkDestroyDescriptorSetLayout")
  AV2VK_RESOLVE_DEVICE(create_pipeline_layout, "vkCreatePipelineLayout")
  AV2VK_RESOLVE_DEVICE(destroy_pipeline_layout, "vkDestroyPipelineLayout")
  AV2VK_RESOLVE_DEVICE(create_compute_pipelines,
                        "vkCreateComputePipelines")
  AV2VK_RESOLVE_DEVICE(destroy_pipeline, "vkDestroyPipeline")
  AV2VK_RESOLVE_DEVICE(create_descriptor_pool, "vkCreateDescriptorPool")
  AV2VK_RESOLVE_DEVICE(destroy_descriptor_pool, "vkDestroyDescriptorPool")
  AV2VK_RESOLVE_DEVICE(allocate_descriptor_sets,
                        "vkAllocateDescriptorSets")
  AV2VK_RESOLVE_DEVICE(update_descriptor_sets, "vkUpdateDescriptorSets")
  AV2VK_RESOLVE_DEVICE(create_command_pool, "vkCreateCommandPool")
  AV2VK_RESOLVE_DEVICE(destroy_command_pool, "vkDestroyCommandPool")
  AV2VK_RESOLVE_DEVICE(allocate_command_buffers,
                        "vkAllocateCommandBuffers")
  AV2VK_RESOLVE_DEVICE(free_command_buffers, "vkFreeCommandBuffers")
  AV2VK_RESOLVE_DEVICE(begin_command_buffer, "vkBeginCommandBuffer")
  AV2VK_RESOLVE_DEVICE(end_command_buffer, "vkEndCommandBuffer")
  AV2VK_RESOLVE_DEVICE(cmd_bind_pipeline, "vkCmdBindPipeline")
  AV2VK_RESOLVE_DEVICE(cmd_bind_descriptor_sets,
                        "vkCmdBindDescriptorSets")
  AV2VK_RESOLVE_DEVICE(cmd_push_constants, "vkCmdPushConstants")
  AV2VK_RESOLVE_DEVICE(cmd_dispatch, "vkCmdDispatch")
  AV2VK_RESOLVE_DEVICE(cmd_pipeline_barrier, "vkCmdPipelineBarrier")
  AV2VK_RESOLVE_DEVICE(queue_submit, "vkQueueSubmit")
  AV2VK_RESOLVE_DEVICE(queue_wait_idle, "vkQueueWaitIdle")
#undef AV2VK_RESOLVE_DEVICE

  s.get_memory_properties = get_memory_properties;
  get_memory_properties(s.physical_device, &s.memory_properties);
  s.get_device_queue(s.device, s.queue_family, 0, &s.queue);
  s.initialized = true;
  return true;
}

bool VulkanCompute::is_initialized() const { return impl_->initialized; }

const VulkanDeviceInfo &VulkanCompute::device() const {
  return impl_->device_info;
}

const std::string &VulkanCompute::last_error() const {
  return impl_->last_error;
}

bool VulkanCompute::FillInt32(int32_t base, std::vector<int32_t> *values) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (values == nullptr) {
    s.last_error = "values is null";
    return false;
  }
  if (values->empty()) {
    return true;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fill.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    if (buffer != VK_NULL_HANDLE) {
      s.destroy_buffer(s.device, buffer, nullptr);
    }
    if (memory != VK_NULL_HANDLE) {
      s.free_memory(s.device, memory, nullptr);
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding binding;
  std::memset(&binding, 0, sizeof(binding));
  binding.binding = 0;
  binding.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  binding.descriptorCount = 1;
  binding.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;

  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 1;
  set_layout_info.pBindings = &binding;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(PushConstants);

  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  // Storage buffer, host-visible and coherent for the first synchronous slice.
  VkBufferCreateInfo buffer_info;
  std::memset(&buffer_info, 0, sizeof(buffer_info));
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = values->size() * sizeof(int32_t);
  buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateBuffer", vr);
  }

  VkMemoryRequirements requirements;
  s.get_buffer_memory_requirements(s.device, buffer, &requirements);

  const uint32_t memory_type = FindHostVisibleCoherentMemoryType(
      s.memory_properties, requirements.memoryTypeBits);
  if (memory_type == UINT32_MAX) {
    s.last_error = "no host-visible coherent memory type for storage buffer";
    cleanup();
    return false;
  }

  VkMemoryAllocateInfo alloc_info;
  std::memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = requirements.size;
  alloc_info.memoryTypeIndex = memory_type;
  vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memory);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateMemory", vr);
  }
  vr = s.bind_buffer_memory(s.device, buffer, memory, 0);
  if (vr != VK_SUCCESS) {
    return fail("vkBindBufferMemory", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memory, 0, values->size() * sizeof(int32_t), 0,
                     &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (host write)", vr);
  }
  std::memcpy(mapped, values->data(), values->size() * sizeof(int32_t));
  s.unmap_memory(s.device, memory);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 1;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo descriptor_buffer_info;
  descriptor_buffer_info.buffer = buffer;
  descriptor_buffer_info.offset = 0;
  descriptor_buffer_info.range = VK_WHOLE_SIZE;
  VkWriteDescriptorSet write;
  std::memset(&write, 0, sizeof(write));
  write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
  write.dstSet = descriptor_set;
  write.dstBinding = 0;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  write.pBufferInfo = &descriptor_buffer_info;
  s.update_descriptor_sets(s.device, 1, &write, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  PushConstants pc;
  pc.count = static_cast<int32_t>(values->size());
  pc.base = base;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  const uint32_t groups =
      static_cast<uint32_t>((values->size() + 63) / 64);
  s.cmd_dispatch(command_buffer, groups, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memory, 0, values->size() * sizeof(int32_t), 0,
                     &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (host read)", vr);
  }
  std::memcpy(values->data(), mapped, values->size() * sizeof(int32_t));
  s.unmap_memory(s.device, memory);

  cleanup();
  return true;
}

bool VulkanCompute::Satd(const std::vector<int32_t> &coeff, int32_t *result) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (result == nullptr) {
    s.last_error = "result is null";
    return false;
  }
  if (coeff.empty()) {
    s.last_error = "coeff must not be empty";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/satd.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer in_buffer = VK_NULL_HANDLE;
  VkBuffer out_buffer = VK_NULL_HANDLE;
  VkDeviceMemory in_memory = VK_NULL_HANDLE;
  VkDeviceMemory out_memory = VK_NULL_HANDLE;
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    if (in_buffer != VK_NULL_HANDLE) {
      s.destroy_buffer(s.device, in_buffer, nullptr);
    }
    if (out_buffer != VK_NULL_HANDLE) {
      s.destroy_buffer(s.device, out_buffer, nullptr);
    }
    if (in_memory != VK_NULL_HANDLE) {
      s.free_memory(s.device, in_memory, nullptr);
    }
    if (out_memory != VK_NULL_HANDLE) {
      s.free_memory(s.device, out_memory, nullptr);
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }

  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize coeff_bytes =
      static_cast<VkDeviceSize>(coeff.size()) * sizeof(int32_t);
  const VkDeviceSize out_bytes = static_cast<VkDeviceSize>(sizeof(int32_t));

  VkBufferCreateInfo buffer_info;
  std::memset(&buffer_info, 0, sizeof(buffer_info));
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = coeff_bytes;
  buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  vr = s.create_buffer(s.device, &buffer_info, nullptr, &in_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateBuffer (coeff)", vr);
  }
  buffer_info.size = out_bytes;
  vr = s.create_buffer(s.device, &buffer_info, nullptr, &out_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateBuffer (result)", vr);
  }

  VkMemoryRequirements in_req;
  VkMemoryRequirements out_req;
  s.get_buffer_memory_requirements(s.device, in_buffer, &in_req);
  s.get_buffer_memory_requirements(s.device, out_buffer, &out_req);
  const uint32_t in_type = FindHostVisibleCoherentMemoryType(
      s.memory_properties, in_req.memoryTypeBits);
  const uint32_t out_type = FindHostVisibleCoherentMemoryType(
      s.memory_properties, out_req.memoryTypeBits);
  if (in_type == UINT32_MAX || out_type == UINT32_MAX) {
    s.last_error = "no host-visible coherent memory type for SATD buffers";
    cleanup();
    return false;
  }

  VkMemoryAllocateInfo alloc_info;
  std::memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = in_req.size;
  alloc_info.memoryTypeIndex = in_type;
  vr = s.allocate_memory(s.device, &alloc_info, nullptr, &in_memory);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateMemory (coeff)", vr);
  }
  vr = s.bind_buffer_memory(s.device, in_buffer, in_memory, 0);
  if (vr != VK_SUCCESS) {
    return fail("vkBindBufferMemory (coeff)", vr);
  }
  alloc_info.allocationSize = out_req.size;
  alloc_info.memoryTypeIndex = out_type;
  vr = s.allocate_memory(s.device, &alloc_info, nullptr, &out_memory);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateMemory (result)", vr);
  }
  vr = s.bind_buffer_memory(s.device, out_buffer, out_memory, 0);
  if (vr != VK_SUCCESS) {
    return fail("vkBindBufferMemory (result)", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, in_memory, 0, coeff_bytes, 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (coeff)", vr);
  }
  std::memcpy(mapped, coeff.data(), static_cast<size_t>(coeff_bytes));
  s.unmap_memory(s.device, in_memory);

  int32_t zero = 0;
  mapped = nullptr;
  vr = s.map_memory(s.device, out_memory, 0, out_bytes, 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (result init)", vr);
  }
  std::memcpy(mapped, &zero, sizeof(zero));
  s.unmap_memory(s.device, out_memory);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  buffer_infos[0].buffer = in_buffer;
  buffer_infos[0].offset = 0;
  buffer_infos[0].range = VK_WHOLE_SIZE;
  buffer_infos[1].buffer = out_buffer;
  buffer_infos[1].offset = 0;
  buffer_infos[1].range = VK_WHOLE_SIZE;
  VkWriteDescriptorSet writes[2];
  std::memset(writes, 0, sizeof(writes));
  for (uint32_t i = 0; i < 2; ++i) {
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = i;
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  const uint32_t groups =
      static_cast<uint32_t>((coeff.size() + 255) / 256);
  s.cmd_dispatch(command_buffer, groups, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, out_memory, 0, out_bytes, 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (result read)", vr);
  }
  int32_t gpu_result = 0;
  std::memcpy(&gpu_result, mapped, sizeof(gpu_result));
  s.unmap_memory(s.device, out_memory);
  *result = gpu_result;

  cleanup();
  return true;
}

bool VulkanCompute::Sad(const std::vector<uint16_t> &src, int src_stride,
                          const std::vector<uint16_t> &ref, int ref_stride,
                          int width, int height, uint32_t *result) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (result == nullptr) {
    s.last_error = "result is null";
    return false;
  }
  if (width <= 0 || height <= 0) {
    s.last_error = "width and height must be positive";
    return false;
  }
  if (src_stride < width || ref_stride < width) {
    s.last_error = "stride must be >= width";
    return false;
  }
  const size_t need_src =
      static_cast<size_t>(height - 1) * static_cast<size_t>(src_stride) +
      static_cast<size_t>(width);
  const size_t need_ref =
      static_cast<size_t>(height - 1) * static_cast<size_t>(ref_stride) +
      static_cast<size_t>(width);
  if (src.size() < need_src) {
    s.last_error = "src buffer is smaller than height * stride";
    return false;
  }
  if (ref.size() < need_ref) {
    s.last_error = "ref buffer is smaller than height * stride";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/sad.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  // Zero-extend 16-bit samples into 32-bit storage-buffer words.
  std::vector<uint32_t> src32(src.size());
  std::vector<uint32_t> ref32(ref.size());
  for (size_t i = 0; i < src.size(); ++i) src32[i] = src[i];
  for (size_t i = 0; i < ref.size(); ++i) ref32[i] = ref[i];

  struct SadPushConstants {
    int32_t width;
    int32_t height;
    int32_t src_stride;
    int32_t ref_stride;
  };
  static_assert(sizeof(SadPushConstants) == 16,
                "SAD push constants must be 16 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 3; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[3];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 3; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }

  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 3;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(SadPushConstants);

  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[3] = {
      static_cast<VkDeviceSize>(src32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(ref32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(sizeof(uint32_t))};
  for (int i = 0; i < 3; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (SAD)", vr);
    }
  }

  VkMemoryRequirements reqs[3];
  for (int i = 0; i < 3; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 3; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for SAD buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (SAD)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (SAD)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (src)", vr);
  }
  std::memcpy(mapped, src32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (ref)", vr);
  }
  std::memcpy(mapped, ref32.data(), static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  uint32_t zero = 0;
  mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (result init)", vr);
  }
  std::memcpy(mapped, &zero, sizeof(zero));
  s.unmap_memory(s.device, memories[2]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 3;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[3];
  VkWriteDescriptorSet writes[3];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 3; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 3, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  SadPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.src_stride = src_stride;
  pc.ref_stride = ref_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  const uint32_t total = static_cast<uint32_t>(width) *
                          static_cast<uint32_t>(height);
  const uint32_t groups = (total + 63u) / 64u;
  s.cmd_dispatch(command_buffer, groups, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (result read)", vr);
  }
  uint32_t gpu_result = 0;
  std::memcpy(&gpu_result, mapped, sizeof(gpu_result));
  s.unmap_memory(s.device, memories[2]);
  *result = gpu_result;

  cleanup();
  return true;
}

bool VulkanCompute::Fdct4x4(const std::vector<int16_t> &input, int stride,
                              std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 4) {
    s.last_error = "stride must be >= 4";
    return false;
  }
  const size_t need =
      static_cast<size_t>(3) * static_cast<size_t>(stride) + 4u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 3 * stride + 4";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fdct4x4.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  // Sign-extend the 16-bit residual samples into 32-bit storage-buffer words.
  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(16) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FDCT4x4)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FDCT4x4 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FDCT4x4)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FDCT4x4)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT4x4 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t stride_arg = stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(stride_arg),
                        &stride_arg);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT4x4 output)", vr);
  }
  output->resize(16);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdDcPredictor(const std::vector<uint16_t> &above,
                                       const std::vector<uint16_t> &left,
                                       int width, int height, int bit_depth,
                                       int dst_stride,
                                       std::vector<uint16_t> *dst) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dst == nullptr) {
    s.last_error = "dst is null";
    return false;
  }
  if (width <= 0 || height <= 0 || dst_stride < width) {
    s.last_error = "invalid width, height or dst_stride";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (above.size() < static_cast<size_t>(width)) {
    s.last_error = "above has fewer than width samples";
    return false;
  }
  if (left.size() < static_cast<size_t>(height)) {
    s.last_error = "left has fewer than height samples";
    return false;
  }
  const size_t dst_count =
      static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dst->size() < dst_count) {
    dst->resize(dst_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/dc_pred.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  // Zero-extend 16-bit samples into 32-bit storage-buffer words.
  std::vector<uint32_t> above32(above.begin(), above.end());
  std::vector<uint32_t> left32(left.begin(), left.end());
  std::vector<uint32_t> dst32(dst->begin(), dst->begin() + dst_count);

  struct DcPushConstants {
    int32_t width;
    int32_t height;
    int32_t bit_depth;
    int32_t dst_stride;
  };
  static_assert(sizeof(DcPushConstants) == 16,
                "DC predictor push constants must be 16 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 3; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[3];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 3; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 3;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(DcPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[3] = {
      static_cast<VkDeviceSize>(above32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(left32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(dst32.size()) * sizeof(uint32_t)};
  for (int i = 0; i < 3; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (DC)", vr);
    }
  }

  VkMemoryRequirements reqs[3];
  for (int i = 0; i < 3; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 3; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for DC buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (DC)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (DC)", vr);
    }
  }

  const uint32_t *uploads[3] = {above32.data(), left32.data(), dst32.data()};
  for (int i = 0; i < 3; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (DC upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 3;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[3];
  VkWriteDescriptorSet writes[3];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 3; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 3, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  DcPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.bit_depth = bit_depth;
  pc.dst_stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (DC result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dst_count; ++i) {
    (*dst)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[2]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdQuantizeB(
    const std::vector<int32_t> &coeff, const std::vector<int32_t> &scan,
    int n_coeffs, const std::array<int32_t, 2> &zbin,
    const std::array<int32_t, 2> &rnd, const std::array<int32_t, 2> &quant,
    const std::array<int32_t, 2> &quant_shift,
    const std::array<int32_t, 2> &dequant, int log_scale,
    std::vector<int32_t> *qcoeff, std::vector<int32_t> *dqcoeff,
    uint16_t *eob, bool adaptive) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (qcoeff == nullptr || dqcoeff == nullptr || eob == nullptr) {
    s.last_error = "qcoeff, dqcoeff and eob must be non-null";
    return false;
  }
  if (n_coeffs <= 0 || n_coeffs > 4096) {
    s.last_error = "n_coeffs must be in [1, 4096]";
    return false;
  }
  if (log_scale < 0 || log_scale > 2) {
    s.last_error = "log_scale must be in [0, 2]";
    return false;
  }
  if (coeff.size() < static_cast<size_t>(n_coeffs)) {
    s.last_error = "coeff has fewer than n_coeffs entries";
    return false;
  }
  if (scan.size() < static_cast<size_t>(n_coeffs)) {
    s.last_error = "scan has fewer than n_coeffs entries";
    return false;
  }
  {
    std::vector<uint8_t> seen(static_cast<size_t>(n_coeffs), 0);
    for (int i = 0; i < n_coeffs; ++i) {
      const int32_t rc = scan[static_cast<size_t>(i)];
      if (rc < 0 || rc >= n_coeffs || seen[static_cast<size_t>(rc)] != 0) {
        s.last_error = "scan must be a permutation of [0, n_coeffs)";
        return false;
      }
      seen[static_cast<size_t>(rc)] = 1;
    }
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/quantize.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  struct QuantPushConstants {
    int32_t n_coeffs;
    int32_t log_scale;
    int32_t zbin0;
    int32_t zbin1;
    int32_t rnd0;
    int32_t rnd1;
    int32_t quant0;
    int32_t quant1;
    int32_t qshift0;
    int32_t qshift1;
    int32_t dequant0;
    int32_t dequant1;
    int32_t adaptive;
  };
  static_assert(sizeof(QuantPushConstants) == 52,
                "quantize push constants must be 52 bytes");

  const int32_t n = n_coeffs;
  std::vector<int32_t> coeff_in(coeff.begin(), coeff.begin() + n);
  std::vector<int32_t> scan_in(scan.begin(), scan.begin() + n);
  std::vector<int32_t> q_out(static_cast<size_t>(n), 0);
  std::vector<int32_t> dq_out(static_cast<size_t>(n), 0);
  int32_t eob_out = 0;

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[5] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE,
                           VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[5] = {VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 5; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 5; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[5];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 5; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 5;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(QuantPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const uint32_t* uploads[5] = {
      reinterpret_cast<const uint32_t *>(coeff_in.data()),
      reinterpret_cast<const uint32_t *>(scan_in.data()),
      reinterpret_cast<const uint32_t *>(q_out.data()),
      reinterpret_cast<const uint32_t *>(dq_out.data()),
      reinterpret_cast<const uint32_t *>(&eob_out)};
  const VkDeviceSize sizes[5] = {
      static_cast<VkDeviceSize>(coeff_in.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(scan_in.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(q_out.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dq_out.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(sizeof(int32_t))};
  for (int i = 0; i < 5; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (quantize)", vr);
    }
  }

  VkMemoryRequirements reqs[5];
  for (int i = 0; i < 5; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 5; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for quantize buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (quantize)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (quantize)", vr);
    }
  }

  for (int i = 0; i < 5; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (quantize upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 5;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[5];
  VkWriteDescriptorSet writes[5];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 5; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 5, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  QuantPushConstants pc;
  pc.n_coeffs = n_coeffs;
  pc.log_scale = log_scale;
  pc.zbin0 = zbin[0];
  pc.zbin1 = zbin[1];
  pc.rnd0 = rnd[0];
  pc.rnd1 = rnd[1];
  pc.quant0 = quant[0];
  pc.quant1 = quant[1];
  pc.qshift0 = quant_shift[0];
  pc.qshift1 = quant_shift[1];
  pc.dequant0 = dequant[0];
  pc.dequant1 = dequant[1];
  pc.adaptive = adaptive ? 1 : 0;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  const VkDeviceSize q_bytes =
      static_cast<VkDeviceSize>(n) * sizeof(int32_t);
  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, q_bytes, 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (quantize qcoeff)", vr);
  }
  std::memcpy(q_out.data(), mapped, static_cast<size_t>(q_bytes));
  s.unmap_memory(s.device, memories[2]);

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[3], 0, q_bytes, 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (quantize dqcoeff)", vr);
  }
  std::memcpy(dq_out.data(), mapped, static_cast<size_t>(q_bytes));
  s.unmap_memory(s.device, memories[3]);

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[4], 0, sizeof(int32_t), 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (quantize eob)", vr);
  }
  int32_t gpu_eob = 0;
  std::memcpy(&gpu_eob, mapped, sizeof(gpu_eob));
  s.unmap_memory(s.device, memories[4]);

  *qcoeff = q_out;
  *dqcoeff = dq_out;
  *eob = static_cast<uint16_t>(gpu_eob);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIwht4x4(const std::vector<int32_t> &input, int eob,
                                    int bit_depth, int dst_stride,
                                    std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 16) {
    s.last_error = "input has fewer than 16 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 4) {
    s.last_error = "dst_stride must be >= 4";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(4) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/iwht4x4.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 16);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IwhtPushConstants {
    int32_t use16;
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IwhtPushConstants) == 12,
                "IWHT4x4 push constants must be 12 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IwhtPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(16) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IWHT4x4)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IWHT4x4 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IWHT4x4)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IWHT4x4)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IWHT4x4 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IwhtPushConstants pc;
  pc.use16 = eob > 1 ? 1 : 0;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IWHT4x4 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIntraPredictor(
    IntraPredictorMode mode, const std::vector<uint16_t> &above_ext,
    const std::vector<uint16_t> &left_ext, int width, int height,
    int dst_stride, std::vector<uint16_t> *dst, int bit_depth) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dst == nullptr) {
    s.last_error = "dst is null";
    return false;
  }
  const int32_t mode_value = static_cast<int32_t>(mode);
  if (mode_value < 0 || mode_value > 9) {
    s.last_error = "invalid intra predictor mode";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (width <= 0 || height <= 0 || dst_stride < width) {
    s.last_error = "invalid width, height or dst_stride";
    return false;
  }
  if (above_ext.size() < static_cast<size_t>(width) + 2) {
    s.last_error = "above_ext must hold at least width + 2 samples";
    return false;
  }
  if (left_ext.size() < static_cast<size_t>(height) + 2) {
    s.last_error = "left_ext must hold at least height + 2 samples";
    return false;
  }
  const size_t dst_count =
      static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dst->size() < dst_count) {
    dst->resize(dst_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/intra_modes.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<uint32_t> above32(above_ext.begin(), above_ext.end());
  std::vector<uint32_t> left32(left_ext.begin(), left_ext.end());
  std::vector<uint32_t> dst32(dst->begin(), dst->begin() + dst_count);

  struct IntraPushConstants {
    int32_t width;
    int32_t height;
    int32_t mode;
    int32_t dst_stride;
    int32_t bit_depth;
  };
  static_assert(sizeof(IntraPushConstants) == 20,
                "intra predictor push constants must be 20 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 3; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[3];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 3; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 3;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IntraPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[3] = {
      static_cast<VkDeviceSize>(above32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(left32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(dst32.size()) * sizeof(uint32_t)};
  for (int i = 0; i < 3; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (intra modes)", vr);
    }
  }

  VkMemoryRequirements reqs[3];
  for (int i = 0; i < 3; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 3; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for intra buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (intra modes)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (intra modes)", vr);
    }
  }

  const uint32_t *uploads[3] = {above32.data(), left32.data(), dst32.data()};
  for (int i = 0; i < 3; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (intra modes upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 3;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[3];
  VkWriteDescriptorSet writes[3];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 3; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 3, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IntraPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.mode = mode_value;
  pc.dst_stride = dst_stride;
  pc.bit_depth = bit_depth;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (intra modes result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dst_count; ++i) {
    (*dst)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[2]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdDirectionalPredictor(
    int zone, bool use_idif, const std::vector<uint16_t> &above_ext,
    const std::vector<uint16_t> &left_ext, int width, int height,
    int dst_stride, int dx, int dy, int bit_depth, std::vector<uint16_t> *dst,
    int edge_filter_above, int edge_filter_left, bool filter_corner) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dst == nullptr) {
    s.last_error = "dst is null";
    return false;
  }
  if (zone != 0 && zone != 1 && zone != 2 && zone != 3 && zone != 4) {
    s.last_error = "zone must be 0..4";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (width <= 0 || height <= 0 || dst_stride < width) {
    s.last_error = "invalid width, height or dst_stride";
    return false;
  }
  if (dx <= 0 || dy <= 0) {
    s.last_error = "dx and dy must be positive";
    return false;
  }
  if (zone == 1 && dy != 1) {
    s.last_error = "zone 1 requires dy == 1";
    return false;
  }
  if (zone == 3 && dx != 1) {
    s.last_error = "zone 3 requires dx == 1";
    return false;
  }
  if (edge_filter_above < 0 || edge_filter_above > 3 ||
      edge_filter_left < 0 || edge_filter_left > 3) {
    s.last_error = "edge filter strengths must be in 0..3";
    return false;
  }
  const size_t edge_needed =
      static_cast<size_t>(width) + static_cast<size_t>(height) + 3;
  if (above_ext.size() < edge_needed) {
    s.last_error = "above_ext must hold at least width + height + 3 samples";
    return false;
  }
  if (left_ext.size() < edge_needed) {
    s.last_error = "left_ext must hold at least width + height + 3 samples";
    return false;
  }
  const size_t dst_count =
      static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dst->size() < dst_count) {
    dst->resize(dst_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/dr_prediction.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<uint32_t> above32(above_ext.begin(), above_ext.end());
  std::vector<uint32_t> left32(left_ext.begin(), left_ext.end());
  std::vector<uint32_t> dst32(dst->begin(), dst->begin() + dst_count);

  struct DrPushConstants {
    int32_t width;
    int32_t height;
    int32_t zone;
    int32_t use_idif;
    int32_t dx;
    int32_t dy;
    int32_t dst_stride;
    int32_t bit_depth;
    int32_t filter_above;
    int32_t filter_left;
    int32_t filter_corner;
  };
  static_assert(sizeof(DrPushConstants) == 44,
                "directional predictor push constants must be 44 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE,
                                  VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 3; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[3];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 3; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 3;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(DrPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[3] = {
      static_cast<VkDeviceSize>(above32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(left32.size()) * sizeof(uint32_t),
      static_cast<VkDeviceSize>(dst32.size()) * sizeof(uint32_t)};
  for (int i = 0; i < 3; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (intra modes)", vr);
    }
  }

  VkMemoryRequirements reqs[3];
  for (int i = 0; i < 3; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 3; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for intra buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (intra modes)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (intra modes)", vr);
    }
  }

  const uint32_t *uploads[3] = {above32.data(), left32.data(), dst32.data()};
  for (int i = 0; i < 3; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (intra modes upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 3;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[3];
  VkWriteDescriptorSet writes[3];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 3; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 3, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  DrPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.zone = zone;
  pc.use_idif = use_idif ? 1 : 0;
  pc.dx = dx;
  pc.dy = dy;
  pc.dst_stride = dst_stride;
  pc.bit_depth = bit_depth;
  pc.filter_above = edge_filter_above;
  pc.filter_left = edge_filter_left;
  pc.filter_corner = filter_corner ? 1 : 0;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (directional prediction result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dst_count; ++i) {
    (*dst)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[2]);

  cleanup();
  return true;
}


namespace {

// AVM av2/common/av2_common_int.h:5482 dr_intra_derivative[90].
const int kDrIntraDerivative[90] = {
  0, 4096, 2048, 1365, 1024, 819, 682, 585, 512, 455, 409, 409, 409, 372, 341, 292, 273, 256, 227, 215, 204, 186, 178, 170, 157, 151, 146, 136, 132, 128, 117, 110, 107, 99, 97, 97, 93, 87, 83, 81, 77, 74, 73, 69, 66, 64, 62, 59, 56, 55, 53, 50, 49, 47, 44, 42, 42, 41, 38, 37, 35, 32, 31, 30, 28, 27, 26, 24, 23, 22, 20, 19, 18, 16, 15, 14, 12, 11, 10, 10, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1
};

// AVM av2/common/reconintra.c:958 intra_edge_filter_strength.
int IntraEdgeFilterStrengthImpl(int bs0, int bs1, int delta, int type) {
  const int d = delta < 0 ? -delta : delta;
  int strength = 0;
  const int blk_wh = bs0 + bs1;
  if (type == 0) {
    if (blk_wh <= 8) {
      if (d >= 56) strength = 1;
    } else if (blk_wh <= 12) {
      if (d >= 40) strength = 1;
    } else if (blk_wh <= 16) {
      if (d >= 40) strength = 1;
    } else if (blk_wh <= 24) {
      if (d >= 8) strength = 1;
      if (d >= 16) strength = 2;
      if (d >= 32) strength = 3;
    } else if (blk_wh <= 32) {
      if (d >= 1) strength = 1;
      if (d >= 4) strength = 2;
      if (d >= 32) strength = 3;
    } else {
      if (d >= 1) strength = 3;
    }
  } else {
    if (blk_wh <= 8) {
      if (d >= 40) strength = 1;
      if (d >= 64) strength = 2;
    } else if (blk_wh <= 16) {
      if (d >= 20) strength = 1;
      if (d >= 48) strength = 2;
    } else if (blk_wh <= 24) {
      if (d >= 4) strength = 3;
    } else {
      if (d >= 1) strength = 3;
    }
  }
  return strength;
}

}  // namespace

bool VulkanCompute::HighbdDrIntraPredictor(
    int angle, bool use_idif, bool disable_edge_filter, int filter_type,
    const std::vector<uint16_t> &above_ext,
    const std::vector<uint16_t> &left_ext, int width, int height,
    int dst_stride, int bit_depth, std::vector<uint16_t> *dst) {
  if (filter_type != 0 && filter_type != 1) {
    if (impl_ != nullptr) {
      impl_->last_error = "filter_type must be 0 or 1";
    }
    return false;
  }
  int zone = 0;
  int dx = 1;
  int dy = 1;
  if (angle == 90) {
    zone = 0;
  } else if (angle == 180) {
    zone = 4;
  } else if (angle > 0 && angle < 90) {
    zone = 1;
    dx = kDrIntraDerivative[angle];
    dy = 1;
  } else if (angle > 90 && angle < 180) {
    zone = 2;
    dx = kDrIntraDerivative[180 - angle];
    dy = kDrIntraDerivative[angle - 90];
  } else if (angle > 180 && angle < 270) {
    zone = 3;
    dx = 1;
    dy = kDrIntraDerivative[270 - angle];
  } else {
    if (impl_ != nullptr) {
      impl_->last_error = "angle must be in 1..269";
    }
    return false;
  }

  int strength_above = 0;
  int strength_left = 0;
  bool corner = false;
  if (!disable_edge_filter && angle != 90 && angle != 180) {
    if (zone == 2 && width + height >= 24) {
      corner = true;
    }
    if (zone == 1 || zone == 2) {
      strength_above = IntraEdgeFilterStrengthImpl(
          width, height, angle - 90, filter_type);
    }
    if (zone == 2 || zone == 3) {
      strength_left = IntraEdgeFilterStrengthImpl(
          height, width, angle - 180, filter_type);
    }
  }

  return HighbdDirectionalPredictor(
      zone, use_idif, above_ext, left_ext, width, height, dst_stride, dx, dy,
      bit_depth, dst, strength_above, strength_left, corner);
}

bool VulkanCompute::HighbdIdct4x4Add(const std::vector<int32_t> &input,
                                       int bit_depth, int dst_stride,
                                       std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 16) {
    s.last_error = "input has fewer than 16 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 4) {
    s.last_error = "dst_stride must be >= 4";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(4) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idct4x4.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 16);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IdctPushConstants {
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IdctPushConstants) == 8,
                "IDCT4x4 push constants must be 8 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdctPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(16) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDCT4x4)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDCT4x4 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDCT4x4)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDCT4x4)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDCT4x4 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdctPushConstants pc;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDCT4x4 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdFdct8x8(const std::vector<int16_t> &input, int stride,
                                    std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 8) {
    s.last_error = "stride must be >= 8";
    return false;
  }
  const size_t need =
      static_cast<size_t>(7) * static_cast<size_t>(stride) + 8u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 7 * stride + 8";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fdct8x8.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(64) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FDCT8x8)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FDCT8x8 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FDCT8x8)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FDCT8x8)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT8x8 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t stride_arg = stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(stride_arg),
                        &stride_arg);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT8x8 output)", vr);
  }
  output->resize(64);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIdct8x8Add(const std::vector<int32_t> &input,
                                       int bit_depth, int dst_stride,
                                       std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 64) {
    s.last_error = "input has fewer than 64 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 8) {
    s.last_error = "dst_stride must be >= 8";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(8) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idct8x8.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 64);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IdctPushConstants {
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IdctPushConstants) == 8,
                "IDCT8x8 push constants must be 8 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdctPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(64) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDCT8x8)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDCT8x8 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDCT8x8)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDCT8x8)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDCT8x8 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdctPushConstants pc;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDCT8x8 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdFwht4x4(const std::vector<int16_t> &input, int stride,
                                    std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 4) {
    s.last_error = "stride must be >= 4";
    return false;
  }
  const size_t need =
      static_cast<size_t>(3) * static_cast<size_t>(stride) + 4u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 3 * stride + 4";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fwht4x4.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(16) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FWHT4x4)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FWHT4x4 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FWHT4x4)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FWHT4x4)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FWHT4x4 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t stride_arg = stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(stride_arg),
                        &stride_arg);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FWHT4x4 output)", vr);
  }
  output->resize(16);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdFdct16x16(const std::vector<int16_t> &input,
                                     int stride,
                                     std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 16) {
    s.last_error = "stride must be >= 16";
    return false;
  }
  const size_t need =
      static_cast<size_t>(15) * static_cast<size_t>(stride) + 16u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 15 * stride + 16";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fdct16x16.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(256) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FDCT16x16)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FDCT16x16 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FDCT16x16)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FDCT16x16)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT16x16 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t stride_arg = stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(stride_arg),
                        &stride_arg);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT16x16 output)", vr);
  }
  output->resize(256);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdFdct32x32(const std::vector<int16_t> &input,
                                      int stride,
                                      std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 32) {
    s.last_error = "stride must be >= 32";
    return false;
  }
  const size_t need =
      static_cast<size_t>(31) * static_cast<size_t>(stride) + 32u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 31 * stride + 32";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fdct32x32.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(1024) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FDCT32x32)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FDCT32x32 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FDCT32x32)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FDCT32x32)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT32x32 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t stride_arg = stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(stride_arg),
                        &stride_arg);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT32x32 output)", vr);
  }
  output->resize(1024);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdFdct64x64(const std::vector<int16_t> &input,
                                      int stride,
                                      std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (stride < 64) {
    s.last_error = "stride must be >= 64";
    return false;
  }
  const size_t need =
      static_cast<size_t>(63) * static_cast<size_t>(stride) + 64u;
  if (input.size() < need) {
    s.last_error = "input is smaller than 63 * stride + 64";
    return false;
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/fdct64x64.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[3] = {VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 3; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 3; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[3];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 3; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 3;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(int32_t) * 2;
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[3] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(2048) * sizeof(int32_t),
      static_cast<VkDeviceSize>(1024) * sizeof(int32_t)};
  for (int i = 0; i < 3; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (FDCT64x64)", vr);
    }
  }

  VkMemoryRequirements reqs[3];
  for (int i = 0; i < 3; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 3; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for FDCT64x64 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (FDCT64x64)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (FDCT64x64)", vr);
    }
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[0], 0, sizes[0], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT64x64 input)", vr);
  }
  std::memcpy(mapped, input32.data(), static_cast<size_t>(sizes[0]));
  s.unmap_memory(s.device, memories[0]);

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 3;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[3];
  VkWriteDescriptorSet writes[3];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 3; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 3, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  int32_t push_args[2] = {stride, 0};
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push_args),
                        push_args);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  VkMemoryBarrier barrier;
  std::memset(&barrier, 0, sizeof(barrier));
  barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
  barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
  barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  s.cmd_pipeline_barrier(command_buffer, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1,
                          &barrier, 0, nullptr, 0, nullptr);

  push_args[1] = 1;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push_args),
                        push_args);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  mapped = nullptr;
  vr = s.map_memory(s.device, memories[2], 0, sizes[2], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (FDCT64x64 output)", vr);
  }
  output->resize(1024);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[2]));
  s.unmap_memory(s.device, memories[2]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIdct16x16Add(const std::vector<int32_t> &input,
                                         int bit_depth, int dst_stride,
                                         std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 256) {
    s.last_error = "input has fewer than 256 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 16) {
    s.last_error = "dst_stride must be >= 16";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(16) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idct16x16.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 256);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IdctPushConstants {
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IdctPushConstants) == 8,
                "IDCT16x16 push constants must be 8 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdctPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(256) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDCT16x16)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDCT16x16 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDCT16x16)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDCT16x16)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDCT16x16 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdctPushConstants pc;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDCT16x16 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIdct32x32Add(const std::vector<int32_t> &input,
                                         int bit_depth, int dst_stride,
                                         std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 1024) {
    s.last_error = "input has fewer than 1024 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 32) {
    s.last_error = "dst_stride must be >= 32";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(32) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idct32x32.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 1024);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IdctPushConstants {
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IdctPushConstants) == 8,
                "IDCT32x32 push constants must be 8 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdctPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(1024) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDCT32x32)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDCT32x32 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDCT32x32)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDCT32x32)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDCT32x32 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdctPushConstants pc;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDCT32x32 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIdct64x64Add(const std::vector<int32_t> &input,
                                         int bit_depth, int dst_stride,
                                         std::vector<uint16_t> *dest) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    s.last_error = "dest is null";
    return false;
  }
  if (input.size() < 1024) {
    s.last_error = "input has fewer than 1024 coefficients";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < 64) {
    s.last_error = "dst_stride must be >= 64";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(64) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idct64x64.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.begin() + 1024);
  std::vector<int32_t> dest32(dest->begin(), dest->begin() + dest_count);

  struct IdctPushConstants {
    int32_t bit_depth;
    int32_t stride;
  };
  static_assert(sizeof(IdctPushConstants) == 8,
                "IDCT64x64 push constants must be 8 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType =
      VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdctPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType =
      VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(1024) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dest_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDCT64x64)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDCT64x64 buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDCT64x64)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDCT64x64)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), dest32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDCT64x64 upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info,
                                   &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                       pipeline);
  s.cmd_bind_descriptor_sets(command_buffer,
                               VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdctPushConstants pc;
  pc.bit_depth = bit_depth;
  pc.stride = dst_stride;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDCT64x64 result)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::DispatchIdtx(const std::vector<int32_t> &input,
                                    int in_stride, int size, int bit_depth,
                                    bool inverse, int out_stride,
                                    std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (size != 4 && size != 8 && size != 16 && size != 32) {
    s.last_error = "size must be 4, 8, 16 or 32";
    return false;
  }
  if (in_stride < size) {
    s.last_error = "in_stride must be >= size";
    return false;
  }
  if (out_stride < size) {
    s.last_error = "out_stride must be >= size";
    return false;
  }
  if (!inverse) {
    const size_t need =
        static_cast<size_t>(size - 1) * static_cast<size_t>(in_stride) +
        static_cast<size_t>(size);
    if (input.size() < need) {
      s.last_error = "input is smaller than the strided block";
      return false;
    }
  } else {
    if (input.size() < static_cast<size_t>(size) * static_cast<size_t>(size)) {
      s.last_error = "input has fewer than size * size coefficients";
      return false;
    }
    if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
      s.last_error = "bit_depth must be 8, 10 or 12";
      return false;
    }
  }

  const size_t out_count =
      static_cast<size_t>(size) * static_cast<size_t>(out_stride);
  if (output->size() < out_count) {
    output->resize(out_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idtx.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.end());
  std::vector<int32_t> output32(output->begin(), output->begin() + out_count);

  struct IdtxPushConstants {
    int32_t size;
    int32_t in_stride;
    int32_t out_stride;
    int32_t bit_depth;
    int32_t inverse;
  };
  static_assert(sizeof(IdtxPushConstants) == 20,
                "IDTX push constants must be 20 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdtxPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(out_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDTX)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDTX buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDTX)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDTX)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), output32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDTX upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info, &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  s.cmd_bind_descriptor_sets(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdtxPushConstants pc;
  pc.size = size;
  pc.in_stride = in_stride;
  pc.out_stride = out_stride;
  pc.bit_depth = bit_depth;
  pc.inverse = inverse ? 1 : 0;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDTX output)", vr);
  }
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}

bool VulkanCompute::HighbdIdtxForward(const std::vector<int16_t> &input,
                                       int stride, int size,
                                       std::vector<int32_t> *output) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    impl_->last_error = "output is null";
    return false;
  }
  if (size != 4 && size != 8 && size != 16 && size != 32) {
    impl_->last_error = "size must be 4, 8, 16 or 32";
    return false;
  }
  if (stride < size) {
    impl_->last_error = "stride must be >= size";
    return false;
  }
  const size_t need =
      static_cast<size_t>(size - 1) * static_cast<size_t>(stride) +
      static_cast<size_t>(size);
  if (input.size() < need) {
    impl_->last_error = "input is smaller than (size - 1) * stride + size";
    return false;
  }
  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }
  std::vector<int32_t> out32;
  if (!DispatchIdtx(input32, stride, size, 8, false, size, &out32)) {
    return false;
  }
  output->assign(out32.begin(),
                  out32.begin() + static_cast<std::ptrdiff_t>(size * size));
  return true;
}

bool VulkanCompute::HighbdIdtxInverseAdd(const std::vector<int32_t> &input,
                                          int size, int bit_depth,
                                          int dst_stride,
                                          std::vector<uint16_t> *dest) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    impl_->last_error = "dest is null";
    return false;
  }
  if (size != 4 && size != 8 && size != 16 && size != 32) {
    impl_->last_error = "size must be 4, 8, 16 or 32";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    impl_->last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < size) {
    impl_->last_error = "dst_stride must be >= size";
    return false;
  }
  if (input.size() < static_cast<size_t>(size) * static_cast<size_t>(size)) {
    impl_->last_error = "input has fewer than size * size coefficients";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(size) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }
  std::vector<int32_t> input32(input.begin(),
                                input.begin() + static_cast<std::ptrdiff_t>(size * size));
  std::vector<int32_t> out32(dest_count);
  for (size_t i = 0; i < dest_count; ++i) {
    out32[i] = static_cast<int32_t>((*dest)[i]);
  }
  if (!DispatchIdtx(input32, size, size, bit_depth, true, dst_stride,
                     &out32)) {
    return false;
  }
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(out32[i]);
  }
  return true;
}

bool VulkanCompute::DispatchCfl(
    const std::vector<int32_t> &input, int in_stride, int width, int height,
    int alpha_q3, int bit_depth, bool is_luma, int filter_type, int out_stride,
    std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  if (width <= 0 || height <= 0) {
    s.last_error = "width and height must be positive";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    s.last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (out_stride < width) {
    s.last_error = "out_stride must be >= width";
    return false;
  }
  if (is_luma) {
    auto valid_dim = [](int v) {
      return v == 4 || v == 8 || v == 16 || v == 32 || v == 64;
    };
    if (!valid_dim(width) || !valid_dim(height)) {
      s.last_error = "chroma width and height must be 4, 8, 16, 32 or 64";
      return false;
    }
    if (filter_type < 0 || filter_type > 2) {
      s.last_error = "filter_type must be 0, 1 or 2";
      return false;
    }
    if (in_stride < 2 * width) {
      s.last_error = "luma_stride must be >= 2 * chroma_width";
      return false;
    }
    const size_t luma_needed =
        static_cast<size_t>(2 * height - 1) * static_cast<size_t>(in_stride) +
        static_cast<size_t>(2 * width);
    if (input.size() < luma_needed) {
      s.last_error = "luma is smaller than the strided block";
      return false;
    }
  } else {
    if (filter_type != 0) {
      s.last_error = "filter_type must be 0 for AC input";
      return false;
    }
    if (in_stride < width) {
      s.last_error = "in_stride must be >= width";
      return false;
    }
    const size_t in_needed =
        static_cast<size_t>(height - 1) * static_cast<size_t>(in_stride) +
        static_cast<size_t>(width);
    if (input.size() < in_needed) {
      s.last_error = "input is smaller than the strided block";
      return false;
    }
  }
  const size_t dst_count =
      static_cast<size_t>(height) * static_cast<size_t>(out_stride);
  if (output->size() < dst_count) {
    output->resize(dst_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/cfl_predict.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.end());
  std::vector<int32_t> output32(output->begin(), output->begin() + dst_count);

  struct CflPushConstants {
    int32_t width;
    int32_t height;
    int32_t ac_stride;
    int32_t dst_stride;
    int32_t alpha_q3;
    int32_t bit_depth;
    int32_t is_luma;
    int32_t filter_type;
  };
  static_assert(sizeof(CflPushConstants) == 32,
                "CFL prediction push constants must be 32 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(CflPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(dst_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (CFL)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for CFL buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (CFL)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (CFL)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), output32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (CFL upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info, &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  s.cmd_bind_descriptor_sets(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  CflPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.ac_stride = in_stride;
  pc.dst_stride = out_stride;
  pc.alpha_q3 = alpha_q3;
  pc.bit_depth = bit_depth;
  pc.is_luma = is_luma ? 1 : 0;
  pc.filter_type = filter_type;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (CFL output)", vr);
  }
  const uint32_t *result = static_cast<const uint32_t *>(mapped);
  for (size_t i = 0; i < dst_count; ++i) {
    (*output)[i] = static_cast<int32_t>(result[i]);
  }
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}


bool VulkanCompute::HighbdCflPredict(
    const std::vector<int16_t> &ac_q3, int ac_stride, int width, int height,
    int alpha_q3, int bit_depth, int dst_stride, std::vector<uint16_t> *dst) {
  if (dst == nullptr) {
    if (impl_ != nullptr) impl_->last_error = "dst is null";
    return false;
  }
  std::vector<int32_t> input32(ac_q3.begin(), ac_q3.end());
  std::vector<int32_t> out32(dst->begin(), dst->end());
  if (!DispatchCfl(input32, ac_stride, width, height, alpha_q3, bit_depth,
                    false, 0, dst_stride, &out32)) {
    return false;
  }
  const size_t dst_count =
      static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dst->size() < dst_count) dst->resize(dst_count, 0);
  for (size_t i = 0; i < dst_count; ++i) {
    (*dst)[i] = static_cast<uint16_t>(out32[i]);
  }
  return true;
}

bool VulkanCompute::HighbdCflPredictLuma(
    const std::vector<uint16_t> &luma, int luma_stride, int chroma_width,
    int chroma_height, int filter_type, int alpha_q3, int bit_depth,
    int dst_stride, std::vector<uint16_t> *dst) {
  if (dst == nullptr) {
    if (impl_ != nullptr) impl_->last_error = "dst is null";
    return false;
  }
  std::vector<int32_t> input32(luma.begin(), luma.end());
  std::vector<int32_t> out32(dst->begin(), dst->end());
  if (!DispatchCfl(input32, luma_stride, chroma_width, chroma_height, alpha_q3,
                    bit_depth, true, filter_type, dst_stride, &out32)) {
    return false;
  }
  const size_t dst_count =
      static_cast<size_t>(chroma_height) * static_cast<size_t>(dst_stride);
  if (dst->size() < dst_count) dst->resize(dst_count, 0);
  for (size_t i = 0; i < dst_count; ++i) {
    (*dst)[i] = static_cast<uint16_t>(out32[i]);
  }
  return true;
}

bool VulkanCompute::DispatchIdtxRect(
    const std::vector<int32_t> &input, int in_stride, int width, int height,
    int bit_depth, bool inverse, int out_stride, int scale_w, int scale_h,
    int shift1, int shift2, std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  auto valid_dim = [](int v) {
    return v == 4 || v == 8 || v == 16 || v == 32;
  };
  if (!valid_dim(width) || !valid_dim(height)) {
    s.last_error = "width and height must be 4, 8, 16 or 32";
    return false;
  }
  if (scale_w <= 0 || scale_h <= 0 || shift1 <= 0 || shift2 <= 0) {
    s.last_error = "scales and shifts must be positive";
    return false;
  }
  if (in_stride < width) {
    s.last_error = "in_stride must be >= width";
    return false;
  }
  if (out_stride < width) {
    s.last_error = "out_stride must be >= width";
    return false;
  }
  if (!inverse) {
    const size_t need =
        static_cast<size_t>(height - 1) * static_cast<size_t>(in_stride) +
        static_cast<size_t>(width);
    if (input.size() < need) {
      s.last_error = "input is smaller than the strided block";
      return false;
    }
  } else {
    if (input.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
      s.last_error = "input has fewer than width * height coefficients";
      return false;
    }
    if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
      s.last_error = "bit_depth must be 8, 10 or 12";
      return false;
    }
  }

  const size_t out_count =
      static_cast<size_t>(height) * static_cast<size_t>(out_stride);
  if (output->size() < out_count) {
    output->resize(out_count, 0);
  }

  const std::string shader_path =
      std::string(AV2VK_SHADER_DIR) + "/idtx_rect.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.end());
  std::vector<int32_t> output32(output->begin(), output->begin() + out_count);

  struct IdtxRectPushConstants {
    int32_t width;
    int32_t height;
    int32_t in_stride;
    int32_t out_stride;
    int32_t bit_depth;
    int32_t inverse;
    int32_t scale_w;
    int32_t scale_h;
    int32_t shift1;
    int32_t shift2;
  };
  static_assert(sizeof(IdtxRectPushConstants) == 40,
                "IDTX 2D push constants must be 40 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) {
      s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    }
    if (command_pool != VK_NULL_HANDLE) {
      s.destroy_command_pool(s.device, command_pool, nullptr);
    }
    if (pipeline != VK_NULL_HANDLE) {
      s.destroy_pipeline(s.device, pipeline, nullptr);
    }
    if (pipeline_layout != VK_NULL_HANDLE) {
      s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    }
    if (set_layout != VK_NULL_HANDLE) {
      s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    }
    if (shader_module != VK_NULL_HANDLE) {
      s.destroy_shader_module(s.device, shader_module, nullptr);
    }
    for (int i = 0; i < 2; ++i) {
      if (buffers[i] != VK_NULL_HANDLE) {
        s.destroy_buffer(s.device, buffers[i], nullptr);
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (memories[i] != VK_NULL_HANDLE) {
        s.free_memory(s.device, memories[i], nullptr);
      }
    }
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr,
                                        &shader_module);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateShaderModule", vr);
  }

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr,
                                       &set_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorSetLayout", vr);
  }

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(IdtxRectPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr,
                                 &pipeline_layout);
  if (vr != VK_SUCCESS) {
    return fail("vkCreatePipelineLayout", vr);
  }

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1,
                                   &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateComputePipelines", vr);
  }

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(out_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkCreateBuffer (IDTX)", vr);
    }
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) {
    s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  }
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(
        s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for IDTX buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) {
      return fail("vkAllocateMemory (IDTX)", vr);
    }
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) {
      return fail("vkBindBufferMemory (IDTX)", vr);
    }
  }

  const int32_t *uploads[2] = {input32.data(), output32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) {
      return fail("vkMapMemory (IDTX upload)", vr);
    }
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr,
                                 &descriptor_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateDescriptorPool", vr);
  }

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info, &descriptor_set);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateDescriptorSets", vr);
  }

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr,
                              &command_pool);
  if (vr != VK_SUCCESS) {
    return fail("vkCreateCommandPool", vr);
  }

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info,
                                   &command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkAllocateCommandBuffers", vr);
  }

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) {
    return fail("vkBeginCommandBuffer", vr);
  }

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  s.cmd_bind_descriptor_sets(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE,
                               pipeline_layout, 0, 1, &descriptor_set, 0,
                               nullptr);
  IdtxRectPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.in_stride = in_stride;
  pc.out_stride = out_stride;
  pc.bit_depth = bit_depth;
  pc.inverse = inverse ? 1 : 0;
  pc.scale_w = scale_w;
  pc.scale_h = scale_h;
  pc.shift1 = shift1;
  pc.shift2 = shift2;
  s.cmd_push_constants(command_buffer, pipeline_layout,
                        VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) {
    return fail("vkEndCommandBuffer", vr);
  }

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueSubmit", vr);
  }
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) {
    return fail("vkQueueWaitIdle", vr);
  }

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) {
    return fail("vkMapMemory (IDTX output)", vr);
  }
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);

  cleanup();
  return true;
}


namespace {

// AVM v1.0.0 fwd_tx_shift / inv_tx_shift (av2/common/common_data.h:821,849)
// and IDTX scales (av2/encoder/hybrid_fwd_txfm.c:363-453).
bool GetIdtxRectParams(int width, int height, bool inverse, int *scale_w,
                        int *scale_h, int *shift1, int *shift2) {
  auto scale_for = [](int n) {
    if (n == 4) return 128;
    if (n == 8) return 181;
    if (n == 16) return 256;
    if (n == 32) return 362;
    return 0;
  };
  *scale_w = scale_for(width);
  *scale_h = scale_for(height);
  if (*scale_w == 0 || *scale_h == 0) return false;
  if (!inverse) {
    if (width == 4 && height == 4) { *shift1 = 1; *shift2 = 10; }
    else if (width == 8 && height == 8) { *shift1 = 2; *shift2 = 10; }
    else if (width == 16 && height == 16) { *shift1 = 2; *shift2 = 11; }
    else if (width == 32 && height == 32) { *shift1 = 3; *shift2 = 12; }
    else if (width == 4 && height == 8) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 4) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 16) { *shift1 = 1; *shift2 = 12; }
    else if (width == 16 && height == 8) { *shift1 = 2; *shift2 = 11; }
    else if (width == 16 && height == 32) { *shift1 = 2; *shift2 = 13; }
    else if (width == 32 && height == 16) { *shift1 = 3; *shift2 = 12; }
    else if (width == 4 && height == 16) { *shift1 = 1; *shift2 = 11; }
    else if (width == 16 && height == 4) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 32) { *shift1 = 1; *shift2 = 12; }
    else if (width == 32 && height == 8) { *shift1 = 3; *shift2 = 10; }
    else if (width == 4 && height == 32) { *shift1 = 1; *shift2 = 12; }
    else if (width == 32 && height == 4) { *shift1 = 1; *shift2 = 12; }
    else return false;
  } else {
    if (width == 4 && height == 4) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 8) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 16) { *shift1 = 6; *shift2 = 13; }
    else if (width == 32 && height == 32) { *shift1 = 6; *shift2 = 13; }
    else if (width == 4 && height == 8) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 4) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 16) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 8) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 32) { *shift1 = 6; *shift2 = 12; }
    else if (width == 32 && height == 16) { *shift1 = 6; *shift2 = 12; }
    else if (width == 4 && height == 16) { *shift1 = 6; *shift2 = 12; }
    else if (width == 16 && height == 4) { *shift1 = 6; *shift2 = 12; }
    else if (width == 8 && height == 32) { *shift1 = 6; *shift2 = 13; }
    else if (width == 32 && height == 8) { *shift1 = 6; *shift2 = 13; }
    else if (width == 4 && height == 32) { *shift1 = 7; *shift2 = 11; }
    else if (width == 32 && height == 4) { *shift1 = 7; *shift2 = 11; }
    else return false;
  }
  return true;
}

}  // namespace

bool VulkanCompute::HighbdIdtxForward2D(const std::vector<int16_t> &input,
                                         int stride, int width, int height,
                                         std::vector<int32_t> *output) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    impl_->last_error = "output is null";
    return false;
  }
  int scale_w = 0, scale_h = 0, shift1 = 0, shift2 = 0;
  if (!GetIdtxRectParams(width, height, false, &scale_w, &scale_h, &shift1, &shift2)) {
    impl_->last_error = "unsupported IDTX width/height";
    return false;
  }
  if (stride < width) {
    impl_->last_error = "stride must be >= width";
    return false;
  }
  const size_t need =
      static_cast<size_t>(height - 1) * static_cast<size_t>(stride) +
      static_cast<size_t>(width);
  if (input.size() < need) {
    impl_->last_error = "input is smaller than (height - 1) * stride + width";
    return false;
  }
  std::vector<int32_t> input32(input.size());
  for (size_t i = 0; i < input.size(); ++i) {
    input32[i] = static_cast<int32_t>(input[i]);
  }
  std::vector<int32_t> out32;
  if (!DispatchIdtxRect(input32, stride, width, height, 8, false, width,
                         scale_w, scale_h, shift1, shift2, &out32)) {
    return false;
  }
  output->assign(out32.begin(),
                  out32.begin() + static_cast<std::ptrdiff_t>(width * height));
  return true;
}

bool VulkanCompute::HighbdIdtxInverseAdd2D(const std::vector<int32_t> &input,
                                             int width, int height,
                                             int bit_depth, int dst_stride,
                                             std::vector<uint16_t> *dest) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    impl_->last_error = "dest is null";
    return false;
  }
  int scale_w = 0, scale_h = 0, shift1 = 0, shift2 = 0;
  if (!GetIdtxRectParams(width, height, true, &scale_w, &scale_h, &shift1, &shift2)) {
    impl_->last_error = "unsupported IDTX width/height";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    impl_->last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < width) {
    impl_->last_error = "dst_stride must be >= width";
    return false;
  }
  if (input.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    impl_->last_error = "input has fewer than width * height coefficients";
    return false;
  }
  const size_t dest_count =
      static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) {
    dest->resize(dest_count, 0);
  }
  std::vector<int32_t> input32(input.begin(),
                                input.begin() + static_cast<std::ptrdiff_t>(width * height));
  std::vector<int32_t> out32(dest_count);
  for (size_t i = 0; i < dest_count; ++i) {
    out32[i] = static_cast<int32_t>((*dest)[i]);
  }
  if (!DispatchIdtxRect(input32, width, width, height, bit_depth, true,
                         dst_stride, scale_w, scale_h, shift1, shift2, &out32)) {
    return false;
  }
  for (size_t i = 0; i < dest_count; ++i) {
    (*dest)[i] = static_cast<uint16_t>(out32[i]);
  }
  return true;
}

namespace {

// AVM v1.0.0 fwd_tx_shift/inv_tx_shift (av2/common/common_data.h:821,849)
// for all 16 square/rectangular TX sizes up to TX_32X32.
bool GetDctRectShifts(int width, int height, bool inverse, int *shift1,
                       int *shift2) {
  if (!inverse) {
    if (width == 4 && height == 4) { *shift1 = 1; *shift2 = 10; }
    else if (width == 8 && height == 8) { *shift1 = 2; *shift2 = 10; }
    else if (width == 16 && height == 16) { *shift1 = 2; *shift2 = 11; }
    else if (width == 32 && height == 32) { *shift1 = 3; *shift2 = 12; }
    else if (width == 4 && height == 8) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 4) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 16) { *shift1 = 1; *shift2 = 12; }
    else if (width == 16 && height == 8) { *shift1 = 2; *shift2 = 11; }
    else if (width == 16 && height == 32) { *shift1 = 2; *shift2 = 13; }
    else if (width == 32 && height == 16) { *shift1 = 3; *shift2 = 12; }
    else if (width == 4 && height == 16) { *shift1 = 1; *shift2 = 11; }
    else if (width == 16 && height == 4) { *shift1 = 1; *shift2 = 11; }
    else if (width == 8 && height == 32) { *shift1 = 1; *shift2 = 12; }
    else if (width == 32 && height == 8) { *shift1 = 3; *shift2 = 10; }
    else if (width == 4 && height == 32) { *shift1 = 1; *shift2 = 12; }
    else if (width == 32 && height == 4) { *shift1 = 1; *shift2 = 12; }
    else return false;
  } else {
    if (width == 4 && height == 4) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 8) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 16) { *shift1 = 6; *shift2 = 13; }
    else if (width == 32 && height == 32) { *shift1 = 6; *shift2 = 13; }
    else if (width == 4 && height == 8) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 4) { *shift1 = 7; *shift2 = 10; }
    else if (width == 8 && height == 16) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 8) { *shift1 = 7; *shift2 = 11; }
    else if (width == 16 && height == 32) { *shift1 = 6; *shift2 = 12; }
    else if (width == 32 && height == 16) { *shift1 = 6; *shift2 = 12; }
    else if (width == 4 && height == 16) { *shift1 = 6; *shift2 = 12; }
    else if (width == 16 && height == 4) { *shift1 = 6; *shift2 = 12; }
    else if (width == 8 && height == 32) { *shift1 = 6; *shift2 = 13; }
    else if (width == 32 && height == 8) { *shift1 = 6; *shift2 = 13; }
    else if (width == 4 && height == 32) { *shift1 = 7; *shift2 = 11; }
    else if (width == 32 && height == 4) { *shift1 = 7; *shift2 = 11; }
    else return false;
  }
  return true;
}

}  // namespace

bool VulkanCompute::DispatchDctRect(
    const std::vector<int32_t> &input, int in_stride, int width, int height,
    int bit_depth, bool inverse, int out_stride, std::vector<int32_t> *output) {
  Impl &s = *impl_;
  if (!s.initialized) {
    s.last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    s.last_error = "output is null";
    return false;
  }
  auto valid_dim = [](int v) {
    return v == 4 || v == 8 || v == 16 || v == 32;
  };
  if (!valid_dim(width) || !valid_dim(height)) {
    s.last_error = "width and height must be 4, 8, 16 or 32";
    return false;
  }
  if (in_stride < width) {
    s.last_error = "in_stride must be >= width";
    return false;
  }
  if (out_stride < width) {
    s.last_error = "out_stride must be >= width";
    return false;
  }
  int shift1 = 0, shift2 = 0;
  if (!GetDctRectShifts(width, height, inverse, &shift1, &shift2)) {
    s.last_error = "unsupported DCT width/height";
    return false;
  }
  if (!inverse) {
    const size_t need =
        static_cast<size_t>(height - 1) * static_cast<size_t>(in_stride) +
        static_cast<size_t>(width);
    if (input.size() < need) {
      s.last_error = "input is smaller than the strided block";
      return false;
    }
  } else {
    if (input.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
      s.last_error = "input has fewer than width * height coefficients";
      return false;
    }
    if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
      s.last_error = "bit_depth must be 8, 10 or 12";
      return false;
    }
  }
  const size_t out_count = static_cast<size_t>(height) * static_cast<size_t>(out_stride);
  if (output->size() < out_count) {
    output->resize(out_count, 0);
  }

  const std::string shader_path = std::string(AV2VK_SHADER_DIR) + "/dct_rect.comp.spv";
  std::vector<uint32_t> words;
  if (!ReadSpirvFile(shader_path, &words, &s.last_error)) {
    return false;
  }

  std::vector<int32_t> input32(input.begin(), input.end());
  std::vector<int32_t> output32(output->begin(), output->begin() + out_count);

  struct DctRectPushConstants {
    int32_t width;
    int32_t height;
    int32_t in_stride;
    int32_t out_stride;
    int32_t bit_depth;
    int32_t inverse;
    int32_t shift1;
    int32_t shift2;
  };
  static_assert(sizeof(DctRectPushConstants) == 32,
                "DCT rect push constants must be 32 bytes");

  VkShaderModule shader_module = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
  VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
  VkBuffer buffers[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkDeviceMemory memories[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
  VkCommandPool command_pool = VK_NULL_HANDLE;
  VkCommandBuffer command_buffer = VK_NULL_HANDLE;

  auto cleanup = [&]() {
    if (descriptor_pool != VK_NULL_HANDLE) s.destroy_descriptor_pool(s.device, descriptor_pool, nullptr);
    if (command_pool != VK_NULL_HANDLE) s.destroy_command_pool(s.device, command_pool, nullptr);
    if (pipeline != VK_NULL_HANDLE) s.destroy_pipeline(s.device, pipeline, nullptr);
    if (pipeline_layout != VK_NULL_HANDLE) s.destroy_pipeline_layout(s.device, pipeline_layout, nullptr);
    if (set_layout != VK_NULL_HANDLE) s.destroy_descriptor_set_layout(s.device, set_layout, nullptr);
    if (shader_module != VK_NULL_HANDLE) s.destroy_shader_module(s.device, shader_module, nullptr);
    for (int i = 0; i < 2; ++i) if (buffers[i] != VK_NULL_HANDLE) s.destroy_buffer(s.device, buffers[i], nullptr);
    for (int i = 0; i < 2; ++i) if (memories[i] != VK_NULL_HANDLE) s.free_memory(s.device, memories[i], nullptr);
  };
  auto fail = [&](const char *what, VkResult vr) {
    s.last_error = std::string(what) + " failed, VkResult=" + std::to_string(vr);
    cleanup();
    return false;
  };

  VkShaderModuleCreateInfo shader_info;
  std::memset(&shader_info, 0, sizeof(shader_info));
  shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  shader_info.codeSize = words.size() * sizeof(uint32_t);
  shader_info.pCode = words.data();
  VkResult vr = s.create_shader_module(s.device, &shader_info, nullptr, &shader_module);
  if (vr != VK_SUCCESS) return fail("vkCreateShaderModule", vr);

  VkDescriptorSetLayoutBinding bindings[2];
  std::memset(bindings, 0, sizeof(bindings));
  for (uint32_t i = 0; i < 2; ++i) {
    bindings[i].binding = i;
    bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  }
  VkDescriptorSetLayoutCreateInfo set_layout_info;
  std::memset(&set_layout_info, 0, sizeof(set_layout_info));
  set_layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  set_layout_info.bindingCount = 2;
  set_layout_info.pBindings = bindings;
  vr = s.create_descriptor_set_layout(s.device, &set_layout_info, nullptr, &set_layout);
  if (vr != VK_SUCCESS) return fail("vkCreateDescriptorSetLayout", vr);

  VkPushConstantRange push_range;
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = sizeof(DctRectPushConstants);
  VkPipelineLayoutCreateInfo pipeline_layout_info;
  std::memset(&pipeline_layout_info, 0, sizeof(pipeline_layout_info));
  pipeline_layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  pipeline_layout_info.setLayoutCount = 1;
  pipeline_layout_info.pSetLayouts = &set_layout;
  pipeline_layout_info.pushConstantRangeCount = 1;
  pipeline_layout_info.pPushConstantRanges = &push_range;
  vr = s.create_pipeline_layout(s.device, &pipeline_layout_info, nullptr, &pipeline_layout);
  if (vr != VK_SUCCESS) return fail("vkCreatePipelineLayout", vr);

  VkComputePipelineCreateInfo pipeline_info;
  std::memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_module;
  pipeline_info.stage.pName = "main";
  pipeline_info.layout = pipeline_layout;
  vr = s.create_compute_pipelines(s.device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline);
  if (vr != VK_SUCCESS) return fail("vkCreateComputePipelines", vr);

  const VkDeviceSize sizes[2] = {
      static_cast<VkDeviceSize>(input32.size()) * sizeof(int32_t),
      static_cast<VkDeviceSize>(out_count) * sizeof(int32_t)};
  for (int i = 0; i < 2; ++i) {
    VkBufferCreateInfo buffer_info;
    std::memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizes[i];
    buffer_info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vr = s.create_buffer(s.device, &buffer_info, nullptr, &buffers[i]);
    if (vr != VK_SUCCESS) return fail("vkCreateBuffer (DCT_RECT)", vr);
  }

  VkMemoryRequirements reqs[2];
  for (int i = 0; i < 2; ++i) s.get_buffer_memory_requirements(s.device, buffers[i], &reqs[i]);
  for (int i = 0; i < 2; ++i) {
    const uint32_t type = FindHostVisibleCoherentMemoryType(s.memory_properties, reqs[i].memoryTypeBits);
    if (type == UINT32_MAX) {
      s.last_error = "no host-visible coherent memory type for DCT rect buffers";
      cleanup();
      return false;
    }
    VkMemoryAllocateInfo alloc_info;
    std::memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc_info.allocationSize = reqs[i].size;
    alloc_info.memoryTypeIndex = type;
    vr = s.allocate_memory(s.device, &alloc_info, nullptr, &memories[i]);
    if (vr != VK_SUCCESS) return fail("vkAllocateMemory (DCT_RECT)", vr);
    vr = s.bind_buffer_memory(s.device, buffers[i], memories[i], 0);
    if (vr != VK_SUCCESS) return fail("vkBindBufferMemory (DCT_RECT)", vr);
  }

  const int32_t *uploads[2] = {input32.data(), output32.data()};
  for (int i = 0; i < 2; ++i) {
    void *mapped = nullptr;
    vr = s.map_memory(s.device, memories[i], 0, sizes[i], 0, &mapped);
    if (vr != VK_SUCCESS) return fail("vkMapMemory (DCT_RECT upload)", vr);
    std::memcpy(mapped, uploads[i], static_cast<size_t>(sizes[i]));
    s.unmap_memory(s.device, memories[i]);
  }

  VkDescriptorPoolSize pool_size;
  pool_size.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  pool_size.descriptorCount = 2;
  VkDescriptorPoolCreateInfo pool_info;
  std::memset(&pool_info, 0, sizeof(pool_info));
  pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  pool_info.maxSets = 1;
  pool_info.poolSizeCount = 1;
  pool_info.pPoolSizes = &pool_size;
  vr = s.create_descriptor_pool(s.device, &pool_info, nullptr, &descriptor_pool);
  if (vr != VK_SUCCESS) return fail("vkCreateDescriptorPool", vr);

  VkDescriptorSetAllocateInfo set_alloc_info;
  std::memset(&set_alloc_info, 0, sizeof(set_alloc_info));
  set_alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
  set_alloc_info.descriptorPool = descriptor_pool;
  set_alloc_info.descriptorSetCount = 1;
  set_alloc_info.pSetLayouts = &set_layout;
  vr = s.allocate_descriptor_sets(s.device, &set_alloc_info, &descriptor_set);
  if (vr != VK_SUCCESS) return fail("vkAllocateDescriptorSets", vr);

  VkDescriptorBufferInfo buffer_infos[2];
  VkWriteDescriptorSet writes[2];
  std::memset(buffer_infos, 0, sizeof(buffer_infos));
  std::memset(writes, 0, sizeof(writes));
  for (int i = 0; i < 2; ++i) {
    buffer_infos[i].buffer = buffers[i];
    buffer_infos[i].offset = 0;
    buffer_infos[i].range = VK_WHOLE_SIZE;
    writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[i].dstSet = descriptor_set;
    writes[i].dstBinding = static_cast<uint32_t>(i);
    writes[i].descriptorCount = 1;
    writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    writes[i].pBufferInfo = &buffer_infos[i];
  }
  s.update_descriptor_sets(s.device, 2, writes, 0, nullptr);

  VkCommandPoolCreateInfo cmd_pool_info;
  std::memset(&cmd_pool_info, 0, sizeof(cmd_pool_info));
  cmd_pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  cmd_pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  cmd_pool_info.queueFamilyIndex = s.queue_family;
  vr = s.create_command_pool(s.device, &cmd_pool_info, nullptr, &command_pool);
  if (vr != VK_SUCCESS) return fail("vkCreateCommandPool", vr);

  VkCommandBufferAllocateInfo cmd_alloc_info;
  std::memset(&cmd_alloc_info, 0, sizeof(cmd_alloc_info));
  cmd_alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  cmd_alloc_info.commandPool = command_pool;
  cmd_alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  cmd_alloc_info.commandBufferCount = 1;
  vr = s.allocate_command_buffers(s.device, &cmd_alloc_info, &command_buffer);
  if (vr != VK_SUCCESS) return fail("vkAllocateCommandBuffers", vr);

  VkCommandBufferBeginInfo begin_info;
  std::memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = s.begin_command_buffer(command_buffer, &begin_info);
  if (vr != VK_SUCCESS) return fail("vkBeginCommandBuffer", vr);

  s.cmd_bind_pipeline(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
  s.cmd_bind_descriptor_sets(command_buffer, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_layout, 0, 1, &descriptor_set, 0, nullptr);
  DctRectPushConstants pc;
  pc.width = width;
  pc.height = height;
  pc.in_stride = in_stride;
  pc.out_stride = out_stride;
  pc.bit_depth = bit_depth;
  pc.inverse = inverse ? 1 : 0;
  pc.shift1 = shift1;
  pc.shift2 = shift2;
  s.cmd_push_constants(command_buffer, pipeline_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
  s.cmd_dispatch(command_buffer, 1, 1, 1);

  vr = s.end_command_buffer(command_buffer);
  if (vr != VK_SUCCESS) return fail("vkEndCommandBuffer", vr);

  VkSubmitInfo submit_info;
  std::memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &command_buffer;
  vr = s.queue_submit(s.queue, 1, &submit_info, VK_NULL_HANDLE);
  if (vr != VK_SUCCESS) return fail("vkQueueSubmit", vr);
  vr = s.queue_wait_idle(s.queue);
  if (vr != VK_SUCCESS) return fail("vkQueueWaitIdle", vr);

  void *mapped = nullptr;
  vr = s.map_memory(s.device, memories[1], 0, sizes[1], 0, &mapped);
  if (vr != VK_SUCCESS) return fail("vkMapMemory (DCT_RECT output)", vr);
  std::memcpy(output->data(), mapped, static_cast<size_t>(sizes[1]));
  s.unmap_memory(s.device, memories[1]);
  cleanup();
  return true;
}

bool VulkanCompute::HighbdFdctRect(const std::vector<int16_t> &input,
                                    int stride, int width, int height,
                                    std::vector<int32_t> *output) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (output == nullptr) {
    impl_->last_error = "output is null";
    return false;
  }
  if (!((width == 4 || width == 8 || width == 16 || width == 32) &&
        (height == 4 || height == 8 || height == 16 || height == 32))) {
    impl_->last_error = "width and height must be 4, 8, 16 or 32";
    return false;
  }
  if (stride < width) {
    impl_->last_error = "stride must be >= width";
    return false;
  }
  const size_t need = static_cast<size_t>(height - 1) * static_cast<size_t>(stride) + static_cast<size_t>(width);
  if (input.size() < need) {
    impl_->last_error = "input is smaller than (height - 1) * stride + width";
    return false;
  }
  std::vector<int32_t> input32(input.begin(), input.end());
  std::vector<int32_t> out32;
  if (!DispatchDctRect(input32, stride, width, height, 8, false, width, &out32)) {
    return false;
  }
  output->assign(out32.begin(), out32.begin() + static_cast<std::ptrdiff_t>(width * height));
  return true;
}

bool VulkanCompute::HighbdIdctRectAdd(const std::vector<int32_t> &input,
                                       int width, int height, int bit_depth,
                                       int dst_stride,
                                       std::vector<uint16_t> *dest) {
  if (impl_ == nullptr || !impl_->initialized) {
    if (impl_ != nullptr) impl_->last_error = "VulkanCompute is not initialized";
    return false;
  }
  if (dest == nullptr) {
    impl_->last_error = "dest is null";
    return false;
  }
  if (!((width == 4 || width == 8 || width == 16 || width == 32) &&
        (height == 4 || height == 8 || height == 16 || height == 32))) {
    impl_->last_error = "width and height must be 4, 8, 16 or 32";
    return false;
  }
  if (bit_depth != 8 && bit_depth != 10 && bit_depth != 12) {
    impl_->last_error = "bit_depth must be 8, 10 or 12";
    return false;
  }
  if (dst_stride < width) {
    impl_->last_error = "dst_stride must be >= width";
    return false;
  }
  if (input.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) {
    impl_->last_error = "input has fewer than width * height coefficients";
    return false;
  }
  const size_t dest_count = static_cast<size_t>(height) * static_cast<size_t>(dst_stride);
  if (dest->size() < dest_count) dest->resize(dest_count, 0);
  std::vector<int32_t> input32(input.begin(), input.begin() + static_cast<std::ptrdiff_t>(width * height));
  std::vector<int32_t> out32(dest_count);
  for (size_t i = 0; i < dest_count; ++i) out32[i] = static_cast<int32_t>((*dest)[i]);
  if (!DispatchDctRect(input32, width, width, height, bit_depth, true, dst_stride, &out32)) {
    return false;
  }
  for (size_t i = 0; i < dest_count; ++i) (*dest)[i] = static_cast<uint16_t>(out32[i]);
  return true;
}

}  // namespace av2vk
