cmake_minimum_required(VERSION 3.20)
foreach(required ARCHIVE DESTINATION)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "Missing ${required}")
    endif()
endforeach()
# Test data contains symlinks, which Windows cannot always create without extra
# privileges. Extract only the pinned source/build inputs; no test data is used.
file(MAKE_DIRECTORY "${DESTINATION}")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${DESTINATION}"
    PATTERNS
        "duckdb-2.0.1/CMakeLists.txt"
        "duckdb-2.0.1/DuckDBConfig.cmake.in"
        "duckdb-2.0.1/DuckDBConfigVersion.cmake.in"
        "duckdb-2.0.1/LICENSE"
        "duckdb-2.0.1/README.md"
        "duckdb-2.0.1/src/*"
        "duckdb-2.0.1/third_party/*"
        "duckdb-2.0.1/extension/*"
        "duckdb-2.0.1/scripts/*"
        "duckdb-2.0.1/tools/*"
        "duckdb-2.0.1/api_spec/*"
        "duckdb-2.0.1/.github/config/*")
if(NOT EXISTS "${DESTINATION}/duckdb-2.0.1/src/include/duckdb.h")
    message(FATAL_ERROR "Pinned DuckDB source extraction is incomplete")
endif()
