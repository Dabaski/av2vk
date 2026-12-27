add_executable(bootstrap_test bootstrap_test.cpp)
add_test(NAME bootstrap COMMAND bootstrap_test)

add_executable(vk_device_test vk_device_test.cpp)
target_link_libraries(vk_device_test PRIVATE av2vk_gpurt)
add_test(NAME vk_device COMMAND vk_device_test)

add_executable(vk_compute_test vk_compute_test.cpp)
target_link_libraries(vk_compute_test PRIVATE av2vk_gpurt)
add_test(NAME vk_compute COMMAND vk_compute_test)
