# Optional PostgreSQL service adapter

`axon-db-postgresql` is an independent optional client component (0.1.0, protocol axon.db/1).
The root Axon build never compiles, links or bundles libpq or a PostgreSQL server. Users provision
and administer their own service/database/account, locally, in Docker or through a provider.
pgAdmin is an administration client. See [external-service responsibilities](../../docs/EXTERNAL_SERVICES.md)
and [the PostgreSQL contract](../../docs/POSTGRESQL.md).

## Prerequisites and supported builds

Use libpq 17+ headers/client libraries. This client requirement is separate from server deployment.
The acceptance fixture uses PostgreSQL 17, with native Windows UCRT64 validation delegated to CI
and the maintainer. The core remains C++17; this component uses C++17 and strict warnings too.

On Windows, build with native x64 MSYS2 UCRT64 GCC/CMake/Ninja and install its PostgreSQL client SDK:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-postgresql
```

The MSYS2 package also contains server/admin tools, but Windows acceptance selects an independently
installed PostgreSQL server (for example the maintainer's PostgreSQL 18 installation). Keep the
UCRT64 SDK for the client: its PostgreSQL 19.0 server build crashed on a rejection test. Installing
the SDK does not configure/start/replace your existing Windows PostgreSQL service. Do not point the compiler at pgAdmin's bundled libraries or mix an MSVC client SDK with
the supported UCRT64 dependency/package audit.

From the repository root, Git Bash:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
cmake -S adapters/postgresql -B build-postgresql-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPostgreSQL_ROOT=C:/msys64/ucrt64 \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-postgresql-adapter --config Release --parallel 4
ctest --test-dir build-postgresql-adapter -C Release --output-on-failure
./build-postgresql-adapter/axon-db-postgresql.exe --version
cmake --build build-postgresql-adapter --config Release --target adapter_portable
```

On Linux/macOS, use an installed libpq 17+ development package and the same independent project:

```bash
cmake -S adapters/postgresql -B build-postgresql-adapter \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-postgresql-adapter --config Release --parallel 4
ctest --test-dir build-postgresql-adapter -C Release --output-on-failure
cmake --build build-postgresql-adapter --config Release --target adapter_portable
```

Use PostgreSQL_ROOT when the SDK is outside the usual search prefix. Package selection/installation
is the operator's responsibility; the project does not fetch/build a server or execute an installer.
Supported source selection does not establish a universal Unix ABI or a public macOS deliverable.

## Install, runtime dependencies and packaging

Select the adapter through the connection's executable field, AXON_POSTGRESQL_ADAPTER, or PATH.
The executable is different from psql.exe, postgres.exe and pgAdmin. Axon starts/stops the private
adapter child; it does not start/stop the external database service.

`adapter_portable` stages a CMake install, creates a separate archive/checksum/file manifest,
extracts it and validates the executable. **The libpq client runtime is an external prerequisite
on every platform**, including Windows. It and its dependencies must be installed and discoverable
through the normal OS loader/PATH. The UCRT64 SDK bin directory supplies them during development;
keep that PATH when running the adapter. The archive does not redistribute libpq, OpenSSL or
other client DLLs and is not advertised as a self-contained Windows executable.

Windows audits that the executable imports only libpq and OS DLLs, with GCC runtime support linked
statically and applicable toolchain notices retained. A PostgreSQL server process is never included.
Unix archives depend on an installed libpq 17+ and the system ABI; build RPATH is removed during
staging. Developer `cmake --install` is also available. Client installation and server deployment
are separate operator responsibilities; installing the base Axon package does neither.

## Real acceptance

A default core build checks PostgreSQL schemas/missing dependencies without a service. To enable
real tests, configure the root with AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE and either:

- AXON_POSTGRESQL_TEST_CONFIG: JSON for an existing user-managed test service; enables the C++
  and Axon service tests. Set referenced secret environment variables before running CTest.
- AXON_POSTGRESQL_SERVER_BIN: directory containing initdb/postgres/pg_ctl; enables an isolated
  native fixture with TLS/SCRAM and generated test data. It never alters an installed service.

The optional root test binary and tests/run_postgresql_acceptance.py can also target the user's
service. tests/run_postgresql_docker.py explicitly owns a disposable postgres:17 loopback container.
Docker must be installed/running with Linux containers on Windows for that mode. No Docker or
Python runtime is required for a normal Axon-to-adapter-to-PostgreSQL connection; Python/Docker
are acceptance tools only.

See the delivery PATCH_README for complete core + DuckDB + PostgreSQL build/test/package commands.

## License and references

Axon adapter code uses the repository MIT license. libpq retains the PostgreSQL license in
licenses/POSTGRESQL_LICENSE; Windows archives additionally preserve the statically linked toolchain runtime
notices. Client-library distributions retain their own upstream notices. No PostgreSQL code is relabeled as original Axon code.

Primary references:
- https://www.postgresql.org/docs/17/libpq-connect.html
- https://www.postgresql.org/docs/17/libpq-async.html
- https://www.postgresql.org/docs/17/libpq-cancel.html
- https://www.postgresql.org/docs/17/libpq-exec.html
- https://github.com/postgres/postgres/blob/REL_17_STABLE/COPYRIGHT
- https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-postgresql


## Authentication diagnostics and test dependencies

With BUILD_TESTING=ON, Python 3.9+ is required for a protocol-only localized-error regression;
it is not an adapter/runtime dependency. The standalone suite now has four CTests: version,
parameter scanning, diagnostic text and rejected-startup protocol recovery. The final test uses
a loopback fixture that only returns controlled pre-authentication ErrorResponse packets. It
cannot prove real authentication or SQL support; those remain the real-service acceptance tests.

Pre-authentication/OS error bytes may not be valid UTF-8. Error envelopes preserve valid UTF-8
and escape unknown bytes as literal \xHH text instead of terminating JSON publication. No SQL
value, row or user document is normalized this way. The original SqlError category is retained.

After changing adapter sources/headers, rebuild the component and run adapter_portable again;
then select the newly extracted executable. Rebuilding only the core does not update an adapter
binary. The complete root build is in docs/POSTGRESQL.md; DuckDB's independent build is documented
in adapters/duckdb/README.md and remains optional for PostgreSQL.
