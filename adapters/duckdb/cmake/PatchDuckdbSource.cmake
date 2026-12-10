cmake_minimum_required(VERSION 3.20)

# Reviewed compatibility fixes for the pinned DuckDB 2.0.1 source (MIT).
# Keep source whitespace inside escaped quoted strings: editor indentation and
# script CRLF/LF changes must not alter the bytes used for matching or hashing.
if(NOT DEFINED SOURCE_DIR OR SOURCE_DIR STREQUAL "")
    message(FATAL_ERROR "SOURCE_DIR is required")
endif()
set(validity_header "${SOURCE_DIR}/src/include/duckdb/common/types/validity_mask.hpp")
set(helper_header "${SOURCE_DIR}/src/include/duckdb/common/helper.hpp")
set(validity_original "1bc2cdb1fca6264a931dc33ea9739bad3843bd8c05bac1d4f8b964ce40659d87")
set(validity_expected "32c45ca027babe7bfdcd4188bce5509654d294fb3b7565dfcfdbe9b0cde67f12")
set(validity_partial "924f043614e64cf54d218fef36d1d6d7fc1bcc04264059195d8e64399ee9c8a6")
set(helper_original "fcbaf8e10f0f4b091b33ef03e01859d0c6a7c42ea524fdc3ab4057e19deae000")
set(helper_expected "6c3eb7da3d351319a6b92cf386bf3d4f730345852dc54837b54f1bff1e6d3c90")

foreach(kind validity helper)
    file(SHA256 "${${kind}_header}" ${kind}_input_digest)
    file(READ "${${kind}_header}" ${kind}_content)
endforeach()

string(CONCAT old_0
    "return (count + (BITS_PER_VALUE - 1)) / BITS_PER_VALUE;"
)
string(CONCAT new_0
    "return count / BITS_PER_VALUE + (count % BITS_PER_VALUE != 0);"
)

string(CONCAT old_1
    "\t\tif (count == 0) {\n"
    "\t\t\treturn;\n"
    "\t\t}\n"
    "\t\tauto last_entry_index = ValidityBuffer::EntryCount(count) - 1;\n"
    "\t\tfor (idx_t i = 0; i < last_entry_index; i++) {\n"
    "\t\t\tvalidity_mask[i] = ValidityBuffer::MAX_ENTRY;\n"
    "\t\t}\n"
    "\t\tauto last_entry_bits = count % BITS_PER_VALUE;\n"
    "\t\tvalidity_mask[last_entry_index] |= (last_entry_bits == 0)\n"
    "\t\t                                       ? ValidityBuffer::MAX_ENTRY\n"
    "\t\t                                       : ~static_cast<V>(ValidityBuffer::MAX_ENTRY << (last_entry_bits));"
)
string(CONCAT new_1
    "\t\tconst auto full_entries = count / BITS_PER_VALUE;\n"
    "\t\tfor (idx_t i = 0; i < full_entries; i++) {\n"
    "\t\t\tvalidity_mask[i] = ValidityBuffer::MAX_ENTRY;\n"
    "\t\t}\n"
    "\t\tconst auto tail_bits = count % BITS_PER_VALUE;\n"
    "\t\tif (tail_bits != 0) {\n"
    "\t\t\tvalidity_mask[full_entries] |= static_cast<V>(~static_cast<V>(ValidityBuffer::MAX_ENTRY << tail_bits));\n"
    "\t\t}"
)

string(CONCAT old_2
    "template<typename T>\n"
    "using reference = std::reference_wrapper<T>;"
)
string(CONCAT new_2
    "// C++17 reference_wrapper's legacy callable-base introspection requires complete\n"
    "// types. DuckDB stores references to forward declarations; keep this pointer-only\n"
    "// wrapper independent of T's definition, with callable checks deferred until use.\n"
    "template <typename T>\n"
    "class incomplete_reference_wrapper {\n"
    "public:\n"
    "\tusing type = T;\n"
    "\tincomplete_reference_wrapper(T &value) noexcept : ptr(std::addressof(value)) {\n"
    "\t}\n"
    "\tincomplete_reference_wrapper(T &&) = delete;\n"
    "\ttemplate <typename U, typename std::enable_if<std::is_convertible<U *, T *>::value, int>::type = 0>\n"
    "\tincomplete_reference_wrapper(std::reference_wrapper<U> value) noexcept : ptr(std::addressof(value.get())) {\n"
    "\t}\n"
    "\ttemplate <typename U, typename std::enable_if<std::is_convertible<U *, T *>::value, int>::type = 0>\n"
    "\tincomplete_reference_wrapper(const incomplete_reference_wrapper<U> &value) noexcept : ptr(std::addressof(value.get())) {\n"
    "\t}\n"
    "\toperator T &() const noexcept {\n"
    "\t\treturn *ptr;\n"
    "\t}\n"
    "\tT &get() const noexcept {\n"
    "\t\treturn *ptr;\n"
    "\t}\n"
    "\ttemplate <typename... ARGS>\n"
    "\tdecltype(auto) operator()(ARGS &&...args) const {\n"
    "\t\treturn std::invoke(get(), std::forward<ARGS>(args)...);\n"
    "\t}\n"
    "private:\n"
    "\tT *ptr;\n"
    "};\n"
    "\n"
    "template<typename T>\n"
    "using reference = incomplete_reference_wrapper<T>;"
)

string(CONCAT old_3
    "using const_reference = std::reference_wrapper<const T>;"
)
string(CONCAT new_3
    "using const_reference = incomplete_reference_wrapper<const T>;"
)

string(CONCAT old_4
    "#include <type_traits>"
)
string(CONCAT new_4
    "#include <type_traits>\n"
    "#include <functional>\n"
    "#include <memory>\n"
    "#include <utility>"
)

# The previous script could replace EntryCount and then fail before replacing
# SetAllValid. Recover only that exact reviewed state, never arbitrary edits.
if(validity_input_digest STREQUAL validity_partial)
    string(REPLACE "${new_0}" "${old_0}" validity_content "${validity_content}")
    string(SHA256 recovered_digest "${validity_content}")
    if(NOT recovered_digest STREQUAL validity_original)
        message(FATAL_ERROR "Failed to recover the recognized DuckDB partial header")
    endif()
    message(STATUS "DuckDB: recovering the recognized partial compatibility patch")
elseif(NOT validity_input_digest STREQUAL validity_original AND
       NOT validity_input_digest STREQUAL validity_expected)
    message(FATAL_ERROR "Unexpected DuckDB validity header SHA256: ${validity_input_digest}; review the pinned source")
endif()
if(NOT helper_input_digest STREQUAL helper_original AND
   NOT helper_input_digest STREQUAL helper_expected)
    message(FATAL_ERROR "Unexpected DuckDB helper header SHA256: ${helper_input_digest}; review the pinned source")
endif()

if(NOT validity_input_digest STREQUAL validity_expected)
    string(REPLACE "${old_0}" "${new_0}" validity_content "${validity_content}")
    string(REPLACE "${old_1}" "${new_1}" validity_content "${validity_content}")
endif()
if(NOT helper_input_digest STREQUAL helper_expected)
    string(REPLACE "${old_2}" "${new_2}" helper_content "${helper_content}")
    string(REPLACE "${old_3}" "${new_3}" helper_content "${helper_content}")
    string(REPLACE "${old_4}" "${new_4}" helper_content "${helper_content}")
endif()

# Validate BOTH results in memory before creating or replacing any source file.
foreach(kind validity helper)
    string(SHA256 result_digest "${${kind}_content}")
    if(NOT result_digest STREQUAL ${kind}_expected)
        message(FATAL_ERROR "DuckDB ${kind} candidate verification failed; source headers were not changed")
    endif()
endforeach()

# Stage and hash-check both files before publishing either. File writes use the
# exact reviewed bytes; file(RENAME) avoids leaving a truncated source header.
foreach(kind validity helper)
    if(NOT ${kind}_input_digest STREQUAL ${kind}_expected)
        set(candidate "${${kind}_header}.axon-patch.tmp")
        # file(WRITE) uses the Windows CRT's text mode. Force canonical LF bytes.
        # Substitute one placeholder only: @...@ or ${...} within C++ content must
        # remain literal rather than being interpreted as configure variables.
        # CONFIGURE appends its template line terminator. Remove exactly the
        # existing final LF from the substitution to avoid adding a blank line.
        string(REGEX REPLACE "\n$" "" AXON_DUCKDB_HEADER_CONTENT "${${kind}_content}")
        file(CONFIGURE OUTPUT "${candidate}" CONTENT "@AXON_DUCKDB_HEADER_CONTENT@"
            @ONLY NEWLINE_STYLE LF)
        file(SHA256 "${candidate}" staged_digest)
        if(NOT staged_digest STREQUAL ${kind}_expected)
            file(REMOVE "${validity_header}.axon-patch.tmp" "${helper_header}.axon-patch.tmp")
            message(FATAL_ERROR "DuckDB ${kind} staged verification failed; source headers were not changed")
        endif()
    endif()
endforeach()
foreach(kind validity helper)
    if(NOT ${kind}_input_digest STREQUAL ${kind}_expected)
        file(RENAME "${${kind}_header}.axon-patch.tmp" "${${kind}_header}")
    endif()
endforeach()
