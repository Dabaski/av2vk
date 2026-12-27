# Golden generator linked against the pinned AVM v1.0.0 CPU oracle.
# The oracle library is produced by the reference build (see AGENTS.md 6.2)
# and lives under build/ (gitignored). When it is not present, this target is
# skipped; the committed golden header is still used by satd_test.
set(AVM_ORACLE_LIB "${CMAKE_SOURCE_DIR}/build/avm_ref/Release/avm.lib")
if(EXISTS "${AVM_ORACLE_LIB}")
  add_executable(avm_satd_golden avm_satd_golden.cpp)
  target_link_libraries(avm_satd_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_satd_golden_verify
    COMMAND avm_satd_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_satd_golden.h")
  add_test(NAME avm_satd_golden_selftest
    COMMAND avm_satd_golden --selftest)

  add_executable(avm_sad_golden avm_sad_golden.cpp)
  target_link_libraries(avm_sad_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_sad_golden_verify
    COMMAND avm_sad_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_sad_golden.h")
  add_test(NAME avm_sad_golden_selftest
    COMMAND avm_sad_golden --selftest)

  # Entropy writer golden: includes AVM's real bitwriter.h, so add the pinned
  # source root and the reference build dir (generated config headers).
  add_executable(avm_entropy_golden avm_entropy_golden.cpp)
  target_include_directories(avm_entropy_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_entropy_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_entropy_golden_verify
    COMMAND avm_entropy_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_entropy_golden.h")
  add_test(NAME avm_entropy_golden_selftest
    COMMAND avm_entropy_golden --selftest)

  add_executable(avm_fdct4x4_golden avm_fdct4x4_golden.cpp)
  target_link_libraries(avm_fdct4x4_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_fdct4x4_golden_verify
    COMMAND avm_fdct4x4_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fdct4x4_golden.h")
  add_test(NAME avm_fdct4x4_golden_selftest
    COMMAND avm_fdct4x4_golden --selftest)

  add_executable(avm_dc_pred_golden avm_dc_pred_golden.cpp)
  target_link_libraries(avm_dc_pred_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_dc_pred_golden_verify
    COMMAND avm_dc_pred_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_dc_pred_golden.h")
  add_test(NAME avm_dc_pred_golden_selftest
    COMMAND avm_dc_pred_golden --selftest)
else()
  message(STATUS "AVM oracle library not found at ${AVM_ORACLE_LIB}; golden generator target skipped")
endif()
