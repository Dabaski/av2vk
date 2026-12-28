# Pipeline layer (l6_pipeline): composed encode/reconstruct stages.
add_library(av2vk_pipeline STATIC block_encode.cpp)
target_include_directories(av2vk_pipeline
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(av2vk_pipeline PUBLIC av2vk_gpurt av2vk_transforms)
target_compile_features(av2vk_pipeline PUBLIC cxx_std_17)
