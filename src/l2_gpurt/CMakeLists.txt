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

if(NOT Vulkan_GLSLC_EXECUTABLE)
  message(FATAL_ERROR "glslc (Vulkan SDK) is required to build the compute shaders")
endif()

set(AV2VK_SHADER_DIR "${CMAKE_BINARY_DIR}/shaders")
file(MAKE_DIRECTORY "${AV2VK_SHADER_DIR}")
set(AV2VK_FILL_SHADER "${AV2VK_SHADER_DIR}/fill.comp.spv")
set(AV2VK_SATD_SHADER "${AV2VK_SHADER_DIR}/satd.comp.spv")
set(AV2VK_SAD_SHADER "${AV2VK_SHADER_DIR}/sad.comp.spv")
set(AV2VK_FDCT4X4_SHADER "${AV2VK_SHADER_DIR}/fdct4x4.comp.spv")
set(AV2VK_FWHT4X4_SHADER "${AV2VK_SHADER_DIR}/fwht4x4.comp.spv")
set(AV2VK_IDTX_SHADER "${AV2VK_SHADER_DIR}/idtx.comp.spv")
set(AV2VK_IDTX_RECT_SHADER "${AV2VK_SHADER_DIR}/idtx_rect.comp.spv")
set(AV2VK_DCT_RECT_SHADER "${AV2VK_SHADER_DIR}/dct_rect.comp.spv")
set(AV2VK_FDCT8X8_SHADER "${AV2VK_SHADER_DIR}/fdct8x8.comp.spv")
set(AV2VK_FDCT16X16_SHADER "${AV2VK_SHADER_DIR}/fdct16x16.comp.spv")
set(AV2VK_FDCT32X32_SHADER "${AV2VK_SHADER_DIR}/fdct32x32.comp.spv")
set(AV2VK_FDCT64X64_SHADER "${AV2VK_SHADER_DIR}/fdct64x64.comp.spv")
set(AV2VK_DC_PRED_SHADER "${AV2VK_SHADER_DIR}/dc_pred.comp.spv")
set(AV2VK_QUANTIZE_SHADER "${AV2VK_SHADER_DIR}/quantize.comp.spv")
set(AV2VK_IWHT4X4_SHADER "${AV2VK_SHADER_DIR}/iwht4x4.comp.spv")
set(AV2VK_INTRA_MODES_SHADER "${AV2VK_SHADER_DIR}/intra_modes.comp.spv")
set(AV2VK_DR_PREDICTION_SHADER "${AV2VK_SHADER_DIR}/dr_prediction.comp.spv")
set(AV2VK_CFL_PREDICT_SHADER "${AV2VK_SHADER_DIR}/cfl_predict.comp.spv")
set(AV2VK_IDCT4X4_SHADER "${AV2VK_SHADER_DIR}/idct4x4.comp.spv")
set(AV2VK_IDCT16X16_SHADER "${AV2VK_SHADER_DIR}/idct16x16.comp.spv")
set(AV2VK_IDCT32X32_SHADER "${AV2VK_SHADER_DIR}/idct32x32.comp.spv")
set(AV2VK_IDCT64X64_SHADER "${AV2VK_SHADER_DIR}/idct64x64.comp.spv")

foreach(_shader IN ITEMS fill satd sad fdct4x4 fwht4x4 fdct8x8 fdct16x16 fdct32x32 fdct64x64 dc_pred quantize iwht4x4 intra_modes dr_prediction idtx idtx_rect dct_rect cfl_predict idct4x4 idct8x8 idct16x16 idct32x32 idct64x64)
  add_custom_command(
    OUTPUT "${AV2VK_SHADER_DIR}/${_shader}.comp.spv"
    COMMAND "${Vulkan_GLSLC_EXECUTABLE}" --target-env=vulkan1.1 -O -o
            "${AV2VK_SHADER_DIR}/${_shader}.comp.spv"
            "${CMAKE_SOURCE_DIR}/shaders/${_shader}.comp"
    DEPENDS "${CMAKE_SOURCE_DIR}/shaders/${_shader}.comp"
    COMMENT "Compiling Vulkan compute shader ${_shader}.comp to SPIR-V"
    VERBATIM)
endforeach()

add_custom_target(av2vk_shaders ALL DEPENDS "${AV2VK_FILL_SHADER}" "${AV2VK_SATD_SHADER}" "${AV2VK_SAD_SHADER}" "${AV2VK_FDCT4X4_SHADER}" "${AV2VK_FWHT4X4_SHADER}" "${AV2VK_IDTX_SHADER}" "${AV2VK_IDTX_RECT_SHADER}" "${AV2VK_DCT_RECT_SHADER}" "${AV2VK_FDCT8X8_SHADER}" "${AV2VK_FDCT16X16_SHADER}" "${AV2VK_FDCT32X32_SHADER}" "${AV2VK_FDCT64X64_SHADER}" "${AV2VK_DC_PRED_SHADER}" "${AV2VK_QUANTIZE_SHADER}" "${AV2VK_IWHT4X4_SHADER}" "${AV2VK_INTRA_MODES_SHADER}" "${AV2VK_DR_PREDICTION_SHADER}" "${AV2VK_CFL_PREDICT_SHADER}" "${AV2VK_IDCT4X4_SHADER}" "${AV2VK_IDCT8X8_SHADER}" "${AV2VK_IDCT16X16_SHADER}" "${AV2VK_IDCT32X32_SHADER}" "${AV2VK_IDCT64X64_SHADER}")

add_library(av2vk_gpurt STATIC vk_runtime.cpp vk_loader.cpp vk_compute.cpp)
add_dependencies(av2vk_gpurt av2vk_shaders)
target_include_directories(av2vk_gpurt
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE ${Vulkan_INCLUDE_DIRS})
target_compile_definitions(av2vk_gpurt
  PRIVATE AV2VK_SHADER_DIR="${AV2VK_SHADER_DIR}")
target_compile_features(av2vk_gpurt PUBLIC cxx_std_17)
