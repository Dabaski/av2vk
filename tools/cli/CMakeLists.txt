# Bootstrap command-line encoder front end.
add_executable(av2vk_enc av2vk_enc.cpp)
target_link_libraries(av2vk_enc PRIVATE av2vk_bitstream)
target_compile_features(av2vk_enc PRIVATE cxx_std_17)
