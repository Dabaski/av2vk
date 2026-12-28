# Transform layer (l3_transforms): quantizer parameter derivation.
add_library(av2vk_transforms STATIC quant_tables.cpp cfl_alpha.cpp)
target_include_directories(av2vk_transforms
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(av2vk_transforms PUBLIC cxx_std_17)
