# Isolated dependency project: upstream options/flags do not change Axon's build.
include(ExternalProject)
set(AXON_DUCKDB_SOURCE_DIR "" CACHE PATH "Verified DuckDB 2.0.1 source tree (optional offline override)")
set(AXON_DUCKDB_BUILD_JOBS "2" CACHE STRING "Parallel jobs inside the DuckDB dependency build")
if(NOT AXON_DUCKDB_BUILD_JOBS MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "AXON_DUCKDB_BUILD_JOBS must be a positive integer")
endif()
set(_duckdb_native "${CMAKE_BINARY_DIR}/duckdb-native")
set(_duckdb_libdir "${_duckdb_native}/lib")
if(AXON_DUCKDB_SOURCE_DIR)
    set(_duckdb_source "${AXON_DUCKDB_SOURCE_DIR}")
    set(_duckdb_download DOWNLOAD_COMMAND "")
else()
    set(_duckdb_source "${CMAKE_BINARY_DIR}/_deps/axon_duckdb_source-src/duckdb-2.0.1")
    set(_duckdb_download
        URL "https://codeload.github.com/duckdb/duckdb/tar.gz/refs/tags/v${AXON_DUCKDB_VERSION}"
        URL_HASH SHA256=1deae9d4917bd069c46c25c6ddbe51a2ef06cc7c12e6a10132af4fa0fb834a14
        TLS_VERIFY ON TIMEOUT 240 INACTIVITY_TIMEOUT 30
        DOWNLOAD_NO_EXTRACT TRUE DOWNLOAD_NAME duckdb-v2.0.1.tar.gz)
endif()
set(_duckdb_cache "${CMAKE_CURRENT_BINARY_DIR}/DuckdbNativeOptions.cmake")
# Bracket arguments preserve native Windows paths and extension list separators.
set(_duckdb_cache_content "
set(CMAKE_CXX_STANDARD 17 CACHE STRING \"\" FORCE)
set(CMAKE_BUILD_TYPE Release CACHE STRING \"\" FORCE)
set(CMAKE_C_COMPILER [==[${CMAKE_C_COMPILER}]==] CACHE FILEPATH \"\" FORCE)
set(CMAKE_CXX_COMPILER [==[${CMAKE_CXX_COMPILER}]==] CACHE FILEPATH \"\" FORCE)
set(CMAKE_MAKE_PROGRAM [==[${CMAKE_MAKE_PROGRAM}]==] CACHE FILEPATH \"\" FORCE)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY [==[${_duckdb_libdir}]==] CACHE PATH \"\" FORCE)
set(CMAKE_C_FLAGS_RELEASE \"-O2 -DNDEBUG -Werror\" CACHE STRING \"\" FORCE)
set(CMAKE_CXX_FLAGS_RELEASE \"-O2 -DNDEBUG -Werror\" CACHE STRING \"\" FORCE)
set(OVERRIDE_GIT_DESCRIBE v${AXON_DUCKDB_VERSION} CACHE STRING \"\" FORCE)
set(BUILD_SHELL OFF CACHE BOOL \"\" FORCE)
set(BUILD_UNITTESTS OFF CACHE BOOL \"\" FORCE)
set(BUILD_BENCHMARKS OFF CACHE BOOL \"\" FORCE)
set(BUILD_COMPLETE_EXTENSION_SET OFF CACHE BOOL \"\" FORCE)
set(BUILD_EXTENSIONS \"core_functions;json;parquet\" CACHE STRING \"\" FORCE)
set(STATICALLY_LINK_EXTENSIONS none CACHE STRING \"\" FORCE)
set(DUCKDB_CAPABILITIES none CACHE STRING \"\" FORCE)
set(ENABLE_EXTENSION_LOAD OFF CACHE BOOL \"\" FORCE)
set(ENABLE_BUILTIN_HTTPLIB OFF CACHE BOOL \"\" FORCE)
set(ENABLE_SANITIZER OFF CACHE BOOL \"\" FORCE)
set(ENABLE_UBSAN OFF CACHE BOOL \"\" FORCE)
set(NATIVE_LTO_STATIC_LIBRARIES OFF CACHE BOOL \"\" FORCE)
")
if(Python3_EXECUTABLE)
    string(APPEND _duckdb_cache_content "set(Python3_EXECUTABLE [==[${Python3_EXECUTABLE}]==] CACHE FILEPATH \"\" FORCE)\n")
endif()
# Preserve the options file timestamp when configuration content is unchanged.
set(_duckdb_cached_content "")
if(EXISTS "${_duckdb_cache}")
    file(READ "${_duckdb_cache}" _duckdb_cached_content)
endif()
if(NOT _duckdb_cached_content STREQUAL _duckdb_cache_content)
    # Preserve literal paths and LF bytes on Windows; unchanged options keep mtime.
    # CONFIGURE terminates its template line, so remove the substitution's last LF.
    string(REGEX REPLACE "\n$" "" _duckdb_options_body "${_duckdb_cache_content}")
    file(CONFIGURE OUTPUT "${_duckdb_cache}" CONTENT "@_duckdb_options_body@"
        @ONLY NEWLINE_STYLE LF)
endif()
set(_duckdb_outputs)
foreach(_duckdb_lib duckdb_static core_functions_extension parquet_extension json_extension)
    list(APPEND _duckdb_outputs "${_duckdb_libdir}/lib${_duckdb_lib}.a")
endforeach()
# CMake validates imported include paths at generation time, before downloading.
file(MAKE_DIRECTORY "${_duckdb_native}/include")
ExternalProject_Add(axon_duckdb_native
    PREFIX "${CMAKE_BINARY_DIR}/_deps/axon_duckdb_native"
    SOURCE_DIR "${_duckdb_source}"
    BINARY_DIR "${_duckdb_native}"
    ${_duckdb_download}
    PATCH_COMMAND ""
    CONFIGURE_COMMAND "${CMAKE_COMMAND}" -E env
        "DUCKDB_COMMIT=8d78114e90a53823803660bf821f6073ac87da8c"
        "${CMAKE_COMMAND}" -S <SOURCE_DIR> -B <BINARY_DIR>
        -G "${CMAKE_GENERATOR}" -C "${_duckdb_cache}"
    BUILD_COMMAND "${CMAKE_COMMAND}" -E env "MAKEFLAGS="
        "${CMAKE_COMMAND}" --build <BINARY_DIR> --config Release
        --target duckdb_static core_functions_extension parquet_extension json_extension
        --parallel "${AXON_DUCKDB_BUILD_JOBS}"
    INSTALL_COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        <SOURCE_DIR>/src/include/duckdb.h <SOURCE_DIR>/src/include/duckdb_static_extension.h
        "${_duckdb_native}/include"
    BUILD_BYPRODUCTS ${_duckdb_outputs}
    EXCLUDE_FROM_ALL TRUE
    STEP_TARGETS configure)
if(NOT AXON_DUCKDB_SOURCE_DIR)
    ExternalProject_Add_Step(axon_duckdb_native extract_source
        INDEPENDENT TRUE
        COMMAND "${CMAKE_COMMAND}"
            "-DARCHIVE=<DOWNLOAD_DIR>/duckdb-v2.0.1.tar.gz"
            "-DDESTINATION=${CMAKE_BINARY_DIR}/_deps/axon_duckdb_source-src"
            -P "${CMAKE_CURRENT_LIST_DIR}/ExtractDuckdbSource.cmake"
        DEPENDEES download DEPENDERS patch)
endif()
# File dependency makes edits to the reviewed patch rerun before configuration.
ExternalProject_Add_Step(axon_duckdb_native compatibility_patch
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=<SOURCE_DIR>"
        -P "${CMAKE_CURRENT_LIST_DIR}/PatchDuckdbSource.cmake"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/PatchDuckdbSource.cmake"
    DEPENDEES patch DEPENDERS configure)
ExternalProject_Add_Step(axon_duckdb_native native_options
    COMMAND "${CMAKE_COMMAND}" -E true
    DEPENDS "${_duckdb_cache}"
    DEPENDEES download DEPENDERS configure)
add_library(axon_duckdb INTERFACE)
add_dependencies(axon_duckdb axon_duckdb_native)
target_include_directories(axon_duckdb SYSTEM INTERFACE "${_duckdb_native}/include")
target_compile_definitions(axon_duckdb INTERFACE DUCKDB_STATIC_BUILD DUCKDB_API_ALLOW_DEPRECATED=0)
if(NOT APPLE)
    target_link_libraries(axon_duckdb INTERFACE "-Wl,--start-group")
endif()
target_link_libraries(axon_duckdb INTERFACE ${_duckdb_outputs})
if(NOT APPLE)
    target_link_libraries(axon_duckdb INTERFACE "-Wl,--end-group")
endif()
target_link_libraries(axon_duckdb INTERFACE Threads::Threads ${CMAKE_DL_LIBS})
if(WIN32)
    target_link_libraries(axon_duckdb INTERFACE ws2_32 bcrypt crypt32 userenv advapi32 rstrtmgr shell32 ole32)
elseif(UNIX)
    target_link_libraries(axon_duckdb INTERFACE m)
endif()
message(STATUS "DuckDB: ${AXON_DUCKDB_VERSION} source build with ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} (Release dependency, ${AXON_DUCKDB_BUILD_JOBS} jobs)")

set(AXON_DUCKDB_INTERNAL_INCLUDE "${_duckdb_source}/src/include")

# Retain the verified archive as the regression fixture for the automatic source path.
if(NOT AXON_DUCKDB_SOURCE_DIR)
    ExternalProject_Get_Property(axon_duckdb_native DOWNLOAD_DIR)
    set(AXON_DUCKDB_SOURCE_ARCHIVE "${DOWNLOAD_DIR}/duckdb-v2.0.1.tar.gz")
endif()
