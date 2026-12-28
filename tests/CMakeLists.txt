find_package(Python3 COMPONENTS Interpreter REQUIRED)

add_executable(bootstrap_test bootstrap_test.cpp)
add_test(NAME bootstrap COMMAND bootstrap_test)

add_executable(vk_device_test vk_device_test.cpp)
target_link_libraries(vk_device_test PRIVATE av2vk_gpurt)
add_test(NAME vk_device COMMAND vk_device_test)

add_executable(vk_compute_test vk_compute_test.cpp)
target_link_libraries(vk_compute_test PRIVATE av2vk_gpurt)
add_test(NAME vk_compute COMMAND vk_compute_test)

add_executable(satd_gpu_test satd_gpu_test.cpp)
target_link_libraries(satd_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(satd_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME satd_gpu COMMAND satd_gpu_test)

add_executable(sad_gpu_test sad_gpu_test.cpp)
target_link_libraries(sad_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(sad_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME sad_gpu COMMAND sad_gpu_test)

add_executable(fdct4x4_gpu_test fdct4x4_gpu_test.cpp)
target_link_libraries(fdct4x4_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fdct4x4_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fdct4x4_gpu COMMAND fdct4x4_gpu_test)

add_executable(fwht4x4_gpu_test fwht4x4_gpu_test.cpp)
target_link_libraries(fwht4x4_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fwht4x4_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fwht4x4_gpu COMMAND fwht4x4_gpu_test)

add_executable(fdct8x8_gpu_test fdct8x8_gpu_test.cpp)
target_link_libraries(fdct8x8_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fdct8x8_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fdct8x8_gpu COMMAND fdct8x8_gpu_test)

add_executable(fdct16x16_gpu_test fdct16x16_gpu_test.cpp)
target_link_libraries(fdct16x16_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fdct16x16_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fdct16x16_gpu COMMAND fdct16x16_gpu_test)

add_executable(fdct32x32_gpu_test fdct32x32_gpu_test.cpp)
target_link_libraries(fdct32x32_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fdct32x32_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fdct32x32_gpu COMMAND fdct32x32_gpu_test)

add_executable(fdct64x64_gpu_test fdct64x64_gpu_test.cpp)
target_link_libraries(fdct64x64_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(fdct64x64_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME fdct64x64_gpu COMMAND fdct64x64_gpu_test)

add_executable(idtx_gpu_test idtx_gpu_test.cpp)
target_link_libraries(idtx_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idtx_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idtx_gpu COMMAND idtx_gpu_test)

add_executable(idtx_rect_gpu_test idtx_rect_gpu_test.cpp)
target_link_libraries(idtx_rect_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idtx_rect_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idtx_rect_gpu COMMAND idtx_rect_gpu_test)

add_executable(dct_rect_gpu_test dct_rect_gpu_test.cpp)
target_link_libraries(dct_rect_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(dct_rect_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME dct_rect_gpu COMMAND dct_rect_gpu_test)

add_executable(dc_pred_gpu_test dc_pred_gpu_test.cpp)
target_link_libraries(dc_pred_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(dc_pred_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME dc_pred_gpu COMMAND dc_pred_gpu_test)

add_executable(intra_modes_gpu_test intra_modes_gpu_test.cpp)
target_link_libraries(intra_modes_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(intra_modes_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME intra_modes_gpu COMMAND intra_modes_gpu_test)

add_executable(intra_vh_gpu_test intra_vh_gpu_test.cpp)
target_link_libraries(intra_vh_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(intra_vh_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME intra_vh_gpu COMMAND intra_vh_gpu_test)

add_executable(dr_prediction_gpu_test dr_prediction_gpu_test.cpp)
target_link_libraries(dr_prediction_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(dr_prediction_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME dr_prediction_gpu COMMAND dr_prediction_gpu_test)

add_executable(dr_intra_gpu_test dr_intra_gpu_test.cpp)
target_link_libraries(dr_intra_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(dr_intra_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME dr_intra_gpu COMMAND dr_intra_gpu_test)

add_executable(cfl_predict_gpu_test cfl_predict_gpu_test.cpp)
target_link_libraries(cfl_predict_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(cfl_predict_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME cfl_predict_gpu COMMAND cfl_predict_gpu_test)

add_executable(cfl_luma_gpu_test cfl_luma_gpu_test.cpp)
target_link_libraries(cfl_luma_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(cfl_luma_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME cfl_luma_gpu COMMAND cfl_luma_gpu_test)

add_executable(dc_edge_gpu_test dc_edge_gpu_test.cpp)
target_link_libraries(dc_edge_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(dc_edge_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME dc_edge_gpu COMMAND dc_edge_gpu_test)

add_executable(block_encode_gpu_test block_encode_gpu_test.cpp)
target_link_libraries(block_encode_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block_encode_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block_encode_gpu COMMAND block_encode_gpu_test)

add_executable(block8x8_gpu_test block8x8_gpu_test.cpp)
target_link_libraries(block8x8_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block8x8_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block8x8_gpu COMMAND block8x8_gpu_test)

add_executable(block16x16_gpu_test block16x16_gpu_test.cpp)
target_link_libraries(block16x16_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block16x16_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block16x16_gpu COMMAND block16x16_gpu_test)

add_executable(block32x32_gpu_test block32x32_gpu_test.cpp)
target_link_libraries(block32x32_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block32x32_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block32x32_gpu COMMAND block32x32_gpu_test)

add_executable(block64x64_gpu_test block64x64_gpu_test.cpp)
target_link_libraries(block64x64_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block64x64_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block64x64_gpu COMMAND block64x64_gpu_test)

add_executable(block_dr_gpu_test block_dr_gpu_test.cpp)
target_link_libraries(block_dr_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block_dr_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block_dr_gpu COMMAND block_dr_gpu_test)

add_executable(block_dr_rect_gpu_test block_dr_rect_gpu_test.cpp)
target_link_libraries(block_dr_rect_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block_dr_rect_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block_dr_rect_gpu COMMAND block_dr_rect_gpu_test)

add_executable(block_dr_rect_dct_gpu_test block_dr_rect_dct_gpu_test.cpp)
target_link_libraries(block_dr_rect_dct_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block_dr_rect_dct_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block_dr_rect_dct_gpu COMMAND block_dr_rect_dct_gpu_test)

add_executable(block_idtx_gpu_test block_idtx_gpu_test.cpp)
target_link_libraries(block_idtx_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(block_idtx_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME block_idtx_gpu COMMAND block_idtx_gpu_test)

add_executable(frame_encode_gpu_test frame_encode_gpu_test.cpp)
target_link_libraries(frame_encode_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_encode_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_encode_gpu COMMAND frame_encode_gpu_test)

add_executable(frame_encode_multiblock_gpu_test frame_encode_multiblock_gpu_test.cpp)
target_link_libraries(frame_encode_multiblock_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_encode_multiblock_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_encode_multiblock_gpu COMMAND frame_encode_multiblock_gpu_test)

add_executable(frame64_encode_gpu_test frame64_encode_gpu_test.cpp)
target_link_libraries(frame64_encode_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame64_encode_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame64_encode_gpu COMMAND frame64_encode_gpu_test)

add_executable(frame_dr_gpu_test frame_dr_gpu_test.cpp)
target_link_libraries(frame_dr_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_dr_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_dr_gpu COMMAND frame_dr_gpu_test)

add_executable(frame_modes_gpu_test frame_modes_gpu_test.cpp)
target_link_libraries(frame_modes_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_modes_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_modes_gpu COMMAND frame_modes_gpu_test)

add_executable(mode_search_gpu_test mode_search_gpu_test.cpp)
target_link_libraries(mode_search_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(mode_search_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME mode_search_gpu COMMAND mode_search_gpu_test)

add_executable(frame_yuv_gpu_test frame_yuv_gpu_test.cpp)
target_link_libraries(frame_yuv_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_yuv_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_yuv_gpu COMMAND frame_yuv_gpu_test)

add_executable(frame_yuv_cfl_gpu_test frame_yuv_cfl_gpu_test.cpp)
target_link_libraries(frame_yuv_cfl_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_yuv_cfl_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_yuv_cfl_gpu COMMAND frame_yuv_cfl_gpu_test)

add_executable(frame_yuv_cfl_auto_gpu_test frame_yuv_cfl_auto_gpu_test.cpp)
target_link_libraries(frame_yuv_cfl_auto_gpu_test PRIVATE av2vk_pipeline)
target_include_directories(frame_yuv_cfl_auto_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME frame_yuv_cfl_auto_gpu COMMAND frame_yuv_cfl_auto_gpu_test)

add_executable(quantize_gpu_test quantize_gpu_test.cpp)
target_link_libraries(quantize_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(quantize_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME quantize_gpu COMMAND quantize_gpu_test)

add_executable(quantize_adaptive_gpu_test quantize_adaptive_gpu_test.cpp)
target_link_libraries(quantize_adaptive_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(quantize_adaptive_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME quantize_adaptive_gpu COMMAND quantize_adaptive_gpu_test)

add_executable(iwht4x4_gpu_test iwht4x4_gpu_test.cpp)
target_link_libraries(iwht4x4_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(iwht4x4_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME iwht4x4_gpu COMMAND iwht4x4_gpu_test)

add_executable(idct4x4_gpu_test idct4x4_gpu_test.cpp)
target_link_libraries(idct4x4_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idct4x4_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idct4x4_gpu COMMAND idct4x4_gpu_test)

add_executable(idct8x8_gpu_test idct8x8_gpu_test.cpp)
target_link_libraries(idct8x8_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idct8x8_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idct8x8_gpu COMMAND idct8x8_gpu_test)

add_executable(idct16x16_gpu_test idct16x16_gpu_test.cpp)
target_link_libraries(idct16x16_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idct16x16_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idct16x16_gpu COMMAND idct16x16_gpu_test)

add_executable(idct32x32_gpu_test idct32x32_gpu_test.cpp)
target_link_libraries(idct32x32_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idct32x32_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idct32x32_gpu COMMAND idct32x32_gpu_test)

add_executable(idct64x64_gpu_test idct64x64_gpu_test.cpp)
target_link_libraries(idct64x64_gpu_test PRIVATE av2vk_gpurt)
target_include_directories(idct64x64_gpu_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME idct64x64_gpu COMMAND idct64x64_gpu_test)

add_executable(entropy_writer_test entropy_writer_test.cpp)
target_link_libraries(entropy_writer_test PRIVATE av2vk_entropy)
target_include_directories(entropy_writer_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME entropy_writer COMMAND entropy_writer_test)

add_executable(quant_builder_test quant_builder_test.cpp)
target_link_libraries(quant_builder_test PRIVATE av2vk_transforms)
target_include_directories(quant_builder_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME quant_builder COMMAND quant_builder_test)

add_executable(cfl_alpha_test cfl_alpha_test.cpp)
target_link_libraries(cfl_alpha_test PRIVATE av2vk_transforms)
target_include_directories(cfl_alpha_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME cfl_alpha COMMAND cfl_alpha_test)

add_executable(entropy_reader_test entropy_reader_test.cpp)
target_link_libraries(entropy_reader_test PRIVATE av2vk_entropy)
target_include_directories(entropy_reader_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME entropy_reader COMMAND entropy_reader_test)

add_executable(bit_writer_test bit_writer_test.cpp)
target_link_libraries(bit_writer_test PRIVATE av2vk_bitstream)
target_include_directories(bit_writer_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME bit_writer COMMAND bit_writer_test)

add_executable(bitstream_container_test bitstream_container_test.cpp)
target_link_libraries(bitstream_container_test PRIVATE av2vk_bitstream)
target_compile_definitions(bitstream_container_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME bitstream_container COMMAND bitstream_container_test)

add_executable(sequence_header_test sequence_header_test.cpp)
target_link_libraries(sequence_header_test PRIVATE av2vk_bitstream)
target_compile_definitions(sequence_header_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME sequence_header COMMAND sequence_header_test)

add_executable(still_picture_prefix_test still_picture_prefix_test.cpp)
target_link_libraries(still_picture_prefix_test PRIVATE av2vk_bitstream)
target_compile_definitions(still_picture_prefix_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME still_picture_prefix COMMAND still_picture_prefix_test)

add_executable(frame_header_test frame_header_test.cpp)
target_link_libraries(frame_header_test PRIVATE av2vk_bitstream)
target_compile_definitions(frame_header_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME frame_header COMMAND frame_header_test)

add_executable(frame_obu_test frame_obu_test.cpp)
target_link_libraries(frame_obu_test PRIVATE av2vk_bitstream)
target_compile_definitions(frame_obu_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME frame_obu COMMAND frame_obu_test)

add_executable(still_picture_ivf_test still_picture_ivf_test.cpp)
target_link_libraries(still_picture_ivf_test PRIVATE av2vk_bitstream)
target_compile_definitions(still_picture_ivf_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME still_picture_ivf COMMAND still_picture_ivf_test)

add_executable(tile_writer_test tile_writer_test.cpp)
target_link_libraries(tile_writer_test PRIVATE av2vk_bitstream)
target_compile_definitions(tile_writer_test PRIVATE
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME tile_writer COMMAND tile_writer_test)

find_program(AV2VK_AVMDEC_EXE NAMES avmdec avmdec.exe HINTS "${CMAKE_SOURCE_DIR}/build/avm_ref/Release")
if(AV2VK_AVMDEC_EXE)
  file(TO_CMAKE_PATH "${AV2VK_AVMDEC_EXE}" AV2VK_AVMDEC_EXE)
endif()
add_executable(cli_flat_gray_test cli_flat_gray_test.cpp)
add_dependencies(cli_flat_gray_test av2vk_enc)
target_compile_definitions(cli_flat_gray_test PRIVATE
  AV2VK_ENC_EXE="$<TARGET_FILE:av2vk_enc>"
  AV2VK_AVMDEC_EXE="${AV2VK_AVMDEC_EXE}"
  AV2VK_GOLDEN_DIR="${CMAKE_SOURCE_DIR}/tests/goldens")
add_test(NAME cli_flat_gray COMMAND cli_flat_gray_test)

# Generated AV2 specification tables: compile/use check.
add_executable(spec_tables_test spec_tables_test.cpp)
target_include_directories(spec_tables_test PRIVATE "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME spec_tables_compile COMMAND spec_tables_test)

# Code generator verification (completeness against pinned spec files).
set(AV2VK_CODEGEN "${CMAKE_SOURCE_DIR}/tools/codegen/av2_spec_tables.py")
set(AV2VK_SPEC_ATTACHMENTS "${CMAKE_SOURCE_DIR}/spec/av2_v1.0.0/attachments")
add_test(NAME codegen_spec_tables_verify
  COMMAND Python3::Interpreter "${AV2VK_CODEGEN}" verify
          --input "${AV2VK_SPEC_ATTACHMENTS}"
          --output-dir "${CMAKE_SOURCE_DIR}/generated")
add_test(NAME codegen_spec_tables_selftest
  COMMAND Python3::Interpreter "${AV2VK_CODEGEN}" selftest)

# Tile CDF generator verification (complete selected AVM arrays).
set(AV2VK_TILE_CDF_CODEGEN "${CMAKE_SOURCE_DIR}/tools/codegen/av2_tile_cdfs.py")
add_test(NAME codegen_tile_cdfs_verify
  COMMAND Python3::Interpreter "${AV2VK_TILE_CDF_CODEGEN}" verify)
add_test(NAME codegen_tile_cdfs_selftest
  COMMAND Python3::Interpreter "${AV2VK_TILE_CDF_CODEGEN}" selftest)

# Parity gap tool verification and live inventory.
set(AV2VK_PARITY_GAP "${CMAKE_SOURCE_DIR}/tools/parity_gap/parity_gap.py")
add_test(NAME parity_gap_selftest
  COMMAND Python3::Interpreter "${AV2VK_PARITY_GAP}" selftest)
add_test(NAME parity_gap_scan
  COMMAND Python3::Interpreter "${AV2VK_PARITY_GAP}" scan
          --avm "${CMAKE_SOURCE_DIR}/third_party/avm"
          --src "${CMAKE_SOURCE_DIR}/src"
          --no-write)
