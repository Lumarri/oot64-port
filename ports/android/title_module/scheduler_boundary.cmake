# Preserve the pinned checkout. Compile a guarded build-directory copy instead.
set(process_original "${title_host}/oot3d_native_a32_process.cpp")
file(SHA256 "${process_original}" process_sha256)
if(NOT process_sha256 STREQUAL "138aee0223c1c2c24104f3d6ef3b300e4ed93935a9e553fabedf20966195ab47")
    message(FATAL_ERROR "Scheduler boundary fix requires the audited pinned process source")
endif()
file(READ "${process_original}" process_source)
set(selection_boundary "            SelectReadyThread();\n            continue;")
string(REPLACE "${selection_boundary}" "@MM3D_YIELD_SITE@" marked_process_source "${process_source}")
string(REGEX MATCHALL "@MM3D_YIELD_SITE@" selection_sites "${marked_process_source}")
list(LENGTH selection_sites selection_count)
if(NOT selection_count EQUAL 2)
    message(FATAL_ERROR "Unexpected scheduler continuation sites")
endif()
string(REPLACE "${selection_boundary}"
    "            // Preserve a pending yield across the caller's transition limit.\n            // Selecting now would consume it without executing the selected thread.\n            if (transitions + 1U == maxHostTransitions) return result;\n${selection_boundary}"
    process_source "${process_source}")
set(process_patched "${CMAKE_CURRENT_BINARY_DIR}/scheduler/oot3d_native_a32_process.cpp")
file(CONFIGURE OUTPUT "${process_patched}" CONTENT "${process_source}" @ONLY)
