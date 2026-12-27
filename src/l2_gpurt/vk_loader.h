// Internal Vulkan loader helper for l2_gpurt.
// Dynamically loads the platform Vulkan loader so that a missing loader is a
// clean failure/SKIP rather than a process start-up failure.
#ifndef AV2VK_VK_LOADER_H_
#define AV2VK_VK_LOADER_H_

namespace av2vk {
namespace internal {

// Returns the platform loader handle, or nullptr when unavailable.
void *LoadVulkanLibrary();

// Resolves a symbol from the loader, or nullptr when unavailable.
void *LoadVulkanSymbol(const char *name);

}  // namespace internal
}  // namespace av2vk

#endif  // AV2VK_VK_LOADER_H_
