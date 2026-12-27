# Benchmark harness (not a CTest target). Build with the project, run from build/.
add_executable(av2vk_bench av2_bench.cpp)
target_link_libraries(av2vk_bench PRIVATE av2vk_pipeline)
target_include_directories(av2vk_bench PRIVATE "${CMAKE_SOURCE_DIR}/generated")
target_compile_features(av2vk_bench PRIVATE cxx_std_17)
