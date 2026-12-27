# Vulkan headers come from the Vulkan SDK (or an equivalent headers install).
# The runtime itself is loaded dynamically (vulkan-1.dll / libvulkan.so.1),
# so no Vulkan import library is linked.
if(WIN32 AND "$ENV{VULKAN_SDK}" STREQUAL "")
  file(GLOB _vulkan_sdk_dirs "C:/VulkanSDK/*")
  if(_vulkan_sdk_dirs)
    list(SORT _vulkan_sdk_dirs)
    list(GET _vulkan_sdk_dirs -1 _vulkan_sdk)
    set(ENV{VULKAN_SDK} "${_vulkan_sdk}")
    message(STATUS "VULKAN_SDK was not set; using newest installed SDK: ${_vulkan_sdk}")
  endif()
endif()

find_package(Vulkan REQUIRED)

add_library(av2vk_gpurt STATIC vk_runtime.cpp)
target_include_directories(av2vk_gpurt
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE ${Vulkan_INCLUDE_DIRS})
target_compile_features(av2vk_gpurt PUBLIC cxx_std_17)
