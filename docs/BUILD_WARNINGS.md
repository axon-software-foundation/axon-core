# Compiler warning policy

`AXON_WARNINGS_AS_ERRORS` defaults to ON: enabled warnings fail GCC/Clang builds with `-Werror`
and MSVC builds with `/WX`. GCC/Clang retain `-Wall -Wextra`; existing targeted compiler flags remain.
Feature and release acceptance must explicitly keep this ON, including in existing CMake
caches. Fresh builds and incremental builds have the same requirement: no compiler warnings.
A new compiler diagnostic must be corrected and validated before acceptance, including when
it originates in a source-built dependency. Do not add global warning suppression, blanket
`-Wno-error` exceptions, or rely on cached objects to make a warning disappear.

HNSWlib/stb include directories are SYSTEM headers; their implementation is not thereby proven correct.
The local ZIP reader under `third_party/miniz` is not classified as SYSTEM. Vendored code retains its notices.
Earlier cleanup removed unused code/variables, protected MSVC-only pragmas, clarified PDF control flow
and replaced a truncating ZIP filename copy with an explicitly terminated buffer copy.

The cross-platform CI fix also checks OCR working-directory/process results and uses native filesystem
cleanup; graph tests initialize nested `AgentID` aggregates explicitly; Apple libc++ options apply only
to C++ compilation/linking, not vendored C sources. Do not reintroduce the old ignored `getcwd`/`system` returns.

The baseline CI at `7a1537f` passed Linux GCC Debug/Release, Windows UCRT64 Debug/Release,
experimental Apple Clang and Docker. Local Linux Release was also tested with fortified headers
(`-D_FORTIFY_SOURCE=2`) and strict warnings. This does not certify MSVC or every compiler/version.

Windows Git Bash packaging check:

```bash
bash scripts/package.sh -G Ninja \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DAXON_WARNINGS_AS_ERRORS=ON
```

If a compiler reports another warning, preserve the full diagnostic and fix its cause.
Runtime failures, Windows application-control blocks and compiler warnings require different diagnoses.

## DuckDB GCC 16 source builds

The pinned source path applies the reviewed, hash-guarded compatibility patch in
`cmake/PatchDuckdbSource.cmake`. It corrects C++17 completeness-dependent reference aliases
and validity-mask size arithmetic; it does not disable their diagnostic categories. Both
Axon and DuckDB remain C++17. The isolated dependency compiles with `-Werror`, and SQLite
inherits Axon's strict policy without its former `-Wno-error` exception. The source-only
`db.duckdb.validity` regression supplements the native database and Axon acceptance suites.

The first build after this recipe update recompiles the affected engine. Later compatible
builds reuse it. Cache reuse is a performance optimization, not warning acceptance. Future
compiler/platform combinations still require their own clean build and test results.

Local evidence for this recipe: Linux GCC 16.2 source build with 69/69 tests and zero
compiler/CMake warnings; GCC 14.2 native-archive path with 68/68 tests and zero warnings.
Windows validation of this revision remains a separate CI/maintainer acceptance.

The source-patch script stores source whitespace as escaped quoted strings, so editor
indentation changes cannot alter replacement text. It accepts only pristine, fully patched
or the explicitly hash-identified interrupted validity-header state. Both candidate headers
are verified before any source replacement. The original and final header hashes are unchanged.
The automatic source-download path adds `db.duckdb.source_patch` to cover editor formatting,
CRLF/LF scripts, exact partial-state recovery, idempotence and non-mutating rejection.

Hash-critical staged headers use `file(CONFIGURE ... NEWLINE_STYLE LF)` with one placeholder
and an explicitly accounted final newline. This opens the output in binary mode, unlike
`file(WRITE)`'s platform text mode. LF-to-CRLF conversion must never be worked around by
accepting a different hash or disabling verification. The regression harness now has twelve
cases, including Windows text-write emulation on Unix and the actual writer on Windows.
