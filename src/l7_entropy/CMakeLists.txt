# Entropy writer layer (host-side range coder / CDF adaptation).
add_library(av2vk_entropy STATIC entropy_writer.cpp entropy_reader.cpp)
target_include_directories(av2vk_entropy
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(av2vk_entropy PUBLIC cxx_std_17)
