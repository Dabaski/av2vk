# Bitstream layer (l8_bitstream): MSB-first bit writer + OBU header helpers.
add_library(av2vk_bitstream STATIC bit_writer.cpp sequence_header.cpp frame_header.cpp)
target_include_directories(av2vk_bitstream
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_compile_features(av2vk_bitstream PUBLIC cxx_std_17)
