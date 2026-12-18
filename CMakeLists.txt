cmake_minimum_required(VERSION 3.20)
# VERSION is the authoritative release identifier (including prerelease).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" AXON_VERSION LIMIT_COUNT 2)
if(NOT AXON_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)(-(alpha|beta|rc)\\.(0|[1-9][0-9]*))?$")
    message(FATAL_ERROR "VERSION must contain one version: X.Y.Z[-alpha.N|-beta.N|-rc.N]")
endif()
set(AXON_BASE_VERSION "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}.${CMAKE_MATCH_3}")
set(AXON_CHANNEL "${CMAKE_MATCH_5}")
if(NOT AXON_CHANNEL)
    set(AXON_CHANNEL "stable")
endif()
project(axon_runtime VERSION ${AXON_BASE_VERSION} LANGUAGES C CXX)
# The optional engine belongs to adapters/duckdb, never to this project.
foreach(obsolete AXON_DUCKDB_BUILD_FROM_SOURCE AXON_DUCKDB_BUILD_JOBS AXON_DUCKDB_SOURCE_DIR)
    if(DEFINED ${obsolete})
        message(FATAL_ERROR "${obsolete} is an adapter-only option. Use a fresh core build directory without DuckDB SDK flags; configure adapters/duckdb separately.")
    endif()
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
configure_file(cmake/axon_version.h.in generated/axon_version.h @ONLY)

option(AXON_STATIC_RUNTIME "Link MinGW runtime libraries statically for portable Windows packages" OFF)
if(AXON_STATIC_RUNTIME)
    if(NOT MINGW OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        message(FATAL_ERROR "AXON_STATIC_RUNTIME currently requires MinGW GCC on Windows")
    endif()
    add_link_options(-static -static-libgcc -static-libstdc++)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ── Platform detection ────────────────────────────────────────
if(WIN32)
    message(STATUS "Platform: Windows")
elseif(APPLE)
    message(STATUS "Platform: macOS")
elseif(UNIX)
    message(STATUS "Platform: Linux")
endif()

# ── Compiler flags ───────────────────────────────────────
# Suppress hnswlib size_t conversion warnings on MSVC
if(MSVC)
    add_compile_options(/wd4267 /wd4244 /wd4305)
endif()
if(MSVC)
    add_compile_options(
        /W3 /EHsc /MP
        /D_CRT_SECURE_NO_WARNINGS
        /DNOMINMAX
        /DWIN32_LEAN_AND_MEAN
        /wd4100 /wd4505
    )
elseif(CMAKE_CXX_COMPILER_ID MATCHES "AppleClang|Clang")
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
    if(APPLE)
        add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-stdlib=libc++>)
        add_link_options($<$<LINK_LANGUAGE:CXX>:-stdlib=libc++>)
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

# Keep warning checks active. Explicitly opt out only for toolchain diagnosis.
option(AXON_WARNINGS_AS_ERRORS "Treat enabled compiler warnings as errors" ON)
if(AXON_WARNINGS_AS_ERRORS)
    if(MSVC)
        add_compile_options(/WX)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-Werror)
    endif()
endif()

# ── Per-build-type optimization (GCC/Clang only) ─────────────
if(NOT MSVC)
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        add_compile_options(-O2)
    elseif(CMAKE_BUILD_TYPE STREQUAL "Debug")
        add_compile_options(-O0 -g)
    endif()
endif()

# ── Threading ─────────────────────────────────────────────────
find_package(Threads REQUIRED)
include(CTest)

# ── Core runtime (interface + header-only impls) ──────────────
add_library(axon_core INTERFACE)
target_include_directories(axon_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/include
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/src
)
target_link_libraries(axon_core INTERFACE Threads::Threads)
# Upstream headers retain their code and licenses. Their diagnostics should not
# suppress warnings in Axon's own translation units or our local ZIP reader.
target_include_directories(axon_core SYSTEM INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/hnswlib
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb
)
if(WIN32)
    # Required by both the CLI adapter and semantic_memory in interpreter tests.
    target_link_libraries(axon_core INTERFACE ws2_32)
    target_compile_definitions(axon_core INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

include("${CMAKE_CURRENT_LIST_DIR}/cmake/Http.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/Sqlite.cmake")

# ── axon CLI (the main executable) ───────────────────────────
add_executable(axon
    cli/main.cpp
    runtime/src/lexer.cpp
    runtime/src/axon_parser.cpp
        runtime/src/interpreter.cpp
    runtime/src/interop_process.cpp
    runtime/src/memory_store.cpp
    runtime/src/semantic_memory.cpp
    runtime/src/office_reader.cpp
    runtime/src/pdf_reader.cpp
    runtime/src/modules.cpp
)
# zlib sources (vendored for Windows compatibility)
set(ZLIB_SRCS
    third_party/zlib/adler32.c
    third_party/zlib/crc32.c
    third_party/zlib/inflate.c
    third_party/zlib/inffast.c
    third_party/zlib/inftrees.c
    third_party/zlib/zutil.c
)

target_sources(axon PRIVATE ${ZLIB_SRCS})
add_library(axon_rag STATIC runtime/src/rag_runtime.cpp)
target_link_libraries(axon_rag PUBLIC axon_core axon_http axon_sqlite)
target_link_libraries(axon PRIVATE axon_core axon_http axon_sql axon_rag)
target_include_directories(axon PRIVATE third_party/zlib "${CMAKE_CURRENT_BINARY_DIR}/generated")

# ── Test runner binary ────────────────────────────────────────
add_executable(axon_test_runtime tests/test_runtime.cpp)
target_link_libraries(axon_test_runtime PRIVATE axon_core)

# ── Interpreter test binary ───────────────────────────────────
add_executable(axon_test_interp
        tests/test_interpreter.cpp
    runtime/src/lexer.cpp
    runtime/src/axon_parser.cpp
        runtime/src/interpreter.cpp
    runtime/src/interop_process.cpp
    runtime/src/memory_store.cpp
    runtime/src/semantic_memory.cpp
    runtime/src/office_reader.cpp
    runtime/src/pdf_reader.cpp
    runtime/src/modules.cpp
)
target_sources(axon_test_interp PRIVATE ${ZLIB_SRCS})
target_link_libraries(axon_test_interp PRIVATE axon_core axon_http axon_sql axon_rag)
target_include_directories(axon_test_interp PRIVATE third_party/zlib)

# ── Automated tests: external Python, no Ollama or public network ─────
if(BUILD_TESTING)
    find_package(Python3 3.9 COMPONENTS Interpreter REQUIRED)
    add_executable(axon_test_python tests/test_python.cpp runtime/src/interop_process.cpp runtime/src/document_io.cpp)
    target_include_directories(axon_test_python PRIVATE runtime/include runtime/interfaces)
    target_link_libraries(axon_test_python PRIVATE axon_core)
    add_test(NAME python.syntax_errors COMMAND ${CMAKE_COMMAND}
        "-DAXON_EXE=$<TARGET_FILE:axon>" "-DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
        "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/python syntax cases"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_python_errors.cmake")
    set_tests_properties(python.syntax_errors PROPERTIES TIMEOUT 30)
    add_test(NAME python.deadline COMMAND ${CMAKE_COMMAND} -E env "AXON_PYTHON=${Python3_EXECUTABLE}"
        ${CMAKE_COMMAND} "-DAXON_EXE=$<TARGET_FILE:axon>" "-DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_python_timeout.cmake")
    set_tests_properties(python.deadline PROPERTIES TIMEOUT 15)
    add_test(NAME python.process COMMAND axon_test_python)
    set_tests_properties(python.process PROPERTIES ENVIRONMENT "AXON_PYTHON=${Python3_EXECUTABLE}" TIMEOUT 45)
    add_test(NAME python.line_endings COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_python_line_endings.py"
            --axon $<TARGET_FILE:axon>)
    set_tests_properties(python.line_endings PROPERTIES TIMEOUT 180)
    foreach(python_example python_interop interop_parallel)
        add_test(NAME python.${python_example} COMMAND ${CMAKE_COMMAND} -E env "AXON_PYTHON=${Python3_EXECUTABLE}"
            $<TARGET_FILE:axon> run "${CMAKE_CURRENT_SOURCE_DIR}/examples/validation/${python_example}.axon")
        set_tests_properties(python.${python_example} PROPERTIES TIMEOUT 45)
    endforeach()
    add_test(NAME beta.integration COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_beta_acceptance.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(beta.integration PROPERTIES TIMEOUT 45)
    add_test(NAME provider.attributes COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_model_providers.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(provider.attributes PROPERTIES TIMEOUT 90)
    add_test(NAME database.declarations COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_database_declarations.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(database.declarations PROPERTIES TIMEOUT 120)
    add_test(NAME release.metadata COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_release_metadata.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(release.metadata PROPERTIES TIMEOUT 15)
    add_executable(axon_test_sql tests/test_sql.cpp)
    target_link_libraries(axon_test_sql PRIVATE axon_sql)
    set(AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE "" CACHE FILEPATH "Separately installed external DuckDB adapter for integration tests")
    if(AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE)
        add_executable(axon_test_duckdb tests/test_duckdb.cpp)
        target_link_libraries(axon_test_duckdb PRIVATE axon_sql)
        add_test(NAME db.duckdb COMMAND "${CMAKE_COMMAND}" -E env "AXON_DUCKDB_ADAPTER=${AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE}" $<TARGET_FILE:axon_test_duckdb>)
        set_tests_properties(db.duckdb PROPERTIES TIMEOUT 60)
    endif()
    # Protocol fault injection is test-only and does not require DuckDB or Python.
    add_executable(axon_fake_data_adapter tests/fake_data_adapter.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_fake_data_adapter PRIVATE axon_core)
    add_executable(axon_test_external_data tests/test_external_data.cpp)
    target_link_libraries(axon_test_external_data PRIVATE axon_sql)
    if(WIN32)
        target_link_libraries(axon_fake_data_adapter PRIVATE shell32)
        target_link_libraries(axon_test_external_data PRIVATE shell32)
    endif()
    add_test(NAME db.external_transport COMMAND axon_test_external_data $<TARGET_FILE:axon_fake_data_adapter>)
    set_tests_properties(db.external_transport PROPERTIES TIMEOUT 40)
    set(AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE "" CACHE FILEPATH "External PostgreSQL adapter for real service acceptance")
    set(AXON_POSTGRESQL_TEST_CONFIG "" CACHE FILEPATH "JSON connection configuration for the user's test database")
    set(AXON_POSTGRESQL_SERVER_BIN "" CACHE PATH "Optional PostgreSQL initdb/postgres/pg_ctl tools for an isolated TLS fixture")
    if(AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE)
        add_executable(axon_test_postgresql tests/test_postgresql.cpp)
        target_link_libraries(axon_test_postgresql PRIVATE axon_sql)
    endif()
    if(AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE AND AXON_POSTGRESQL_SERVER_BIN)
        add_test(NAME postgresql.managed COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_postgresql_fixture.py" --server-bin "${AXON_POSTGRESQL_SERVER_BIN}" --tls --
            "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_postgresql_acceptance.py"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE}"
            --config "{config}" --cpp-tests $<TARGET_FILE:axon_test_postgresql> --scram-checks)
        # Regression: an unrelated application's stale OpenSSL configuration must
        # not control the disposable fixture's generated certificate.
        set_tests_properties(postgresql.managed PROPERTIES TIMEOUT 150
            ENVIRONMENT "OPENSSL_CONF=${CMAKE_CURRENT_BINARY_DIR}/postgresql-fixture-deliberately-missing/openssl.cnf")
    endif()
    if(AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE AND AXON_POSTGRESQL_TEST_CONFIG)
        add_test(NAME db.postgresql COMMAND "${CMAKE_COMMAND}" -E env
            "AXON_POSTGRESQL_ADAPTER=${AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE}"
            "AXON_POSTGRESQL_TEST_CONFIG=${AXON_POSTGRESQL_TEST_CONFIG}" $<TARGET_FILE:axon_test_postgresql>)
        set_tests_properties(db.postgresql PROPERTIES TIMEOUT 60)
        add_test(NAME cli.postgresql COMMAND "${CMAKE_COMMAND}" -E env
            "AXON_POSTGRESQL_ADAPTER=${AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE}"
            "${CMAKE_COMMAND}" "-DAXON_EXE=$<TARGET_FILE:axon>" "-DEXIT_EXE=$<TARGET_FILE:axon_test_exit>"
            "-DTEST_CASE=postgresql" "-DPG_CONFIG=${AXON_POSTGRESQL_TEST_CONFIG}"
            "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/cli-cases"
            "-DVALIDATION_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/validation"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.cmake")
        set_tests_properties(cli.postgresql PROPERTIES TIMEOUT 60)
    endif()
    set(AXON_MONGODB_ADAPTER_TEST_EXECUTABLE "" CACHE FILEPATH "Independent MongoDB adapter for real service acceptance")
    set(AXON_MONGODB_SERVER_EXECUTABLE "" CACHE FILEPATH "Optional mongod for an owned SCRAM/TLS fixture")
    set(AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE "" CACHE FILEPATH "Test-only SDK helper from the independent adapter build")
    if(AXON_MONGODB_ADAPTER_TEST_EXECUTABLE AND AXON_MONGODB_SERVER_EXECUTABLE AND AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE)
        add_test(NAME mongodb.fixture_certificates COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mongodb_fixture_tls.py")
        set_tests_properties(mongodb.fixture_certificates PROPERTIES TIMEOUT 90)
        add_test(NAME mongodb.managed COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mongodb_fixture.py"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}" --tls)
        set_tests_properties(mongodb.managed PROPERTIES TIMEOUT 240)
        add_test(NAME mongodb.managed_ip COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mongodb_fixture.py"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}" --tls --tls-ip)
        set_tests_properties(mongodb.managed_ip PROPERTIES TIMEOUT 240)
        add_test(NAME mongodb.transactions COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mongodb_fixture.py"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}" --tls --replica-set)
        set_tests_properties(mongodb.transactions PROPERTIES TIMEOUT 300)
        add_test(NAME mongodb.bulk COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mongodb_fixture.py"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}" --tls --bulk-only)
        set_tests_properties(mongodb.bulk PROPERTIES TIMEOUT 240)
        add_test(NAME mongodb.bulk_transactions COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_mongodb_fixture.py"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}"
            --axon $<TARGET_FILE:axon> --adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}" --tls --replica-set --bulk-only)
        set_tests_properties(mongodb.bulk_transactions PROPERTIES TIMEOUT 300)
    endif()
    # Opt-in acceptance composes real external resources; normal core builds stay independent.
    if(AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE AND AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE
       AND AXON_POSTGRESQL_SERVER_BIN AND AXON_MONGODB_ADAPTER_TEST_EXECUTABLE
       AND AXON_MONGODB_SERVER_EXECUTABLE AND AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE)
        add_test(NAME data.layer COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_data_layer_fixture.py"
            --axon $<TARGET_FILE:axon>
            --duckdb-adapter "${AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE}"
            --postgresql-adapter "${AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE}"
            --postgresql-server-bin "${AXON_POSTGRESQL_SERVER_BIN}"
            --mongodb-adapter "${AXON_MONGODB_ADAPTER_TEST_EXECUTABLE}"
            --mongod "${AXON_MONGODB_SERVER_EXECUTABLE}"
            --admin-helper "${AXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE}")
        set_tests_properties(data.layer PROPERTIES TIMEOUT 360)
    endif()
    add_test(NAME sql.native COMMAND axon_test_sql)
    set_tests_properties(sql.native PROPERTIES TIMEOUT 30)
    foreach(case_name registry_type alias_type empty_alias missing_driver missing_database legacy_flat_config option_type unsupported_driver
            duplicate_declaration duplicate_alias duplicate_option missing_assignment)
        add_test(NAME flow.database.${case_name}
            COMMAND ${CMAKE_COMMAND}
                "-DAXON_EXE=$<TARGET_FILE:axon>"
                "-DTEST_CASE=${case_name}"
                "-DVALIDATION_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/validation"
                "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/flow-database-cases"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_flow_database.cmake")
        set_tests_properties(flow.database.${case_name} PROPERTIES TIMEOUT 25)
    endforeach()
    find_package(OpenSSL REQUIRED)
    add_executable(axon_test_http tests/test_http.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_test_http PRIVATE axon_core axon_http OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(axon_test_http PRIVATE AXON_HTTP_TEST_TLS)
    add_executable(axon_test_embedding tests/test_embedding_client.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_test_embedding PRIVATE axon_core axon_http OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(axon_test_embedding PRIVATE AXON_HTTP_TEST_TLS)
    add_test(NAME embedding.transport COMMAND axon_test_embedding)
    set_tests_properties(embedding.transport PROPERTIES TIMEOUT 40)
    add_executable(axon_test_model_tls tests/test_model_tls.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_test_model_tls PRIVATE axon_core axon_http OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(axon_test_model_tls PRIVATE AXON_HTTP_TEST_TLS)
    add_test(NAME provider.tls COMMAND axon_test_model_tls)
    set_tests_properties(provider.tls PROPERTIES TIMEOUT 40)
    add_test(NAME http.transport COMMAND axon_test_http "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/http")
    set_tests_properties(http.transport PROPERTIES TIMEOUT 30)
    add_test(NAME pdf.progress COMMAND ${CMAKE_COMMAND}
        "-DAXON_EXE=$<TARGET_FILE:axon>"
        "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/pdf-regression"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_pdf_progress.cmake")
    set_tests_properties(pdf.progress PROPERTIES TIMEOUT 50)
    add_test(NAME rag.integration COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_rag_acceptance.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(rag.integration PROPERTIES TIMEOUT 180)
    add_test(NAME embedding.clients COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/run_embedding_clients.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(embedding.clients PROPERTIES TIMEOUT 120)
    add_executable(axon_test_provider tests/test_provider.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_test_provider PRIVATE axon_core axon_http)
    add_test(NAME provider.transport COMMAND axon_test_provider)
    set_tests_properties(provider.transport PROPERTIES TIMEOUT 15)
    add_test(NAME runtime COMMAND axon_test_runtime)
    add_test(NAME interpreter COMMAND axon_test_interp)
    add_executable(axon_test_documents tests/test_documents.cpp runtime/src/document_io.cpp)
    target_link_libraries(axon_test_documents PRIVATE axon_core)
    add_test(NAME io.write_failure COMMAND ${Python3_EXECUTABLE}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_write_status.py" --axon $<TARGET_FILE:axon>)
    set_tests_properties(io.write_failure PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
    add_test(NAME documents.integrity COMMAND axon_test_documents)
    set_tests_properties(documents.integrity PROPERTIES TIMEOUT 15)
    add_executable(axon_test_exit tests/test_exit.cpp)
    foreach(case_name suites missing_suite failing_suite smoke flows
            import_lex_error import_parse_error missing_import private_import
            nested_import duplicate_import circular_import unsupported_hash
            uncaught_raise function_raise caught_raise division_zero logical_short_circuit dictionary_presence dictionary_argument_error native_data_arguments csv_argument_error json_argument_error data_format_integrity json_format_error csv_format_error file_write_status embedding_profiles rag_profiles
            task_contract http_invalid_url function_arity imported_function_arity flow_timeout provider_missing parallel parallel_failure sqlite sqlite_extended sqlite_lifecycle flow_database external_data_errors postgresql_config mongodb_config)
        add_test(NAME cli.${case_name}
            COMMAND ${CMAKE_COMMAND}
                "-DAXON_EXE=$<TARGET_FILE:axon>"
                "-DEXIT_EXE=$<TARGET_FILE:axon_test_exit>"
                "-DTEST_CASE=${case_name}"
                "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/cli-cases"
                "-DVALIDATION_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/validation"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.cmake")
        set_tests_properties(cli.${case_name} PROPERTIES TIMEOUT 20)
    endforeach()
    if(AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE)
        add_test(NAME cli.duckdb COMMAND "${CMAKE_COMMAND}" -E env "AXON_DUCKDB_ADAPTER=${AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE}"
            "${CMAKE_COMMAND}" "-DAXON_EXE=$<TARGET_FILE:axon>" "-DEXIT_EXE=$<TARGET_FILE:axon_test_exit>" "-DTEST_CASE=duckdb"
            "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/cli-cases"
            "-DVALIDATION_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples/validation"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.cmake")
        set_tests_properties(cli.duckdb PROPERTIES TIMEOUT 60)
    endif()
    set_tests_properties(runtime interpreter PROPERTIES TIMEOUT 30)
    add_test(NAME docs.examples
        COMMAND ${CMAKE_COMMAND}
            "-DAXON_EXE=$<TARGET_FILE:axon>"
            "-DSOURCE_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/docs-cases"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_docs.cmake")
    set_tests_properties(docs.examples PROPERTIES TIMEOUT 180)
endif()

# ── Windows: fix output directories ──────────────────────────
if(WIN32)
    foreach(target axon axon_test_runtime axon_test_interp)
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY         ${CMAKE_BINARY_DIR}
            RUNTIME_OUTPUT_DIRECTORY_DEBUG   ${CMAKE_BINARY_DIR}
            RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}
        )
    endforeach()
endif()

# Developer install remains available; public archives use axon_portable instead.
install(TARGETS axon axon_test_runtime axon_test_interp DESTINATION bin)
install(DIRECTORY runtime/include/ runtime/interfaces/ DESTINATION include/axon)
install(FILES LICENSE VERSION THIRD_PARTY_NOTICES.md DESTINATION share/axon)
install(DIRECTORY licenses/ DESTINATION share/axon/licenses)
install(FILES docs/LANGUAGE.md docs/MODULES.md docs/EXECUTION_CONTROL.md docs/PARALLEL.md docs/DATABASES.md docs/POSTGRESQL.md docs/EXTERNAL_SERVICES.md DESTINATION share/axon/docs)
install(DIRECTORY examples/ DESTINATION share/axon/examples)
# Portable packages use a curated payload and validate the extracted archive.
include(cmake/Portable.cmake)

# ── Optional system tools detection ─────────────────────────
# These are runtime dependencies — Axon works without them
# but specific features require them to be installed.

# Tesseract OCR
find_program(TESSERACT_EXE NAMES tesseract)
if(TESSERACT_EXE)
    execute_process(
        COMMAND ${TESSERACT_EXE} --version
        OUTPUT_VARIABLE TESSERACT_VERSION_OUT
        ERROR_VARIABLE  TESSERACT_VERSION_ERR
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE
    )
    string(REGEX MATCH "[0-9]+\.[0-9]+\.[0-9]+"
           TESSERACT_VERSION "${TESSERACT_VERSION_ERR}${TESSERACT_VERSION_OUT}")
    set(AXON_HAS_TESSERACT TRUE)
else()
    set(AXON_HAS_TESSERACT FALSE)
endif()

# Ollama
find_program(OLLAMA_EXE NAMES ollama)
if(OLLAMA_EXE)
    set(AXON_HAS_OLLAMA TRUE)
else()
    set(AXON_HAS_OLLAMA FALSE)
endif()

# Git (for FetchContent / future use)
find_program(GIT_EXE NAMES git)
if(GIT_EXE)
    set(AXON_HAS_GIT TRUE)
else()
    set(AXON_HAS_GIT FALSE)
endif()

# Pass detected tools to C++ as compile definitions
if(AXON_HAS_TESSERACT)
    target_compile_definitions(axon PRIVATE AXON_HAS_TESSERACT=1)
    if(TARGET axon_test_runtime)
        target_compile_definitions(axon_test_runtime PRIVATE AXON_HAS_TESSERACT=1)
    endif()
    if(TARGET axon_test_interp)
        target_compile_definitions(axon_test_interp PRIVATE AXON_HAS_TESSERACT=1)
    endif()
endif()

# ── Summary ───────────────────────────────────────────────────
message(STATUS "")
message(STATUS "  Axon Runtime v${AXON_VERSION}")
message(STATUS "  C++ standard  : C++${CMAKE_CXX_STANDARD}")
message(STATUS "  Compiler      : ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "  Build type    : ${CMAKE_BUILD_TYPE}")
message(STATUS "")
message(STATUS "  Executables   : axon + axon_test_runtime + axon_test_interp")
message(STATUS "")
message(STATUS "  Optional tools:")
if(AXON_HAS_TESSERACT)
message(STATUS "    Tesseract OCR : FOUND v${TESSERACT_VERSION}  (ocr-> enabled)")
else()
message(STATUS "    Tesseract OCR : NOT FOUND — ocr->read() will show install instructions")
message(STATUS "                    Windows: winget install UB-Mannheim.TesseractOCR")
message(STATUS "                    Linux:   sudo apt install tesseract-ocr")
message(STATUS "                    macOS:   brew install tesseract")
endif()
if(AXON_HAS_OLLAMA)
message(STATUS "    Ollama        : FOUND  (local LLM enabled)")
else()
message(STATUS "    Ollama        : NOT FOUND — https://ollama.com")
endif()
message(STATUS "")
message(STATUS "  Build         : cmake --build build --config Release")
message(STATUS "  Package       : bash scripts/package.sh [CMake configure flags...]")
message(STATUS "  Release guide : docs/RELEASING.md")
message(STATUS "")
