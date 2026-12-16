# Four-engine data-layer acceptance

This delivery validates the existing data surface; it adds no runtime syntax or driver behavior.
SQLite remains embedded. DuckDB uses a separately installed native adapter. PostgreSQL and MongoDB
use separate client adapters and operator-managed servers. No external engine/SDK/adapter enters
the core build or package. VERSION and adapter versions are unchanged.

## Executable scenario

[data_layer.axon](../examples/validation/data_layer.axon) reads `data-layer-config.json` from cwd:

| Source | Role | Lifetime |
| --- | --- | --- |
| SQLite | Service catalog and subject lookup | Session-local temporary table |
| PostgreSQL | Six source events and an independent audit | Session-local temporary tables |
| MongoDB | Nested policies, exact BSON and prepared context | Unique collection; own records deleted on success |
| DuckDB | Native SQL grouping/ranking after local dictionary joins | Session-local temporary table |

Parallel branches read independent engine connections. Axon joins dictionaries and filters source
records locally; DuckDB groups five selected events into three evidence records. The expected
context contains `subject=math`, `services=3`, `total=62` and ranking b:22, a:20, d:20. JSON conversion
is explicit; unsafe-range integers retain the documented string/canonical EJSON representation.
No model, Python block, HTTP request or token-saving claim is needed to run this scenario.

Nine acceptance groups cover capabilities, source setup, real parallel reads, deterministic context,
exact numeric/bound-text transfer, cross-engine partial failure, recovery/result limits, nested
context/audit storage and explicit cleanup. A known partial MongoDB bulk write is followed by explicit
PostgreSQL rollback and MongoDB compensation. **This is not an atomic cross-engine transaction.**
Unknown outcomes are covered separately by the existing MongoDB bulk/transaction suites; no automatic
write replay or two-phase commit is introduced here.

On failure the example attempts to close all acquired sessions and remove its own MongoDB records.
Cleanup failure is reported without replacing the original error. Empty MongoDB collections/default
indexes may remain. A crash or unreachable service may leave records: use disposable test databases.
The operator-managed mode needs ordinary read/write and collection-creation permissions, not failpoints.

## Owned acceptance and registration

`tests/run_data_layer_fixture.py` composes the existing disposable PostgreSQL TLS/SCRAM fixture and
MongoDB TLS/SCRAM standalone fixture. It never starts/stops/reconfigures the operator's existing
services or uses their data directories. The new optional MongoDB `--command` hook keeps its normal
CRUD/transaction/bulk acceptance unchanged when absent.

`tests/run_data_layer_acceptance.py` creates a private combined JSON profile in an unrelated temporary
cwd, selects explicit external adapter paths, and runs the Axon scenario twice. It verifies exact
context contents and completion, without changing the supplied source profiles. Same-server replica-set
transactions, SQL engine details, timeouts, TLS/authentication failures and transport faults retain
their existing focused tests; this integration does not replace them.

CTest registers `data.layer` only when all three adapter executable paths, PostgreSQL server tools,
MongoDB server and fixture helper are explicitly configured. A normal core-only suite does not fetch
or require any external service. Use `--no-tests=error` with the anchored test name to detect missing
registration. Linux CI builds/extracts all adapters, runs the full configured suite, packages the core
and repeats this scenario with the extracted core's runner/example. Native Windows uses the complete
commands below. This workflow adds no macOS package claim or public release.

## Full Windows construction

Use Git Bash from the source root with a fully updated MSYS2 UCRT64 toolchain. If tools/client headers
are missing, run `pacman -Syu` in UCRT64, reopen the terminal if requested and finish the update before
installing GCC, CMake, Ninja, Python, OpenSSL and `mingw-w64-ucrt-x86_64-postgresql`. The latter supplies
the adapter client headers/libraries; your separately installed PostgreSQL server remains external.

Initialize this environment in each new terminal:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
export AXON_MONGODB_CLIENT_PREFIX="$(cygpath -m "$(cygpath -u "$LOCALAPPDATA")/Axon/clients/mongodb/2.5.8-openssl")"
export PATH="$(cygpath -u "$AXON_MONGODB_CLIENT_PREFIX")/bin:$PATH"
```

Only if the external MongoDB client SDK installation was deleted, restore it completely. The existing
prerequisite script verifies its archive and applies the reviewed OpenSSL compatibility patch:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
export AXON_MONGODB_CLIENT_PREFIX="$(cygpath -m "$(cygpath -u "$LOCALAPPDATA")/Axon/clients/mongodb/2.5.8-openssl")"

"$AXON_PYTHON" tests/fetch_mongodb_prerequisites.py client --destination mongodb-prerequisites \
&& "$AXON_PYTHON" tests/test_mongodb_client_patch.py \
  --archive mongodb-prerequisites/client.archive \
&& cmake -S mongodb-prerequisites/mongo-c-driver-2.5.8 \
  -B build-mongodb-client-sdk -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DCMAKE_INSTALL_PREFIX="$AXON_MONGODB_CLIENT_PREFIX" \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 \
  -DENABLE_TESTS=OFF \
  -DENABLE_EXAMPLES=OFF \
  -DENABLE_STATIC=OFF \
  -DENABLE_SHARED=ON \
  -DENABLE_SASL=OFF \
  -DENABLE_SSL=OPENSSL \
  -DENABLE_SNAPPY=OFF \
  -DENABLE_ZSTD=OFF \
  -DENABLE_CLIENT_SIDE_ENCRYPTION=OFF \
  -DENABLE_MONGODB_AWS_AUTH=OFF \
  -DCMAKE_COMPILE_WARNING_AS_ERROR=ON \
  -DMONGOC_OUTPUT_BASENAME=axon_mongoc_openssl \
  -DBSON_OUTPUT_BASENAME=axon_bson \
&& cmake --build build-mongodb-client-sdk --config Release --parallel 4 \
&& cmake --install build-mongodb-client-sdk --config Release

export PATH="$(cygpath -u "$AXON_MONGODB_CLIENT_PREFIX")/bin:$PATH"
```

If their independent builds/installations were deleted, reconstruct all three adapters. Existing
compatible extracted adapters can instead be reused through the explicit paths below. The first
Windows DuckDB source build is expensive; core-only builds do not rebuild it.

### DuckDB adapter

```bash
cmake -S adapters/duckdb -B build-duckdb-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_DUCKDB_BUILD_FROM_SOURCE=ON \
  -DAXON_DUCKDB_BUILD_JOBS=2 \
&& cmake --build build-duckdb-adapter --config Release --parallel 4 \
&& ctest --test-dir build-duckdb-adapter -C Release --output-on-failure \
&& cmake --build build-duckdb-adapter --config Release --target adapter_portable
```

### PostgreSQL adapter

```bash
cmake -S adapters/postgresql -B build-postgresql-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPostgreSQL_ROOT=C:/msys64/ucrt64 \
  -DAXON_WARNINGS_AS_ERRORS=ON \
&& cmake --build build-postgresql-adapter --config Release --parallel 4 \
&& ctest --test-dir build-postgresql-adapter -C Release --output-on-failure \
&& cmake --build build-postgresql-adapter --config Release --target adapter_portable
```

### MongoDB adapter

```bash
cmake -S adapters/mongodb -B build-mongodb-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  "-DCMAKE_PREFIX_PATH=$AXON_MONGODB_CLIENT_PREFIX;C:/msys64/ucrt64" \
  -Dmongoc_DIR="$AXON_MONGODB_CLIENT_PREFIX/lib/cmake/mongoc-2.5.8" \
  -Dbson_DIR="$AXON_MONGODB_CLIENT_PREFIX/lib/cmake/bson-2.5.8" \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 \
  -DAXON_WARNINGS_AS_ERRORS=ON \
&& cmake --build build-mongodb-adapter --config Release --parallel 4 \
&& ctest --test-dir build-mongodb-adapter -C Release --output-on-failure \
&& cmake --build build-mongodb-adapter --config Release --target adapter_portable

export AXON_MONGODB_ADAPTER="$(cygpath -m "$PWD/build-mongodb-adapter/adapter-extracted/axon-db-mongodb-v0.3.0-windows-x64/bin/axon-db-mongodb.exe")"
export AXON_MONGODB_FIXTURE_ADMIN="$(cygpath -m "$PWD/build-mongodb-adapter/axon_mongodb_fixture_admin.exe")"
"$AXON_MONGODB_ADAPTER" --version
```

Select the external executables and check versions. Adjust server tool locations to your installation:

```bash
export AXON_DUCKDB_ADAPTER="$(cygpath -m "$PWD/build-duckdb-adapter/adapter-extracted/axon-db-duckdb-v0.1.0-windows-x64/bin/axon-db-duckdb.exe")"
export AXON_POSTGRESQL_ADAPTER="$(cygpath -m "$PWD/build-postgresql-adapter/adapter-extracted/axon-db-postgresql-v0.1.0-windows-x64/bin/axon-db-postgresql.exe")"
export AXON_MONGODB_ADAPTER="$(cygpath -m "$PWD/build-mongodb-adapter/adapter-extracted/axon-db-mongodb-v0.3.0-windows-x64/bin/axon-db-mongodb.exe")"
export AXON_MONGODB_FIXTURE_ADMIN="$(cygpath -m "$PWD/build-mongodb-adapter/axon_mongodb_fixture_admin.exe")"
export AXON_MONGODB_SERVER="C:/Program Files/MongoDB/Server/9.0/bin/mongod.exe"
export AXON_POSTGRESQL_SERVER_BIN="C:/Program Files/PostgreSQL/18/bin"
"$AXON_DUCKDB_ADAPTER" --version
"$AXON_POSTGRESQL_ADAPTER" --version
"$AXON_MONGODB_ADAPTER" --version
```

Configure/build/test/package the core, including when `build-data-layer` does not exist:

```bash
cmake -S . -B build-data-layer -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_STATIC_RUNTIME=ON \
  -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_DUCKDB_ADAPTER_TEST_EXECUTABLE="$AXON_DUCKDB_ADAPTER" \
  -DAXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE="$AXON_POSTGRESQL_ADAPTER" \
  -DAXON_POSTGRESQL_SERVER_BIN="$AXON_POSTGRESQL_SERVER_BIN" \
  -DAXON_MONGODB_ADAPTER_TEST_EXECUTABLE="$AXON_MONGODB_ADAPTER" \
  -DAXON_MONGODB_SERVER_EXECUTABLE="$AXON_MONGODB_SERVER" \
  -DAXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE="$AXON_MONGODB_FIXTURE_ADMIN" \
&& cmake --build build-data-layer --config Release --parallel 4 \
&& ctest --test-dir build-data-layer -C Release --output-on-failure --no-tests=error \
&& ctest --test-dir build-data-layer -C Release -R '^data\.layer$' --verbose --no-tests=error \
&& cmake --build build-data-layer --config Release --target axon_portable --parallel 4
```

The targeted test must run, not skip or report no tests. Repeat against the extracted core package:

```bash
export AXON_CANDIDATE_ROOT="$(cygpath -m "$PWD/build-data-layer/portable-check with spaces/axon-v$(tr -d '\r\n' < VERSION)-windows-x64")"
"$AXON_PYTHON" tests/run_data_layer_fixture.py \
  --axon "$AXON_CANDIDATE_ROOT/bin/axon.exe" \
  --acceptance-root "$AXON_CANDIDATE_ROOT" \
  --duckdb-adapter "$AXON_DUCKDB_ADAPTER" \
  --postgresql-adapter "$AXON_POSTGRESQL_ADAPTER" \
  --postgresql-server-bin "$AXON_POSTGRESQL_SERVER_BIN" \
  --mongodb-adapter "$AXON_MONGODB_ADAPTER" \
  --mongod "$AXON_MONGODB_SERVER" \
  --admin-helper "$AXON_MONGODB_FIXTURE_ADMIN"
```

The archive in dist still uses the current development VERSION. Do not overwrite published release
assets with this working candidate. A new release needs an explicit version, scope and exact-commit gates.

## Operator-managed JSON example

The tracked [example profile](../examples/config/data-layer.local.example.json) has placeholders and
no credentials. Copy it only when a customized local profile does not already exist:

```bash
if [ ! -f data-layer-config.json ]; then
  cp examples/config/data-layer.local.example.json data-layer-config.json
fi
# Configure the local JSON and set the referenced environment variables first.
./build-data-layer/axon.exe run examples/validation/data_layer.axon
```

Before the final command, edit the profile to select disposable PostgreSQL/MongoDB databases, users,
TLS CA paths and endpoints. Set `AXON_POSTGRES_PASSWORD` and `AXON_MONGODB_URI` only in your environment;
URI credentials must be URL-encoded. Match any URI database with the profile database. There is no
public default password. `verify-full` requires a real CA and matching hostname; the sample CA is a
placeholder, not a certificate. Existing adapter environment variables from the build steps locate
the external processes. Root `data-layer-config.json` is ignored by git.

For explicit existing service profiles without changing them, the private-cwd harness is also usable:

```bash
"$AXON_PYTHON" tests/run_data_layer_acceptance.py \
  --axon ./build-data-layer/axon.exe \
  --duckdb-adapter "$AXON_DUCKDB_ADAPTER" \
  --postgresql-adapter "$AXON_POSTGRESQL_ADAPTER" \
  --mongodb-adapter "$AXON_MONGODB_ADAPTER" \
  --postgresql-config ./postgresql-config.json \
  --mongodb-config ./examples/config/mongodb.local.json
```

## Boundaries for the next milestone

This closes an integration scenario across the supported engines, not every feature a database can
provide. MongoDB change streams, other NoSQL adapters, automatic RAG, daemon operation, model-provider
APIs, distributed durability/consensus and training remain separate roadmap items. Per-engine native
semantics remain visible behind the shared facade. This scenario prepares compact evidence but does
not implement retrieval, embedding generation, LLM evaluation or token accounting.
