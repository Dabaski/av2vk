// Internal Vulkan loader helper for l2_gpurt.
#include "vk_loader.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace av2vk {
namespace internal {

void *LoadVulkanLibrary() {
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

void *LoadVulkanSymbol(const char *name) {
  void *loader = LoadVulkanLibrary();
  if (loader == nullptr) {
    return nullptr;
  }
#ifdef _WIN32
  return reinterpret_cast<void *>(
      GetProcAddress(static_cast<HMODULE>(loader), name));
#else
  return dlsym(loader, name);
#endif
}

}  // namespace internal
}  // namespace av2vk
