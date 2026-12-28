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

  add_executable(avm_entropy_reader_golden avm_entropy_reader_golden.cpp)
  target_include_directories(avm_entropy_reader_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_entropy_reader_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_entropy_reader_golden_verify
    COMMAND avm_entropy_reader_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_entropy_reader_golden.h")
  add_test(NAME avm_entropy_reader_golden_selftest
    COMMAND avm_entropy_reader_golden --selftest)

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

  add_executable(avm_bitwriter_golden avm_bitwriter_golden.cpp)
  target_include_directories(avm_bitwriter_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  # bitstream.obj (which holds the OBU helpers) references TFLite/absl/ruy/...
  # Reuse the exact link list of the reference build's avmenc.vcxproj.
  set(AVM_LINK_LIBS "")
  if(EXISTS "${CMAKE_SOURCE_DIR}/build/avm_ref/avmenc.vcxproj")
    file(READ "${CMAKE_SOURCE_DIR}/build/avm_ref/avmenc.vcxproj" _avmenc_vcxproj)
    string(REGEX MATCH "<AdditionalDependencies>Release\\\\avm\\.lib;([^<]+)</AdditionalDependencies>" _avm_deps_match "${_avmenc_vcxproj}")
    if(_avm_deps_match)
      string(REGEX REPLACE "^<AdditionalDependencies>Release\\\\avm\\.lib;" "" _avm_deps "${_avm_deps_match}")
      string(REPLACE ";" "|" _avm_deps "${_avm_deps}")
      string(REPLACE "\\" "/" _avm_deps "${_avm_deps}")
      string(REPLACE "|" ";" _avm_deps "${_avm_deps}")
      foreach(_d IN LISTS _avm_deps)
        if(_d MATCHES "\\.lib$" AND NOT _d MATCHES "^(kernel32|user32|gdi32|winspool|shell32|ole32|oleaut32|uuid|comdlg32|advapi32)\\.lib$")
          list(APPEND AVM_LINK_LIBS "${CMAKE_SOURCE_DIR}/build/avm_ref/${_d}")
        endif()
      endforeach()
      list(LENGTH AVM_LINK_LIBS _avm_link_count)
      message(STATUS "AVM golden link: ${_avm_link_count} extra reference libraries from avmenc.vcxproj")
    endif()
  endif()
  target_link_libraries(avm_bitwriter_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_bitwriter_golden_verify
    COMMAND avm_bitwriter_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_bitwriter_golden.h")
  add_test(NAME avm_bitwriter_golden_selftest
    COMMAND avm_bitwriter_golden --selftest)

  add_executable(avm_quantize_golden avm_quantize_golden.cpp)
  target_link_libraries(avm_quantize_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_quantize_golden_verify
    COMMAND avm_quantize_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_quantize_golden.h")
  add_test(NAME avm_quantize_golden_selftest
    COMMAND avm_quantize_golden --selftest)

  add_executable(avm_quantize_adaptive_golden avm_quantize_adaptive_golden.cpp)
  target_link_libraries(avm_quantize_adaptive_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_quantize_adaptive_golden_verify
    COMMAND avm_quantize_adaptive_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_quantize_adaptive_golden.h")
  add_test(NAME avm_quantize_adaptive_golden_selftest
    COMMAND avm_quantize_adaptive_golden --selftest)

  add_executable(avm_idct4x4_golden avm_idct4x4_golden.cpp)
  target_include_directories(avm_idct4x4_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idct4x4_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idct4x4_golden_verify
    COMMAND avm_idct4x4_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idct4x4_golden.h")
  add_test(NAME avm_idct4x4_golden_selftest
    COMMAND avm_idct4x4_golden --selftest)

  add_executable(avm_fdct8x8_golden avm_fdct8x8_golden.cpp)
  target_link_libraries(avm_fdct8x8_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_fdct8x8_golden_verify
    COMMAND avm_fdct8x8_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fdct8x8_golden.h")
  add_test(NAME avm_fdct8x8_golden_selftest
    COMMAND avm_fdct8x8_golden --selftest)

  add_executable(avm_fwht4x4_golden avm_fwht4x4_golden.cpp)
  target_link_libraries(avm_fwht4x4_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_fwht4x4_golden_verify
    COMMAND avm_fwht4x4_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fwht4x4_golden.h")
  add_test(NAME avm_fwht4x4_golden_selftest
    COMMAND avm_fwht4x4_golden --selftest)

  add_executable(avm_quant_builder_golden avm_quant_builder_golden.cpp)
  target_include_directories(avm_quant_builder_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_quant_builder_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_quant_builder_golden_verify
    COMMAND avm_quant_builder_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_quant_builder_golden.h")
  add_test(NAME avm_quant_builder_golden_selftest
    COMMAND avm_quant_builder_golden --selftest)

  add_executable(avm_block8x8_golden avm_block8x8_golden.cpp)
  target_include_directories(avm_block8x8_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block8x8_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block8x8_golden_verify
    COMMAND avm_block8x8_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block8x8_golden.h")
  add_test(NAME avm_block8x8_golden_selftest
    COMMAND avm_block8x8_golden --selftest)

  add_executable(avm_fdct16x16_golden avm_fdct16x16_golden.cpp)
  target_include_directories(avm_fdct16x16_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_fdct16x16_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_fdct16x16_golden_verify
    COMMAND avm_fdct16x16_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fdct16x16_golden.h")
  add_test(NAME avm_fdct16x16_golden_selftest
    COMMAND avm_fdct16x16_golden --selftest)

  add_executable(avm_fdct32x32_golden avm_fdct32x32_golden.cpp)
  target_include_directories(avm_fdct32x32_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_fdct32x32_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_fdct32x32_golden_verify
    COMMAND avm_fdct32x32_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fdct32x32_golden.h")
  add_test(NAME avm_fdct32x32_golden_selftest
    COMMAND avm_fdct32x32_golden --selftest)

  add_executable(avm_idct32x32_golden avm_idct32x32_golden.cpp)
  target_include_directories(avm_idct32x32_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idct32x32_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idct32x32_golden_verify
    COMMAND avm_idct32x32_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idct32x32_golden.h")
  add_test(NAME avm_idct32x32_golden_selftest
    COMMAND avm_idct32x32_golden --selftest)

  add_executable(avm_block32x32_golden avm_block32x32_golden.cpp)
  target_include_directories(avm_block32x32_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block32x32_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block32x32_golden_verify
    COMMAND avm_block32x32_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block32x32_golden.h")
  add_test(NAME avm_block32x32_golden_selftest
    COMMAND avm_block32x32_golden --selftest)

  add_executable(avm_frame_multiblock_golden avm_frame_multiblock_golden.cpp)
  target_include_directories(avm_frame_multiblock_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_multiblock_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_multiblock_golden_verify
    COMMAND avm_frame_multiblock_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_multiblock_golden.h")
  add_test(NAME avm_frame_multiblock_golden_selftest
    COMMAND avm_frame_multiblock_golden --selftest)

  add_executable(avm_fdct64x64_golden avm_fdct64x64_golden.cpp)
  target_include_directories(avm_fdct64x64_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_fdct64x64_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_fdct64x64_golden_verify
    COMMAND avm_fdct64x64_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_fdct64x64_golden.h")
  add_test(NAME avm_fdct64x64_golden_selftest
    COMMAND avm_fdct64x64_golden --selftest)

  add_executable(avm_idct64x64_golden avm_idct64x64_golden.cpp)
  target_include_directories(avm_idct64x64_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idct64x64_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idct64x64_golden_verify
    COMMAND avm_idct64x64_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idct64x64_golden.h")
  add_test(NAME avm_idct64x64_golden_selftest
    COMMAND avm_idct64x64_golden --selftest)

  add_executable(avm_block64x64_golden avm_block64x64_golden.cpp)
  target_include_directories(avm_block64x64_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block64x64_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block64x64_golden_verify
    COMMAND avm_block64x64_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block64x64_golden.h")
  add_test(NAME avm_block64x64_golden_selftest
    COMMAND avm_block64x64_golden --selftest)

  add_executable(avm_frame64_golden avm_frame64_golden.cpp)
  target_include_directories(avm_frame64_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame64_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame64_golden_verify
    COMMAND avm_frame64_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame64_golden.h")
  add_test(NAME avm_frame64_golden_selftest
    COMMAND avm_frame64_golden --selftest)

  add_executable(avm_dr_prediction_golden avm_dr_prediction_golden.cpp)
  target_include_directories(avm_dr_prediction_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_dr_prediction_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_dr_prediction_golden_verify
    COMMAND avm_dr_prediction_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_dr_prediction_golden.h")
  add_test(NAME avm_dr_prediction_golden_selftest
    COMMAND avm_dr_prediction_golden --selftest)

  add_executable(avm_dr_intra_golden avm_dr_intra_golden.cpp)
  target_include_directories(avm_dr_intra_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_dr_intra_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_dr_intra_golden_verify
    COMMAND avm_dr_intra_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_dr_intra_golden.h")
  add_test(NAME avm_dr_intra_golden_selftest
    COMMAND avm_dr_intra_golden --selftest)

  add_executable(avm_block_dr_golden avm_block_dr_golden.cpp)
  target_include_directories(avm_block_dr_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block_dr_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block_dr_golden_verify
    COMMAND avm_block_dr_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block_dr_golden.h")
  add_test(NAME avm_block_dr_golden_selftest
    COMMAND avm_block_dr_golden --selftest)

  add_executable(avm_idtx_golden avm_idtx_golden.cpp)
  target_include_directories(avm_idtx_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idtx_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idtx_golden_verify
    COMMAND avm_idtx_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idtx_golden.h")
  add_test(NAME avm_idtx_golden_selftest
    COMMAND avm_idtx_golden --selftest)

  add_executable(avm_idtx_rect_golden avm_idtx_rect_golden.cpp)
  target_include_directories(avm_idtx_rect_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idtx_rect_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idtx_rect_golden_verify
    COMMAND avm_idtx_rect_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idtx_rect_golden.h")
  add_test(NAME avm_idtx_rect_golden_selftest
    COMMAND avm_idtx_rect_golden --selftest)

  add_executable(avm_dct_rect_golden avm_dct_rect_golden.cpp)
  target_include_directories(avm_dct_rect_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_dct_rect_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_dct_rect_golden_verify
    COMMAND avm_dct_rect_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_dct_rect_golden.h")
  add_test(NAME avm_dct_rect_golden_selftest
    COMMAND avm_dct_rect_golden --selftest)

  add_executable(avm_block_dr_rect_golden avm_block_dr_rect_golden.cpp)
  target_include_directories(avm_block_dr_rect_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block_dr_rect_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block_dr_rect_golden_verify
    COMMAND avm_block_dr_rect_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block_dr_rect_golden.h")
  add_test(NAME avm_block_dr_rect_golden_selftest
    COMMAND avm_block_dr_rect_golden --selftest)

  add_executable(avm_block_dr_rect_dct_golden avm_block_dr_rect_dct_golden.cpp)
  target_include_directories(avm_block_dr_rect_dct_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block_dr_rect_dct_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block_dr_rect_dct_golden_verify
    COMMAND avm_block_dr_rect_dct_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block_dr_rect_dct_golden.h")
  add_test(NAME avm_block_dr_rect_dct_golden_selftest
    COMMAND avm_block_dr_rect_dct_golden --selftest)

  add_executable(avm_block_idtx_golden avm_block_idtx_golden.cpp)
  target_include_directories(avm_block_idtx_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block_idtx_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block_idtx_golden_verify
    COMMAND avm_block_idtx_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block_idtx_golden.h")
  add_test(NAME avm_block_idtx_golden_selftest
    COMMAND avm_block_idtx_golden --selftest)

  add_executable(avm_frame_dr_golden avm_frame_dr_golden.cpp)
  target_include_directories(avm_frame_dr_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_dr_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_dr_golden_verify
    COMMAND avm_frame_dr_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_dr_golden.h")
  add_test(NAME avm_frame_dr_golden_selftest
    COMMAND avm_frame_dr_golden --selftest)

  add_executable(avm_frame_modes_golden avm_frame_modes_golden.cpp)
  target_include_directories(avm_frame_modes_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_modes_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_modes_golden_verify
    COMMAND avm_frame_modes_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_modes_golden.h")
  add_test(NAME avm_frame_modes_golden_selftest
    COMMAND avm_frame_modes_golden --selftest)

  add_executable(avm_frame_yuv_golden avm_frame_yuv_golden.cpp)
  target_include_directories(avm_frame_yuv_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_yuv_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_yuv_golden_verify
    COMMAND avm_frame_yuv_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_yuv_golden.h")
  add_test(NAME avm_frame_yuv_golden_selftest
    COMMAND avm_frame_yuv_golden --selftest)

  add_executable(avm_frame_yuv_cfl_golden avm_frame_yuv_cfl_golden.cpp)
  target_include_directories(avm_frame_yuv_cfl_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_yuv_cfl_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_yuv_cfl_golden_verify
    COMMAND avm_frame_yuv_cfl_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_yuv_cfl_golden.h")
  add_test(NAME avm_frame_yuv_cfl_golden_selftest
    COMMAND avm_frame_yuv_cfl_golden --selftest)

  add_executable(avm_frame_yuv_cfl_auto_golden avm_frame_yuv_cfl_auto_golden.cpp)
  target_include_directories(avm_frame_yuv_cfl_auto_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_yuv_cfl_auto_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_yuv_cfl_auto_golden_verify
    COMMAND avm_frame_yuv_cfl_auto_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_yuv_cfl_auto_golden.h")
  add_test(NAME avm_frame_yuv_cfl_auto_golden_selftest
    COMMAND avm_frame_yuv_cfl_auto_golden --selftest)

  add_executable(avm_cfl_golden avm_cfl_golden.cpp)
  target_include_directories(avm_cfl_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_cfl_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_cfl_golden_verify
    COMMAND avm_cfl_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_cfl_golden.h")
  add_test(NAME avm_cfl_golden_selftest
    COMMAND avm_cfl_golden --selftest)

  add_executable(avm_cfl_luma_golden avm_cfl_luma_golden.cpp)
  target_include_directories(avm_cfl_luma_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_cfl_luma_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_cfl_luma_golden_verify
    COMMAND avm_cfl_luma_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_cfl_luma_golden.h")
  add_test(NAME avm_cfl_luma_golden_selftest
    COMMAND avm_cfl_luma_golden --selftest)

  add_executable(avm_cfl_alpha_golden avm_cfl_alpha_golden.cpp)
  target_include_directories(avm_cfl_alpha_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_cfl_alpha_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_cfl_alpha_golden_verify
    COMMAND avm_cfl_alpha_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_cfl_alpha_golden.h")
  add_test(NAME avm_cfl_alpha_golden_selftest
    COMMAND avm_cfl_alpha_golden --selftest)

  add_executable(avm_intra_vh_golden avm_intra_vh_golden.cpp)
  target_include_directories(avm_intra_vh_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_intra_vh_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_intra_vh_golden_verify
    COMMAND avm_intra_vh_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_intra_vh_golden.h")
  add_test(NAME avm_intra_vh_golden_selftest
    COMMAND avm_intra_vh_golden --selftest)

  add_executable(avm_idct16x16_golden avm_idct16x16_golden.cpp)
  target_include_directories(avm_idct16x16_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idct16x16_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idct16x16_golden_verify
    COMMAND avm_idct16x16_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idct16x16_golden.h")
  add_test(NAME avm_idct16x16_golden_selftest
    COMMAND avm_idct16x16_golden --selftest)

  add_executable(avm_block16x16_golden avm_block16x16_golden.cpp)
  target_include_directories(avm_block16x16_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block16x16_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block16x16_golden_verify
    COMMAND avm_block16x16_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block16x16_golden.h")
  add_test(NAME avm_block16x16_golden_selftest
    COMMAND avm_block16x16_golden --selftest)

  add_executable(avm_idct8x8_golden avm_idct8x8_golden.cpp)
  target_include_directories(avm_idct8x8_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_idct8x8_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_idct8x8_golden_verify
    COMMAND avm_idct8x8_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_idct8x8_golden.h")
  add_test(NAME avm_idct8x8_golden_selftest
    COMMAND avm_idct8x8_golden --selftest)

  add_executable(avm_dc_edge_golden avm_dc_edge_golden.cpp)
  target_link_libraries(avm_dc_edge_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_dc_edge_golden_verify
    COMMAND avm_dc_edge_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_dc_edge_golden.h")
  add_test(NAME avm_dc_edge_golden_selftest
    COMMAND avm_dc_edge_golden --selftest)

  add_executable(avm_frame_encode_golden avm_frame_encode_golden.cpp)
  target_include_directories(avm_frame_encode_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_frame_encode_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_frame_encode_golden_verify
    COMMAND avm_frame_encode_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_frame_encode_golden.h")
  add_test(NAME avm_frame_encode_golden_selftest
    COMMAND avm_frame_encode_golden --selftest)

  add_executable(avm_iwht4x4_golden avm_iwht4x4_golden.cpp)
  target_link_libraries(avm_iwht4x4_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_iwht4x4_golden_verify
    COMMAND avm_iwht4x4_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_iwht4x4_golden.h")
  add_test(NAME avm_iwht4x4_golden_selftest
    COMMAND avm_iwht4x4_golden --selftest)

  add_executable(avm_block_encode_golden avm_block_encode_golden.cpp)
  target_include_directories(avm_block_encode_golden PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/avm"
    "${CMAKE_SOURCE_DIR}/build/avm_ref")
  target_link_libraries(avm_block_encode_golden PRIVATE
    "${AVM_ORACLE_LIB}" ${AVM_LINK_LIBS})
  add_test(NAME avm_block_encode_golden_verify
    COMMAND avm_block_encode_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_block_encode_golden.h")
  add_test(NAME avm_block_encode_golden_selftest
    COMMAND avm_block_encode_golden --selftest)

  add_executable(avm_intra_modes_golden avm_intra_modes_golden.cpp)
  target_link_libraries(avm_intra_modes_golden PRIVATE "${AVM_ORACLE_LIB}")
  add_test(NAME avm_intra_modes_golden_verify
    COMMAND avm_intra_modes_golden --verify "${CMAKE_SOURCE_DIR}/generated/avm_intra_modes_golden.h")
  add_test(NAME avm_intra_modes_golden_selftest
    COMMAND avm_intra_modes_golden --selftest)
else()
  message(STATUS "AVM oracle library not found at ${AVM_ORACLE_LIB}; golden generator target skipped")
endif()
