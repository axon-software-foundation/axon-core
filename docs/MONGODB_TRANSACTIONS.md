# MongoDB replica-set transactions and independent adapter builds

Implemented in unreleased source with independent adapter 0.3.0 (transactions introduced in 0.2.0). Axon VERSION is unchanged.
The operator provisions the service, users, replica topology, backups, networking and TLS.
The core never links, downloads or ships the MongoDB SDK, adapter, shell or database server.
Do not convert an existing standalone service or reuse its data directory just to run tests.

## Public contract

Use the same configuration and db-> facade as document CRUD. No SQL, new flow syntax,
Python runtime or special mongo-> namespace is introduced.

| Call/state | Contract |
| --- | --- |
| db->begin(connection) | true; authenticated topology preflight, explicit client session and transaction |
| db->commit(connection) | true only on confirmed completion; any uncertain/failed commit quarantines the connection |
| db->rollback(connection) | true; end the local transaction and attempt server abort; the SDK intentionally ignores server abort errors |
| capabilities.transactions | Connector feature AND compatible adapter AND cached replica/sharded topology eligibility from connection; false on standalone or legacy adapter |
| Active transaction | One opening branch owns all reads, writes, commit, rollback and close on that connection |
| Failed operation in an active transaction | Adapter-received operation failures mark it failed; rollback/close required, commit and further document operations rejected |
| Unknown commit outcome | is_open=false; begin/commit/rollback/document operations rejected until explicit close |
| Close or unfinished owner destruction | Destroy/abort pending session; never commit implicitly. Uncertain connections close, not replay |

Capabilities are not a health/authorization guarantee. Begin rechecks topology. Replica sets
require logical sessions and wire version >=7; routers require >=8. Real acceptance covers a
single-node MongoDB 7.0.30 replica set, not sharded/Atlas failover or multi-node durability.
A standalone service continues to support document CRUD and returns a catchable DataError
for begin. It does not advertise transaction eligibility. Permissions and topology changes
can still make an eligible operation fail.

The initial transaction policy is snapshot read concern, majority write concern with a 10s
write-concern timeout, primary reads and a 30s max commit time. These are explicit defaults,
not newly accepted configuration keys or options. Native SDK socket budgets and the host's
inherited deadlines remain in effect and may expire sooner. Begin/commit/rollback take one
handle only; nested transactions, savepoints, custom transaction options and transaction DDL
are not supported. Create collections/indexes before begin. Index creation/listing/removal
inside a transaction is rejected and requires rollback. CRUD and read-only aggregation attach
the same explicit client session, including native/canonical BSON conversion.

Local facade validation can reject a call before reaching the adapter without changing its
transaction state. Any adapter-received document error (including conversions/result limits)
marks an active transaction failed. A sibling ownership rejection does not poison the owner.
A caller catching a timeout/cancellation should explicitly release the transaction/connection:
SDK operations are synchronous and host cancellation may kill the whole worker and its sessions.
Snapshot isolation is not an assurance of serializable application invariants. Commit/abort
failure, service loss and process termination do not imply an acknowledged rollback.

## Commit uncertainty and retries

Axon never invokes with_transaction, reruns a user block, replays a write, or reconnects and
retries a transaction automatically. retryReads/retryWrites remain false. The public libmongoc
commit/abort APIs can internally retry their control command once when required by MongoDB's
transaction specification; that is not application-statement replay and is bounded by host
supervision and SDK budgets. Do not promise zero network retries for transaction control.

If commit fails, or cancellation is observed after sending it, conservatively quarantine the
connection. A write may already have committed: close, reconnect explicitly, reconcile using
stable application identifiers, and decide recovery at the application level. rollback on an
uncertain commit is rejected because it cannot prove that committed work was undone.
The owned fixture cuts both commit attempts with a real server failpoint to test this path.
That helper is test-only, never installed, and never run on an operator-managed service by default.

## Adapter/protocol compatibility

Adapter 0.2.0 adds an optional readiness feature mongodb.transactions.v1 to axon.db/1.
New cores accept legacy ready messages; CRUD with 0.1.0 remains possible and transaction
capabilities are false. Unsupported transaction requests fail locally with an upgrade diagnostic,
instead of sending unknown commands that terminate an old worker. Older cores can continue
using CRUD with the new adapter. The external SDK remains 2.5.x >=2.5,<3 with OpenSSL; this
feature does not require rebuilding an already installed compatible client SDK.

## Windows UCRT64: complete commands

Prerequisites: a fully updated MSYS2 UCRT64 installation with GCC, CMake, Ninja, Python and
OpenSSL; the same toolchain and external client requirements as MONGODB.md. Run Git Bash from
the repository root. Preserve the SDK's persistent installation across separate feature builds.

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
export AXON_MONGODB_CLIENT_PREFIX="$(cygpath -m "$(cygpath -u "$LOCALAPPDATA")/Axon/clients/mongodb/2.5.8-openssl")"
export PATH="$(cygpath -u "$AXON_MONGODB_CLIENT_PREFIX")/bin:$PATH"
```

If the compatible OpenSSL client SDK is already installed, skip its reconstruction below.
If it or its build directory was removed, this is the complete standalone reconstruction:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
export AXON_MONGODB_CLIENT_PREFIX="$(cygpath -m "$(cygpath -u "$LOCALAPPDATA")/Axon/clients/mongodb/2.5.8-openssl")"

if [ ! -f mongodb-prerequisites/mongo-c-driver-2.5.8/src/libmongoc/src/mongoc/mongoc-openssl.c ] || [ ! -f mongodb-prerequisites/client.archive ]; then
  "$AXON_PYTHON" tests/fetch_mongodb_prerequisites.py client --destination mongodb-prerequisites
fi

"$AXON_PYTHON" tests/patch_mongodb_client.py \
  --source mongodb-prerequisites/mongo-c-driver-2.5.8 \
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

Configure/build/test/package the adapter (also works with a deleted build directory):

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

Configure/build/test/package the core with the explicitly owned server executable. Verify that
the server path matches your installation. It uses a fresh temporary dbpath/keyfile/port, not
C:/Program Files/MongoDB/Server/9.0/data/ and not an existing service's users or credentials.

```bash
export AXON_MONGODB_SERVER="C:/Program Files/MongoDB/Server/9.0/bin/mongod.exe"
test -f "$AXON_MONGODB_SERVER" && "$AXON_MONGODB_SERVER" --version

cmake -S . -B build-mongodb-transactions -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 \
  -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_STATIC_RUNTIME=ON \
  -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_MONGODB_ADAPTER_TEST_EXECUTABLE="$AXON_MONGODB_ADAPTER" \
  -DAXON_MONGODB_SERVER_EXECUTABLE="$AXON_MONGODB_SERVER" \
  -DAXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE="$AXON_MONGODB_FIXTURE_ADMIN" \
&& cmake --build build-mongodb-transactions --config Release --parallel 4 \
&& ctest --test-dir build-mongodb-transactions -C Release --output-on-failure \
&& cmake --build build-mongodb-transactions --config Release --target axon_portable --parallel 4
```

The complete configured suite includes MongoDB standalone DNS/IP, certificate regression and
mongodb.transactions. The replica fixture alone enables test commands, initializes its own
single-node replica set and arms its own failpoint. Its TLS leaf includes clientAuth in addition
to serverAuth for MongoDB's internal replication connections; the CA/leaf remain distinct.
Optional PostgreSQL/DuckDB real-service tests require their own explicit adapter paths; this
command does not silently install or start those components. Review focused diagnostics with:

```bash
ctest --test-dir build-mongodb-transactions -C Release \
  -R '^mongodb\.|^db\.external_transport$' --verbose
```

## Linux: complete independent construction

Use a supported native x86_64 toolchain with CMake, make/Ninja, Python 3, OpenSSL development
headers/runtime and the normal core HTTP/crypto build dependencies. From the repository root:

```bash
export AXON_MONGODB_CLIENT_PREFIX="$HOME/.local/share/axon/clients/mongodb/2.5.8-openssl"
python3 tests/fetch_mongodb_prerequisites.py client --destination mongodb-prerequisites \
&& cmake -S mongodb-prerequisites/mongo-c-driver-2.5.8 -B build-mongodb-client-sdk \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$AXON_MONGODB_CLIENT_PREFIX" \
  -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_STATIC=OFF -DENABLE_SHARED=ON \
  -DENABLE_SASL=OFF -DENABLE_SSL=OPENSSL -DENABLE_SNAPPY=OFF -DENABLE_ZSTD=OFF \
  -DENABLE_CLIENT_SIDE_ENCRYPTION=OFF -DENABLE_MONGODB_AWS_AUTH=OFF \
  -DCMAKE_COMPILE_WARNING_AS_ERROR=ON \
&& cmake --build build-mongodb-client-sdk --config Release --parallel 4 \
&& cmake --install build-mongodb-client-sdk --config Release

export LD_LIBRARY_PATH="$AXON_MONGODB_CLIENT_PREFIX/lib:${LD_LIBRARY_PATH:-}"
cmake -S adapters/mongodb -B build-mongodb-adapter \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_PREFIX_PATH="$AXON_MONGODB_CLIENT_PREFIX" -DAXON_WARNINGS_AS_ERRORS=ON \
&& cmake --build build-mongodb-adapter --config Release --parallel 4 \
&& ctest --test-dir build-mongodb-adapter -C Release --output-on-failure \
&& cmake --build build-mongodb-adapter --config Release --target adapter_portable

export AXON_MONGODB_ADAPTER="$PWD/build-mongodb-adapter/adapter-extracted/axon-db-mongodb-v0.3.0-linux-x86_64/bin/axon-db-mongodb"
python3 tests/fetch_mongodb_prerequisites.py linux-server --destination fixture-mongodb \
&& cmake -S . -B build-mongodb-transactions \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_MONGODB_ADAPTER_TEST_EXECUTABLE="$AXON_MONGODB_ADAPTER" \
  -DAXON_MONGODB_SERVER_EXECUTABLE="$PWD/fixture-mongodb/mongodb-linux-x86_64-ubuntu2204-7.0.30/bin/mongod" \
  -DAXON_MONGODB_FIXTURE_ADMIN_EXECUTABLE="$PWD/build-mongodb-adapter/axon_mongodb_fixture_admin" \
&& cmake --build build-mongodb-transactions --config Release --parallel 4 \
&& ctest --test-dir build-mongodb-transactions -C Release --output-on-failure \
&& cmake --build build-mongodb-transactions --config Release --target axon_portable --parallel 4
```

This pinned Ubuntu 22.04 server binary is a fixture choice, not a compatibility promise for
all Linux distributions. The operator-installed SDK and system ABI remain runtime dependencies.

## Direct examples with JSON configuration

From the repository/package root, copy the example only if you have not already customized the
local file. Set the URI for your disposable database; URL-encode credential components when
needed. If the URI includes a database, it must match the JSON database field. The tracked JSON
uses AXON_MONGODB_URI rather than storing a password. The local file is ignored by git.

```bash
if [ ! -f examples/config/mongodb.local.json ]; then
  cp examples/config/mongodb.local.example.json examples/config/mongodb.local.json
fi
export AXON_MONGODB_URI='mongodb://127.0.0.1:27017/?directConnection=true'

./build-mongodb-transactions/axon.exe run examples/validation/mongodb_json.axon
```

That example needs only document CRUD/aggregation/index permissions and works on standalone.
For an already provisioned replica set, select its URI in AXON_MONGODB_URI, then run:

```bash
./build-mongodb-transactions/axon.exe run examples/validation/mongodb_transactions.axon
```

A standalone user service is expected to reject begin; use the owned CTest replica fixture to
validate transactions without changing your installed service. Both direct examples create
unique test namespaces, delete their own records/indexes on success and can leave empty
collections/default _id indexes. Failure may leave test records; use the printed namespace
for inspection. No dropDatabase/dropCollection operation is introduced.

The fixture-only mongodb_commit_uncertain.axon and mongodb_standalone_transactions.axon
are invoked by tests/run_mongodb_transactions.py. Do not arm commit failpoints on a user's service.

## Acceptance and scope

Seven transaction groups cover multi-collection commit/rollback, own writes versus observer
isolation, aggregation, empty/nested/invalid lifecycle, conversion/duplicate-key failure recovery,
branch ownership and cleanup, index guards, independent sessions and close/reconnect. A separate
real commit failure validates quarantine and reconciliation. The original document acceptance,
new direct MongoDB-only example, SCRAM/TLS negative cases and certificate regressions remain active.
Protocol feature fakes are confined to tests; they do not establish transaction behavior.

Change streams, GridFS, custom transaction options, sharded failover and distributed
durability tests remain pending. Native platform CI and clean-machine packages must pass on the
exact commit before a release. This change does not publish a new Axon version or modify website files.

Primary references:

- https://mongoc.org/libmongoc/current/mongoc_client_session_start_transaction.html
- https://mongoc.org/libmongoc/current/mongoc_client_session_commit_transaction.html
- https://mongoc.org/libmongoc/current/mongoc_client_session_abort_transaction.html
- https://www.mongodb.com/docs/manual/core/transactions-production-consideration/

Collection-level bulk writes are implemented in adapter >=0.3.0 under [MONGODB_BULK.md](MONGODB_BULK.md).
