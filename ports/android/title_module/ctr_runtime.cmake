# Early CPU/service integration, with a guarded scheduler boundary correction.
# This does not configure the production MM3D observer registry or a GPU host.
file(READ "${TRIAEVUM_SOURCE_DIR}/CMake/oot3d/host_services.cmake" host_services_cmake)
string(REGEX MATCH "set\\(_oot3d_native_a32_ctr_host_sources[^)]*\\)" host_sources_block "${host_services_cmake}")
if(NOT host_sources_block)
    message(FATAL_ERROR "Pinned upstream CTR source inventory is missing")
endif()
string(REGEX MATCHALL "tools/[^ \t\r\n)]+\\.cpp" host_sources "${host_sources_block}")
list(LENGTH host_sources host_source_count)
if(NOT host_source_count EQUAL 18)
    message(FATAL_ERROR "Unexpected pinned CTR source inventory")
endif()
list(TRANSFORM host_sources PREPEND "${TRIAEVUM_SOURCE_DIR}/")
include("${CMAKE_CURRENT_LIST_DIR}/scheduler_boundary.cmake")
add_library(mm3d_ctr_runtime STATIC ${host_sources}
    "${process_patched}"
    "${title_host}/oot3d_native_a32_process_image.cpp"
    "${title_host}/oot3d_native_compiled_functions.cpp"
    "${title_host}/oot3d_native_pica_submission.cpp"
    "${title_host}/oot3d_native_pica_a32_memory_view.cpp"
    "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/native_pica_frontend/oot3d_native_pica_transfer.cpp"
    "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/native_pica_frontend/oot3d_native_pica_frontend.cpp"
    "${TRIAEVUM_SOURCE_DIR}/tools/three_ds/input/three_ds_input.cpp"
    "${TRIAEVUM_SOURCE_DIR}/tools/three_ds/input/three_ds_motion_composition.cpp"
    "${TRIAEVUM_SOURCE_DIR}/tools/three_ds/input/three_ds_touch_skin.cpp")
target_compile_definitions(mm3d_ctr_runtime PRIVATE
    OOT3D_CTR_HOST_SERVICE_PICA_ONLY=1 OOT3D_WHOLE_AOT_PRODUCT_MODE=1
    OOT3D_NATIVE_DIRECT_AOT_PLUGIN=1 OOT3D_NATIVE_GENERATED_WHOLE_AOT=1 NOMINMAX)
target_include_directories(mm3d_ctr_runtime SYSTEM PUBLIC
    "${TRIAEVUM_SOURCE_DIR}/tools/three_ds/input"
    "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/native_pica_frontend"
    "${TRIAEVUM_SOURCE_DIR}/runtime/three_ds_recomp/include")
target_include_directories(mm3d_ctr_runtime PRIVATE
    "${TRIAEVUM_SOURCE_DIR}/tools/oot3d/third_party/azahar_audio")
target_compile_options(mm3d_ctr_runtime PRIVATE -O1 -ffp-model=strict)
target_link_libraries(mm3d_ctr_runtime PUBLIC mm3d_title_loader)
add_executable(mm3d_ctr_probe ctr_startup.cpp ctr_pica_bridge.cpp)
target_compile_options(mm3d_ctr_probe PRIVATE -O1 -ffp-model=strict -Wall -Wextra -Werror)
target_link_libraries(mm3d_ctr_probe PRIVATE mm3d_ctr_runtime)
target_link_options(mm3d_ctr_probe PRIVATE -Wl,-z,max-page-size=16384)

option(MM3D_BUILD_FIRST_DRAW_PROBE "Build the private EGL first-draw diagnostic" OFF)
if(MM3D_BUILD_FIRST_DRAW_PROBE)
    add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../compat_probe" first-draw-renderer EXCLUDE_FROM_ALL)
    add_executable(mm3d_first_draw_probe ctr_startup.cpp ctr_pica_bridge.cpp ctr_gles_first_draw.cpp
        ../renderer/egl_probe_context.cpp)
    target_compile_definitions(mm3d_first_draw_probe PRIVATE MM3D_CTR_FIRST_DRAW=1)
    target_compile_options(mm3d_first_draw_probe PRIVATE -O1 -ffp-model=strict -Wall -Wextra -Werror)
    target_link_libraries(mm3d_first_draw_probe PRIVATE mm3d_ctr_runtime mm3d_pica_pipeline)
    target_link_options(mm3d_first_draw_probe PRIVATE -Wl,-z,max-page-size=16384)
endif()

# ROM-free regression and an unchanged-source negative control. These compile
# the registry dispatcher; the real title probe above retains whole-AOT mode.
# This upstream header has product-only counters unused in the control build.
set_source_files_properties("${process_original}" PROPERTIES COMPILE_OPTIONS "-Wno-unused-private-field")
foreach(variant IN ITEMS fixed control)
    if(variant STREQUAL "fixed")
        set(scheduler_source "${process_patched}")
    else()
        set(scheduler_source "${process_original}")
    endif()
    add_executable(mm3d_scheduler_${variant} EXCLUDE_FROM_ALL scheduler_contract.cpp "${scheduler_source}")
    target_compile_options(mm3d_scheduler_${variant} PRIVATE -O1 -ffp-model=strict -Wall -Wextra -Werror)
    target_link_libraries(mm3d_scheduler_${variant} PRIVATE mm3d_ctr_runtime)
    target_link_options(mm3d_scheduler_${variant} PRIVATE -Wl,-z,max-page-size=16384)
endforeach()
