# A portable packet -> resource snapshot -> generated GLSL -> renderer contract.
# No NRI, SDL, SPIR-V catalogs or title-derived translated shaders are linked.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(pica_host "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/native_game_runtime")
set(pica_azahar "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/third_party/azahar_pica")
set(pica_adapted "${CMAKE_CURRENT_BINARY_DIR}/portable-pica")
get_filename_component(pica_repo "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${pica_repo}/tools/android/prepare_pica_pipeline.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${pica_repo}/tools/android/prepare_pica_pipeline.py"
    "${TRIAEVUM_SOURCE_DIR}" "${pica_adapted}" COMMAND_ERROR_IS_FATAL ANY)

include(FetchContent)
set(fmt_archive "https://codeload.github.com/fmtlib/fmt/tar.gz/refs/tags/11.2.0")
if(EXISTS "${pica_repo}/local/dependency-cache/fmt-11.2.0.tar.gz")
    set(fmt_archive "${pica_repo}/local/dependency-cache/fmt-11.2.0.tar.gz")
endif()
set(FMT_DOC OFF CACHE BOOL "" FORCE)
set(FMT_TEST OFF CACHE BOOL "" FORCE)
set(FMT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(fmt URL "${fmt_archive}"
    URL_HASH SHA256=bc23066d87ab3168f27cef3e97d545fa63314f5c79df5ea444d41d56f962c6af
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(fmt)
if(NOT TARGET nlohmann_json::nlohmann_json)
    set(pica_json_cache "${TRIAEVUM_SOURCE_DIR}/../../build/native-672d13f/_deps/nlohmann_json-src")
    if(EXISTS "${pica_json_cache}/CMakeLists.txt")
        set(FETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON "${pica_json_cache}")
    endif()
    set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
    FetchContent_MakeAvailable(nlohmann_json)
endif()

add_library(mm3d_pica_pipeline STATIC
    "${CMAKE_CURRENT_LIST_DIR}/pica_gles_packet_consumer.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/pica_gles_target_seed.cpp"
    "${pica_adapted}/oot3d_native_pica_shader_gen.cpp"
    "${pica_adapted}/oot3d_native_pica_vulkan_bridge.cpp"
    "${pica_adapted}/glsl_shader_decompiler.cpp"
    "${pica_frontend}/oot3d_native_pica_frontend.cpp"
    "${pica_frontend}/oot3d_native_pica_draw_state.cpp"
    "${pica_frontend}/oot3d_native_pica_program_descriptor.cpp"
    "${pica_frontend}/oot3d_native_pica_transfer.cpp"
    "${pica_host}/oot3d_native_pica_submission.cpp"
    "${pica_host}/oot3d_native_pica_vulkan_plan.cpp")
set_target_properties(mm3d_pica_pipeline PROPERTIES POSITION_INDEPENDENT_CODE ON)
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/pica_gles_packet_consumer.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/pica_gles_target_seed.cpp"
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Werror")
target_compile_features(mm3d_pica_pipeline PUBLIC cxx_std_20)
target_compile_options(mm3d_pica_pipeline PRIVATE -ffunction-sections -fdata-sections
    "$<$<CXX_COMPILER_ID:Clang>:-ffp-model=strict>"
    "$<$<CXX_COMPILER_ID:GNU>:-fno-fast-math;-ffp-contract=off>")
target_link_options(mm3d_pica_pipeline INTERFACE -Wl,--gc-sections)
target_include_directories(mm3d_pica_pipeline PUBLIC "${CMAKE_CURRENT_LIST_DIR}")
target_include_directories(mm3d_pica_pipeline SYSTEM PUBLIC "${pica_host}" "${pica_azahar}")
target_include_directories(mm3d_pica_pipeline SYSTEM PRIVATE
    "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/native_a32_runtime/upstream")
target_link_libraries(mm3d_pica_pipeline PUBLIC mm3d_gles_renderer nlohmann_json::nlohmann_json PRIVATE fmt::fmt-header-only)
