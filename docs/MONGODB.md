# External MongoDB document connections

Implemented in unreleased source. Published beta.1 downloads retain their original scope.
The document and replica-set transaction milestones do not complete every non-relational feature.

## External prerequisites and deployment boundary

The application owner provisions the MongoDB server/cluster, users, database permissions,
networking, backups and TLS. Axon does not install, embed, start or administer that service.
The separately installed `axon-db-mongodb` executable uses MongoDB C driver 2.5.x or compatible
2.x >= 2.5 (libmongoc/libbson). The core project never searches for that SDK or links/packages it.
The adapter is not the mongod server or mongosh shell, and neither is a protocol substitute.

The adapter itself requires an OpenSSL-backed external shared client runtime and its dependencies.
The Schannel backend's CA-file loader can modify the machine root store; this adapter rejects that
SDK at configure time rather than making a connection-local certificate setting change host trust.
On Windows, build/install an independent OpenSSL-backed SDK as described below and keep its bin
directory before other client installations on PATH when launching Axon. On Linux, install the client libraries or configure the external SDK's library search path.
The adapter archive is a separate component, not a dependency-free OS installer. Keep architectures
and shared-library major versions compatible. Its archive retains Axon and upstream client notices;
no client DLLs/shared objects or server executables are copied into it or into the base archive.

Native acceptance uses a real MongoDB 7.0.30 standalone service and client SDK 2.5.8. Windows
and other server versions require their own native/CI evidence; a local MongoDB 9.0 installation
is not an automatic compatibility claim. A single-node replica set and distributed transactions
are not validated by standalone acceptance. Deployment/API capabilities are separate from version numbers.

See [EXTERNAL_SERVICES.md](EXTERNAL_SERVICES.md) for common owner responsibilities.

## Configuration and discovery

| Field | Required/default | Contract |
| --- | --- | --- |
| `driver` | Explicit `"mongodb"` | Select the common db-> facade's document backend |
| `database` | Required | Nonempty database name, <=63 bytes; no NUL or reserved path/name characters |
| `connection_string_env` | One URI source required | Environment variable containing a MongoDB URI; preferred for credentials |
| `connection_string` | Alternative to the environment reference | mongodb:// or mongodb+srv:// URI; never commit credentials |
| `executable` | Environment/PATH | Independent protocol-adapter path or command, not the server path |
| `name` | Optional | Common runtime registry name; an empty name is unnamed |
| `connect_timeout` | 10 seconds; >0, <=300 | Bounds server selection/connect and inherited connection budget |
| `socket_timeout` | 30 seconds; >0, <=300 | Native client socket budget; rounded up to at least 1 ms |

URI sources are mutually exclusive. An explicit URI database must agree with database;
authSource is independent. Unknown keys and incorrect types fail. A database name selects a
namespace; MongoDB may create it on an authorized write, so connection success does not prove
that the database/collection already exists or that every operation is authorized.

Configurations can live in main, functions, JSON profiles or flow.database alias dictionaries.
Validation is pure option-schema validation: no PATH probing, environment lookup, SDK, network
or connection. URI parsing/authentication happen in the adapter. Connection performs an actual
authenticated ping, not just allocation of a client object. Permission checks remain server-side.

Executable discovery: explicit `executable`, then AXON_MONGODB_ADAPTER, then axon-db-mongodb
on PATH. Windows supports .exe. Missing executables fail with a catchable DataError and release
the public name reservation. The core never downloads an adapter or falls back to Python/mongosh.

The MongoDB client retains its URI authSource, read/write concerns, replica discovery and
read-preference semantics. Axon overrides retryReads/retryWrites to false and the three client
connect/selection/socket budgets with the explicit configuration above. Unacknowledged writes
(w=0) are rejected. No application-statement replay is enabled. Explicit transaction commit/abort control commands
retain the SDK's specified retry behavior, documented separately in MONGODB_TRANSACTIONS.md.

Use TLS in the URI for remote deployments. When selected, certificate and hostname verification
are required; tlsInsecure/tlsAllowInvalidCertificates/tlsAllowInvalidHostnames are rejected.
Provide a trusted CA through the client's URI options when necessary. A plaintext URI is an
explicit transport choice for isolated development; it does not become secure because auth is enabled.
Connection URI values are not printed. Native errors expose domain/code instead of messages that
may contain credentials or request bodies; log further service diagnostics through the operator's
protected MongoDB administration tools. DataError diagnostics contain no original URI/password.

## API and results

No imports or new syntax are required. All calls below use the existing db-> namespace.

| Call | Result / scope |
| --- | --- |
| `db->validate(config)` | Pure schema check |
| `db->connect(config)` | Registered runtime-local handle |
| `db->connection(name)` / `is_open(handle)` / `close(handle)` | Existing shared lifecycle; is_open is local state, not a ping |
| `db->capabilities(handle)` | Document features plus compatible-adapter bulk_write; transactions also requires eligible deployment metadata |
| `db->begin/commit/rollback(handle)` | Explicit replica-set transactions; [transaction contract](MONGODB_TRANSACTIONS.md) |
| `db->bulk_write(handle,collection,operations,options={})` | Six write models, aggregate counts and indexed errors; [bulk contract/builds](MONGODB_BULK.md) |
| `db->find(handle,collection,filter={},options={})` | Bounded list of document dictionaries |
| `db->find_one(handle,collection,filter={},options={})` | One dictionary or null on no match |
| `db->insert_one(handle,collection,document,options={})` | acknowledged=true, inserted_id |
| `db->update_one(handle,collection,filter,update,options={})` | acknowledged, matched_count, modified_count, upserted_id (null when absent) |
| `db->replace_one(handle,collection,filter,document,options={})` | Same write envelope; explicit replacement _id required |
| `db->delete_one(handle,collection,filter,options={})` | acknowledged, deleted_count |
| `db->aggregate(handle,collection,pipeline,options={})` | Bounded result list, read-only stages |
| `db->create_index(handle,collection,keys,options)` | acknowledged, name; explicit options.name required |
| `db->list_indexes(handle,collection,options={})` | Descriptions with ordered keys as [field,direction/type] pairs |
| `db->drop_index(handle,collection,name,options={})` | acknowledged, name; wildcard removal rejected |

Index keys and sort use ordered lists of [field,1/-1] pairs, not unordered dictionaries.
Text/hashed index descriptions may have string key types; creating these indexes is outside
this milestone. Collection names are nonempty NUL-free strings <=120 bytes; system.* is rejected.
No SQL translation. `query`, `execute`, `script` and SQL blocks are not
MongoDB operations. Unsupported operations fail before dispatch instead of killing the worker.
Existing SQL APIs keep their errors and behavior. Shared lifecycle/registry errors retain
SqlError; document argument/operation failures use catchable DataError.

change_streams, cancellation, sql, bound_parameters, parquet and
savepoints are false. These flags describe supported facade operations, not every engine feature:
SQL backends can still manage indexes through SQL while their document indexes flag is false.
Index management is an explicit side effect. Server-side code operators
$where/$function/$accumulator and aggregation $out/$merge are rejected recursively. This is
not a query sandbox: do not accept arbitrary user-provided filters/pipelines or authorization scopes.

## Options and budgets

Every operation accepts common encoding, timeout, max_rows and max_bytes options; unknown or
irrelevant options fail. Timeout defaults to 30 seconds (>0, <=3600), max_rows to 10000 (>0,
<=1000000) and max_bytes to 8 MiB (>0, <=64 MiB); row/byte limits are positive integers.
Read operations enforce max_rows and max_bytes on the complete materialized result. max_bytes
counts the serialized typed-wire values and list framing, not total SDK/server/process allocations.
A safety-limit breach is an error, never a silently truncated successful result.
Individual write envelopes are small; budgets do not roll back writes or limit all server work.
Bulk writes additionally preflight model-count/metadata budgets; see MONGODB_BULK.md.

Find additionally accepts a positive integer limit, skip or batch_size (<=1000000), ordered sort
and dictionary projection. find_one fixes limit=1 and rejects a user limit. An intentional find
limit is different from an exceeded max_rows safety cap. Update/replace accept bool upsert;
upsert=true requires canonical_ejson so generated ID types cannot be lost. Index creation accepts
explicit name and optional bool unique. Update pipelines remain unsupported; collection-level bulk writes use MONGODB_BULK.md.

Request documents are limited to 8 MiB and 20 recursive value levels; canonical JSON text is
also bounded to 8 MiB before parsing. BSON values outside supported conversion fail explicitly.
The SDK and MongoDB have their own message/document limits too. Conversion and result limits
are not hard OS memory caps; use server-side projection/filter/aggregation to bound work early.

Read/index operations pass maxTimeMS to the server. Individual writes use the host deadline
and native socket budget; they do not pass an invalid per-write-entry maxTimeMS option.
Parent budgets cannot be extended. Waiting for the connection lock and cursor conversion check
cancellation. A synchronous SDK call is not directly interruptible: Axon signals cancellation
and may terminate the worker after its existing 2-second grace. All connections owned by that
worker then become unusable; release their handles/names and reconnect explicitly. This is why
cancellation is false, despite host supervision. Socket budgets are distinct from hard deadlines.
A cancelled open can retain a private client until worker teardown; it is never returned as a
usable handle. A failed/lost write may already have happened. Do not automatically retry it.

A session serializes calls; independent connections may overlap in native parallel branches.
The supervised adapter process exits with its parent. This does not install a background service
or expose a new network listener. Unfinished document sessions are released at worker teardown.

## Native values and exact BSON

Native `database` configurations are not BSON document values. The codec rejects them in both
native and canonical modes; use explicit supported data values. See
[DATABASE_DECLARATIONS.md](DATABASE_DECLARATIONS.md) for configuration syntax.

Default encoding is native. Null, bool, UTF-8 strings (including embedded NUL values), nested
lists/dictionaries and generic binary subtype 0 map directly to Axon. Missing fields stay absent;
use dict->has to distinguish absence from present null. typeof now correctly reports binary
values as bytes; earlier code incorrectly returned null for that runtime kind.

Native Axon numbers become BSON doubles. Finite doubles and BSON integers within
+/-9007199254740991 read as numbers; larger integers fail instead of rounding or becoming strings.
Native inserts require an explicit _id. Auto-generated ObjectIds require canonical mode.
Projection excluding unsupported fields can intentionally select a supported native subset.

Use options.encoding="canonical_ejson" to exchange standard Extended JSON v2 wrappers as Axon
dictionaries/lists: $oid, $numberLong, $numberInt, $numberDecimal, $numberDouble, $date, $binary,
$timestamp, $regularExpression, $minKey and $maxKey. Exact integers/decimals remain strings inside
wrappers; canonical numeric values need explicit wrappers (except the standard timestamp/min/max
wrapper numeric payloads). No silent relaxed-mode fallback or contents-based encoding detection.
Native dictionaries resembling $oid wrappers stay ordinary dictionaries. Canonical mode rejects
literal BSON documents whose reserved wrapper keys would make a subsequent parse ambiguous.
Canonical mode is not a general raw-BSON backup API: document field ordering, duplicate keys,
deprecated/code types and malformed arrays are rejected or outside the documented representation.

Canonical results preserve supported BSON type identity. Native results preserve supported
values, not original BSON numeric width on a later write. Non-finite doubles, ObjectIds, dates,
Decimal128, UUID/other binary subtypes and timestamps require canonical mode. Deprecated BSON
code/undefined/symbol/DBPointer types are unsupported. Invalid UTF-8 and duplicate fields fail.
No new language scalar kind or Python object type is introduced. Python interop continues to
exchange its documented primitive/container types; functions are not stable dictionary reflection.

## Build the independent adapter

Windows MSYS2 UCRT64 prerequisites, after completing the normal full system update:

    pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-openssl

From Git Bash in the repository root:

    export PATH="/c/msys64/ucrt64/bin:$PATH"
    python tests/fetch_mongodb_prerequisites.py client --destination mongodb-prerequisites
    cmake -S mongodb-prerequisites/mongo-c-driver-2.5.8 -B build-mongodb-client-sdk -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$PWD/build-mongodb-client-sdk/sdk")" -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 -DENABLE_TESTS=OFF -DENABLE_EXAMPLES=OFF -DENABLE_STATIC=OFF -DENABLE_SHARED=ON -DENABLE_SASL=OFF -DENABLE_SSL=OPENSSL -DENABLE_SNAPPY=OFF -DENABLE_ZSTD=OFF -DENABLE_CLIENT_SIDE_ENCRYPTION=OFF -DENABLE_MONGODB_AWS_AUTH=OFF -DCMAKE_COMPILE_WARNING_AS_ERROR=ON -DMONGOC_OUTPUT_BASENAME=axon_mongoc_openssl -DBSON_OUTPUT_BASENAME=axon_bson
    cmake --build build-mongodb-client-sdk --parallel 4
    cmake --install build-mongodb-client-sdk
    export PATH="$PWD/build-mongodb-client-sdk/sdk/bin:$PATH"
    cmake -S adapters/mongodb -B build-mongodb-adapter -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe "-DCMAKE_PREFIX_PATH=$(cygpath -m "$PWD/build-mongodb-client-sdk/sdk");C:/msys64/ucrt64" -DAXON_WARNINGS_AS_ERRORS=ON
    cmake --build build-mongodb-adapter --config Release --parallel 4
    ctest --test-dir build-mongodb-adapter -C Release --output-on-failure
    cmake --build build-mongodb-adapter --config Release --target adapter_portable

The distinct Windows SDK basenames (axon_mongoc_openssl2/axon_bson2) avoid accidentally loading
an installed Schannel DLL with the same upstream version/name. These are upstream CMake naming
options, not source patches. The client remains outside the core and must remain installed.

Linux needs a separately installed shared OpenSSL-backed MongoDB C driver >=2.5,<3. If the distribution package
is older, explicitly fetch the pinned SDK through tests/fetch_mongodb_prerequisites.py client,
build/install it outside the core, and pass its prefix to the independent adapter's CMake. The
MongoDB workflow records complete pinned-source SDK build flags and SHA256 verification.
The core build never runs that prerequisite script or silently installs a database dependency.

## Acceptance

`examples/validation/mongodb_config.axon` needs no server, SDK or adapter; CTest executes it
alongside the existing suites. The independent adapter's codec tests exercise exact BSON types,
wrappers, binary, bad UTF-8, malformed values, depth/size and collision rejection.

`tests/run_mongodb_acceptance.py --axon <axon> --adapter <adapter> --config <profile.json>`
prepares an isolated cwd, unique collection names and runs examples/validation/mongodb.axon.
Use examples/config/mongodb.local.example.json as the direct connection profile. The example
asserts CRUD, aggregation, indexes, type conversions, parallel sessions and recovery; fixture-only
negative profiles add rejected credentials, refused endpoint, bad CA and wrong hostname tests.
No model output is simulated. The compact context is actual server aggregation output.

Use a disposable test database with appropriate permissions. The example deletes only the records
it created and removes its explicit index; two uniquely named empty collections and their default
_id indexes can remain in an operator-managed service. This is stated rather than silently dropping
collections or the operator's database. An owned fixture removes its whole temporary dbpath.

`tests/run_mongodb_fixture.py --mongod <mongod> --admin-helper <test-helper> --axon <axon>
--adapter <adapter> --tls` starts a separate loopback instance on an ephemeral port and temporary
dbpath. It bootstraps a temporary SCRAM user through the localhost exception, generates its own
OpenSSL configuration, a temporary CA and a distinct CA-signed server certificate (CA:FALSE,
serverAuth and a DNS or IP SAN). Reusing the CA certificate as the server leaf causes duplicate
certificate insertion in the Windows server TLS backend. No OS trust-store changes are needed.
The fixture tests verified TLS. It never reuses a service's existing
data path, password or port and stops only its own process. The helper is test-only and not installed.
Configure the three AXON_MONGODB_* fixture paths described in CMakeLists.txt to register mongodb.managed.

The dedicated GitHub workflow runs native Linux and Windows UCRT64 adapter/core/package acceptance.
A workflow definition is not an executed result. New platforms, server releases, replicas/Atlas,
Docker deployment and every future capability need their own acceptance before support claims.

## Primary references and pending work

- https://www.mongodb.com/docs/manual/reference/bson-types/
- https://www.mongodb.com/docs/manual/reference/mongodb-extended-json/
- https://www.mongodb.com/docs/languages/c/c-driver/current/get-started/
- https://www.mongodb.com/docs/manual/core/transactions-production-consideration/

Replica-set transactions and collection-level bulk writes are implemented in adapters >=0.2.0/0.3.0.
Next: change-stream/service
integration under their own contracts. No automatic RAG, embeddings, training, vector search,
GridFS, daemon, additional database engine or remote model provider is implied by this connector.

## OpenSSL 4.1 SDK source compatibility

The pinned SDK prerequisite is given a hash-guarded compatibility patch before its separate
build; see [CLIENT_COMPATIBILITY.md](https://github.com/axon-software-foundation/axon-core/blob/main/adapters/mongodb/cmake/CLIENT_COMPATIBILITY.md).
OpenSSL >=4.1 uses the verification-context API and checked ASN.1 length accessor. Earlier
OpenSSL branches remain unchanged. Warnings remain errors and TLS identity/chain checks remain
active. Existing failed builds can apply tests/patch_mongodb_client.py and resume.
Both DNS and IP certificate identities are exercised by owned real-service fixtures.

[Bulk write semantics, JSON examples and complete builds](MONGODB_BULK.md) cover the 0.3.0 adapter.
