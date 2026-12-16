# MongoDB bulk writes

Implemented in unreleased source with independent adapter 0.3.0. Axon VERSION and published
assets are unchanged. The operator installs/configures the MongoDB service, users, network,
TLS and the external client SDK. Neither SDK, adapter nor server enters the base core build.
This uses collection-level bulk APIs supported by MongoDB 7.x; it does not require the newer
MongoDB 8 client-level multi-namespace bulk protocol.

## Call and models

`db->bulk_write(connection, collection, operations, options={})` accepts one collection and
1..1000 operation descriptors. Each descriptor has exactly one model key and a dictionary body.
No new language syntax, mongo-> namespace, SQL translation or embedded Python is introduced.

| Model | Required fields | Optional fields |
| --- | --- | --- |
| insert_one | document dictionary | None |
| update_one | filter and update dictionaries | upsert bool |
| update_many | filter and update dictionaries | upsert bool |
| replace_one | filter and replacement dictionaries | upsert bool |
| delete_one | filter dictionary | None |
| delete_many | filter dictionary | None |

Unknown models/fields/options and invalid types fail. Update documents use MongoDB update
operators, not pipelines or replacement documents. Server-side $where/$function/$accumulator
operators are rejected recursively in filters/updates. There is no authorization/query sandbox:
permissions and the scope of a many-write filter remain the application's responsibility.
Native inserts and replacements require an explicit _id. Canonical inserts can generate
ObjectIds; upsert=true requires canonical_ejson, matching individual document operations.
The original BSON conversion/depth/document limits remain in force.

`operations` is an ordered Axon list. Sort-like BSON key ordering is not relevant to descriptor
ordering: each descriptor contains one model. The driver prevalidates every descriptor and
adds every operation to the native bulk object before invoking execute exactly once. A local
preflight error writes none of that batch; server-side constraints/permissions/data-dependent
errors still require execution. Earlier operations or earlier transactions are not rolled back
by local batch validation.

## Options and budgets

| Option | Default / contract |
| --- | --- |
| ordered | true; bool. Stop at the first write error. False permits continuation without promising execution order or parallelism |
| encoding | native or canonical_ejson, as for individual operations |
| timeout | 30s, >0 and <=3600; bounded by inherited host deadlines |
| max_rows | 10000; for bulk metadata, input model count must fit this budget before dispatch |
| max_bytes | 8 MiB, <=64 MiB; conservative response-metadata reservation checked before dispatch |

The hard input cap is 1000 models and 8 MiB of encoded filter/document payload plus reserved
per-model framing. Request limits count encoded BSON; response budgets count typed-wire JSON.
Metadata reservation includes fixed framing/model overhead and prospective identifiers. For
upserts it conservatively includes the model body because the filter/update can supply an exact
identifier. Low budgets can therefore reject a batch whose eventual response would be smaller.
The core rejects malformed/empty/oversized model lists before IPC; the adapter repeats that
check. No input is silently chunked, truncated or replayed by Axon. The SDK may split native wire batches.

max_rows limits metadata/model count, not the number of database documents changed by update_many
or delete_many. Budgets are not a hard OS memory cap or a bound on all server-side work. Native
socket settings and supervised host deadlines apply to execution; cancellation may terminate the
worker and invalidate its other sessions. No unsupported per-write-entry maxTimeMS is added.
A timeout/cancellation after dispatch can leave writes applied without a result; reconcile first.

## Results and partial outcomes

A normal return is a dictionary. Always inspect ok: a confirmed indexed write error returns
ok=false and does not throw away the safely available result. Validation errors, failed commands,
write-concern failures, transport loss or unusable/incomplete result metadata raise DataError;
post-dispatch failures are conservatively reported as unknown outcomes, not successful partial batches.

| Field | Meaning |
| --- | --- |
| ok | No indexed write errors were reported |
| acknowledged | true: the result envelope is based on acknowledged command replies, including known indexed errors |
| ordered / operation_count | Requested ordering policy and original model count |
| inserted_count / matched_count / modified_count / deleted_count / upserted_count | Aggregate document counts reported by confirmed server replies, not per-model counts |
| inserted_ids | [{index,id}, ...] for confirmed inserts; an inserted record may subsequently be deleted by another model |
| upserted_ids | [{index,id}, ...] for confirmed upserts |
| write_errors | [{index,code}, ...]; original zero-based model indexes, no raw server messages or document bodies |
| completed_indexes | Models completed without an indexed write error; a no-match update/delete can be completed with zero changed documents |
| skipped_indexes | The unattempted suffix after an ordered write error; empty after a confirmed unordered run |
| in_transaction | The batch used an existing explicit transaction session |
| transaction_failed | A known indexed error marked that active transaction failed; rollback is required |

Indexed lists are sorted by original model index. Individual matched/modified/deleted counts
are not invented: the classic SDK does not report them reliably per model. Aggregate counts
can exceed model count for many-write models. The adapter observes original acknowledged
command replies, accumulates checked exact integer counts (<=2^53-1), and does not trust the
classic SDK's potentially narrowing 32-bit counters for these document totals.

Outside a transaction, a batch is not atomic. A failed update_many/delete_many model can itself
have changed some documents; a write-error index does not mean zero effects for that model.
Server-reported counts need not enumerate every effect of a failed many-write model. Use them
as reported confirmations, not a complete database reconciliation. ordered=true stops later
models but does not undo the successful prefix or partial effects of the failing model.
The Axon example explicitly exercises a type-error midway through update_many and inspects state.

The SDK aggregate can retain an earlier indexed error while a later command loses its connection.
The adapter also monitors per-command failures, so that case raises an unknown-outcome DataError
instead of incorrectly declaring every other index completed. Raw reply/credential values are
not printed. Native callbacks are scoped to the serialized client execution and never throw
through the C ABI. Counts or conversion/budget failures after execution are unknown outcomes.

No automatic application write replay/reconnect-and-retry is enabled. retryReads/retryWrites
remain false. Do not retry an entire partial or uncertain batch: stable identifiers and explicit
reconciliation are needed. The caller may close/reconnect before inspecting database state.
Transactions retain libmongoc's separately documented commit/abort command retry behavior.

## Transactions and parallelism

A compatible replica set is required for explicit transactions, not for standalone bulk writes.
Begin before calling bulk_write; CRUD/bulk operations share the same explicit client session.
Only ordered=true is accepted inside a transaction. Successful counts remain uncommitted until
commit. Any adapter-received bulk failure or known indexed error marks the transaction failed;
further document operations and commit are rejected until rollback/close. Some command-level
transaction failures raise DataError instead of returning an indexed-error envelope.

Existing branch ownership, unfinished-owner abort and close semantics are preserved. A sibling
cannot use an active owner's connection. Independent connections can execute bulk operations
in native parallel branches. ordered=false does not itself create a language parallel block.
No implicit transaction, implicit commit or implicit rollback of a batch is added.

## Adapter compatibility

Adapter 0.3.0 advertises mongodb.bulk_write.v1 in the optional axon.db/1 readiness features.
The core reports capabilities.bulk_write=false for older adapters and rejects unsupported
requests locally without killing them. Transaction eligibility still depends on both adapter
support and cached deployment metadata. SQL drivers report unsupported document/bulk capability;
no SQL signatures or shared handle/name lifecycle changes are introduced.

## Complete Windows build and acceptance

Use the installed MSYS2 UCRT64 GCC/CMake/Ninja/Python/OpenSSL tools. Start Git Bash in the source
repository root. External SDK version 2.5.x >=2.5,<3 and the OpenSSL backend remain the same;
there is no need to rebuild a compatible installed SDK merely to upgrade the adapter to 0.3.0.

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
export AXON_MONGODB_CLIENT_PREFIX="$(cygpath -m "$(cygpath -u "$LOCALAPPDATA")/Axon/clients/mongodb/2.5.8-openssl")"
export PATH="$(cygpath -u "$AXON_MONGODB_CLIENT_PREFIX")/bin:$PATH"
```

Only if the client SDK installation/build/source was deleted, reconstruct it completely. The
existing prerequisite command verifies the archive and applies the reviewed OpenSSL patch:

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

Build/test/package the independent adapter, including from an empty build directory:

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

Build/test/package the core and owned fixtures. Verify the server executable location; the
fixture uses temporary data/users/keyfiles/ports and never the installed service's data path:

```bash
export AXON_MONGODB_SERVER="C:/Program Files/MongoDB/Server/9.0/bin/mongod.exe"
test -f "$AXON_MONGODB_SERVER" && "$AXON_MONGODB_SERVER" --version

cmake -S . -B build-mongodb-bulk -G Ninja \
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
&& cmake --build build-mongodb-bulk --config Release --parallel 4 \
&& ctest --test-dir build-mongodb-bulk -C Release --output-on-failure \
&& cmake --build build-mongodb-bulk --config Release --target axon_portable --parallel 4
```

The full suite must include the two new tests. Verify them explicitly; --no-tests=error prevents
an absent registration from looking like a successful acceptance:

```bash
ctest --test-dir build-mongodb-bulk -C Release \
  -R '^mongodb\.bulk$' --verbose --no-tests=error
ctest --test-dir build-mongodb-bulk -C Release \
  -R '^mongodb\.bulk_transactions$' --verbose --no-tests=error
```

The replica fixture alone enables test commands and arms real insert/update network failures.
It does not arm failpoints on your existing service. The helper remains test-only and uninstalled.
See [the transaction guide](MONGODB_TRANSACTIONS.md) for full Linux client/adapter/core construction;
its extracted adapter paths have also been updated to 0.3.0.

## Direct MongoDB-only example with JSON

From the repository/package root, retain an already customized ignored local profile. Set a URI
for your disposable test database and correct authentication/TLS; database in a URI must match
database in the JSON. URL-encode credential components and keep them outside git:

```bash
if [ ! -f examples/config/mongodb.local.json ]; then
  cp examples/config/mongodb.local.example.json examples/config/mongodb.local.json
fi
export AXON_MONGODB_URI='mongodb://127.0.0.1:27017/?directConnection=true'
./build-mongodb-bulk/axon.exe run examples/validation/mongodb_bulk.axon
```

The source is [mongodb_bulk.axon](../examples/validation/mongodb_bulk.axon). It uses only Axon and MongoDB; no SQL,
SQLite, Python block or LLM is needed. Twelve groups cover all six models, ordered/unordered
errors, many-model partial effects, original indexes, BSON/IDs/binary/upserts, preflight, 1000/1001
model boundaries, BSON/metadata limits, independent parallel sessions, transaction ownership,
rollback and cleanup. Standalone runs explicitly skip groups 09-11; the managed replica test
executes those groups. It prints a unique collection and deletes only its generated records
on success. Empty collections/default indexes can remain; failed runs can leave test data.

mongodb_bulk_uncertain.axon is fixture-only and needs the generated private case JSON. It tests
a failed first insert and an earlier duplicate followed by a failed update, with no replay and
explicit reconciliation. Do not run it manually against an operator-managed service.

## Scope and remaining work

Bulk writes target one collection per call. Cross-namespace client bulk, update pipelines,
per-model collation/hints/array filters, change streams, GridFS and public metrics APIs remain
separate work. Base SDK/runtime/service boundaries and the published release scope are unchanged.
Native platform CI, exact-commit extracted-package acceptance and additional engine/deployment
versions still need their own evidence before publication.

Primary references:

- https://mongoc.org/libmongoc/current/mongoc_bulk_operation_execute.html
- https://mongoc.org/libmongoc/current/mongoc_collection_create_bulk_operation_with_opts.html
- https://mongoc.org/libmongoc/current/mongoc_client_set_apm_callbacks.html
- https://www.mongodb.com/docs/manual/core/bulk-write-operations/
