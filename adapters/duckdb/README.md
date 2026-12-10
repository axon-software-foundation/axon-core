# Optional DuckDB executable adapter

`axon-db-duckdb` is a standalone component (unreleased adapter version 0.1.0, wire protocol `axon.db/1`).
It is **not** compiled, downloaded, linked, installed or packaged by Axon's root project.
Install it separately only when an application needs DuckDB. Existing `duckdb.exe` CLI installs
remain independent and do not implement this protocol. No Python runtime is required.

The adapter includes DuckDB 2.0.1 and local core/JSON/Parquet functionality in its own binary.
Its size and first-build cost belong to this optional component. SQLite and the rest of Axon
work without it. See [the application contract](../../docs/DATABASES.md).

## Build on Windows UCRT64 (Git Bash)

Use native x64 MSYS2 UCRT64 GCC, CMake and Ninja. A Python interpreter is needed by upstream
source-generation/regression build tools, not by the installed adapter at runtime.

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
cmake -S adapters/duckdb -B build-duckdb-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_DUCKDB_BUILD_FROM_SOURCE=ON \
  -DAXON_DUCKDB_BUILD_JOBS=2
cmake --build build-duckdb-adapter --config Release --parallel 4
ctest --test-dir build-duckdb-adapter -C Release --output-on-failure
./build-duckdb-adapter/axon-db-duckdb.exe --version
cmake --build build-duckdb-adapter --config Release --target adapter_portable
```

Only the first separate SDK build (or a compiler/recipe change) is expensive. Subsequent core
builds never touch it. Do not reuse incompatible objects after changing compilers. SDK cache
reuse does not excuse warnings; the source path retains -Werror.

## Build on native Linux/macOS

```bash
cmake -S adapters/duckdb -B build-duckdb-adapter \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-duckdb-adapter --config Release --parallel 4
ctest --test-dir build-duckdb-adapter -C Release --output-on-failure
./build-duckdb-adapter/axon-db-duckdb --version
cmake --build build-duckdb-adapter --config Release --target adapter_portable
```

Linux/macOS select official SHA256-pinned static archives for native x64/arm64. Selection support
does not certify every ABI/distro or publish a macOS binary. Source builds are available through
`AXON_DUCKDB_BUILD_FROM_SOURCE=ON`; do not pass adapter SDK flags to the root project.

## Install and use

Archives are created only under this build's `dist/`, with a checksum, licenses, BUILD_INFO and
file manifest. `adapter_portable` extracts its archive and checks the executable. Windows rejects
non-OS DLL imports. The archive is separate from Axon's `dist/` release archive. CMake developer
install is also available via `cmake --install build-duckdb-adapter --prefix PATH`.

Place the installed `bin` on PATH, set `AXON_DUCKDB_ADAPTER` to the executable, or specify
`"executable":"C:/tools/axon-db-duckdb/bin/axon-db-duckdb.exe"` in a connection configuration.
Axon starts/stops the child and validates its protocol. Do not manually run the internal
`--session-dir` command as a service. No port or service registration is needed.

Run the real-engine regression and application tests from a root build configured with
`-DAXON_DUCKDB_ADAPTER_TEST_EXECUTABLE=ABSOLUTE_EXECUTABLE_PATH`. Then run CTest and
`axon run examples/validation/duckdb.axon` with AXON_DUCKDB_ADAPTER/PATH configured. This filepath
option enables tests only: the core still neither links nor packages the engine.

## Provenance and compatibility

Upstream tag v2.0.1 is commit `8d78114e90a53823803660bf821f6073ac87da8c`.
The source archive SHA256 is
`1deae9d4917bd069c46c25c6ddbe51a2ef06cc7c12e6a10132af4fa0fb834a14`.
Official archive hashes and source provenance are pinned under this component's `cmake/`.

Windows builds the engine with the active MinGW compiler because older prebuilt objects use
emulated TLS symbols removed by MSYS2 GCC 16. The isolated dependency uses Release C++17,
core_functions/JSON/Parquet only, no shell/test/benchmark or remote extension/HTTP targets.
Source extraction avoids unused symlinked test data. `AXON_DUCKDB_SOURCE_DIR` is an optional
verified full-source override, patched in place; use a dedicated copy, never a CLI install.
Unix archive overrides use `FETCHCONTENT_SOURCE_DIR_AXON_DUCKDB`.

The reviewed source patch defers C++17 reference-wrapper completeness constraints and corrects
validity-mask overflow/underflow while retaining MIT headers. Original/result hashes, in-memory
and binary-LF staged checks, idempotency and known interrupted-state recovery remain enforced.
`adapter.validity` tests boundary arithmetic and references; `adapter.source_patch` runs twelve
formatting/path/hash regressions against the verified archive. These tests are component-only.

DuckDB is MIT licensed (`licenses/LICENSE`). `licenses/UPSTREAM_NOTICES.txt` retains a conservative
superset of upstream third-party notices, unmodified per entry with source URLs; inclusion does
not imply every upstream component is linked. The archive/install also includes Axon's MIT license
and the applicable Windows toolchain notices. SDK headers/archives are not relabeled as Axon code.

Primary references:
- https://github.com/duckdb/duckdb/releases/tag/v2.0.1
- https://github.com/duckdb/duckdb/blob/v2.0.1/src/include/duckdb.h
- https://duckdb.org/docs/2.0/clients/c/overview
- https://duckdb.org/docs/2.0/clients/c/prepared
