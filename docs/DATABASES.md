# Database connections and external adapters

Native named database configurations are an additive current-source feature; see [DATABASE_DECLARATIONS.md](DATABASE_DECLARATIONS.md).
Existing dictionary/JSON connection APIs remain supported. `database.declarations` validates the
new contract with real SQLite and LF/CRLF source copies; external services remain separately installed.

This is the unreleased source contract. Published beta.1 downloads retain their original scope.
`db->` is the common facade; `sql->` and `storage->query` remain compatible. SQLite is embedded. PostgreSQL service connections use another optional external adapter; see
[POSTGRESQL.md](POSTGRESQL.md) and [external-service responsibilities](EXTERNAL_SERVICES.md).
DuckDB runs in the separately installed **axon-db-duckdb** executable: the core build never
fetches, compiles, links or packages its engine. The ordinary `duckdb.exe` CLI is not this adapter.
No Python runtime is required by the adapter.

## Configuration and discovery

Configurations can live in flow dictionaries, main or functions. A flow's contextual `database`
property is a dictionary of aliases, each with explicit `driver` and `database`. It does not open
connections implicitly. `db->validate(config)` checks schema only, without inspecting PATH or
opening files/processes. `db->connect(config)` then resolves and validates the external executable,
starts a private child session, verifies protocol compatibility and opens a real database.

```axon
flow Data {
    debug=false
    database={"analytics":{"driver":"duckdb","database":":memory:","threads":2,"memory_limit":"128MB"}}
}
main {
    connection=db->connect(Data.database["analytics"])
    rows=db->query(connection,"SELECT $value AS answer",{"value":42})
    if rows[0]["answer"]!=42 { raise "Database result mismatch" }
    db->close(connection)
}
```

The DuckDB adapter is resolved in this order (PostgreSQL uses the corresponding
AXON_POSTGRESQL_ADAPTER/axon-db-postgresql discovery; see POSTGRESQL.md):

1. Explicit `executable` in the connection configuration, as a path or PATH command name.
2. `AXON_DUCKDB_ADAPTER` environment variable when the explicit key is absent.
3. `axon-db-duckdb` on PATH (`.exe` on Windows).

Paths containing spaces/Unicode are supported; commands are launched directly with quoted
arguments, without a shell. An empty configured executable is an error, not a fallback. Install
an adapter from a trusted source: discovery/protocol negotiation is not binary authentication.
Axon never auto-installs it or silently switches to Python, the DuckDB CLI or a fake engine.

Missing executables, startup failures, incompatible protocols and database errors are catchable.
For example, the following works without DuckDB installed:

```axon
main {
    try { db->connect({"driver":"duckdb","executable":"axon-adapter-deliberately-missing-9b06889"}) }
    catch err { print(err) }
    local=db->connect({"driver":"sqlite","database":":memory:"})
    print(db->query(local,"SELECT 42 AS answer"))
    db->close(local)
}
```

See `examples/validation/external_data_errors.axon` for asserted missing-dependency tests and
`examples/validation/duckdb.axon` for twelve groups against the real installed adapter.

## Common API

| Operation | Contract |
| --- | --- |
| `db->validate(config)` | Pure driver-specific option validation; true or catchable SqlError |
| `db->connect(config)` | Open a runtime-local handle; optional unique `name` |
| `db->connection(name)` | Look up a registered named handle; check state with is_open |
| `db->is_open(handle)` | False for a closed connection or a lost external process |
| `db->close(handle)` | Close once; false on repeated close; also release a lost session's handle |
| `db->capabilities(handle)` | Actual driver capabilities and execution mode |
| `db->query(handle,sql,params=[],options={})` | List of typed row dictionaries |
| `db->execute(handle,sql,params=[],options={})` | rows, columns, changes, last_insert_id, in_transaction |
| `db->script(handle,sql,options={})` | Ordered statements and metadata with driver-native batch semantics; use explicit transactions |
| `db->begin/commit/rollback(handle)` | Explicit transaction control |
| `db->use(handle)` | Select the connection for existing `sql { ... }` blocks |

Names and the 1024-open-connection cap are shared across drivers. Reservations occur before
opening and are released on failure/close. A failed DuckDB connect does not consume a name or
break SQLite. Copied handles refer to the same resource; handles cannot cross interpreter families
or processes and are not a security boundary. `db` remains an ordinary identifier, but `db->`
is a native module namespace, like `file->` and `sql->`.

The existing capability keys are `driver`, `execution`, `sql`, `transactions`, `bound_parameters`, `query_limits`,
`cancellation`, `parquet`, `savepoints`. Additional keys are `documents`, `aggregation`,
`bulk_write`, `indexes`, `canonical_ejson`, `change_streams`; unsupported features are false. Execution is `embedded` for SQLite and `external_process`
for DuckDB and PostgreSQL. Capabilities describe the driver, not connection health. SQLite reports savepoints; this DuckDB adapter reports Parquet but not savepoints.
MongoDB document operations use an optional external adapter; see [MONGODB.md](MONGODB.md).
Redis and DynamoDB remain future adapters. PostgreSQL is implemented in unreleased source
with native $1 positional bindings, external service/client requirements and its own dialect/type contract. Shared lifecycle machinery does
not mean translating SQL into NoSQL or accepting every backend operation.

## DuckDB options

| Option | Default | Contract |
| --- | --- | --- |
| `driver` | explicit `"duckdb"` | Select the external adapter |
| `database` | `":memory:"` | Private in-memory database or local file, relative to caller cwd |
| `executable` | environment/PATH | Independently installed protocol adapter, not the DuckDB CLI |
| `name` | empty | Optional shared-registry name |
| `readonly` | false | Existing file read-only; invalid for :memory: |
| `create` | true | With false, a file must already exist |
| `threads` | 2 | Positive integer up to 1024, per engine database instance |
| `memory_limit` | `"256MB"` | Positive quantity with KB/MB/GB/TB units |

Empty/NUL database paths, SQLite URI syntax and unknown/mistyped options fail. SQLite-only
`foreign_keys`/`busy_timeout` are not accepted for DuckDB. Memory/thread settings are engine
budgets, not strict OS process caps. Canonical executable paths share one private worker within
an interpreter family. That worker caches same-file engine instances; simultaneous sessions need
compatible instance settings. Separate :memory: connections remain independent. DuckDB's file
locking and multi-process write restrictions apply. This is not a distributed database server.

## SQL parameters and values

Use bound data, never concatenate external input into SQL. Lists bind positional `?`/`$1`
parameters; dictionaries bind DuckDB `$name` parameters using `name` or `$name` keys. SQLite's
`:name`/`@name` spelling is not rewritten into DuckDB SQL. Missing/extra parameters and nonscalar
bound lists/dictionaries fail. SQL syntax/dialects retain each engine's semantics.

| Native result | Axon value |
| --- | --- |
| NULL | null |
| BOOLEAN | bool |
| signed/unsigned integers, including HUGEINT | number within +/-9007199254740991; otherwise exact decimal string |
| FLOAT/DOUBLE | finite number; non-finite values fail |
| DECIMAL | Exact scaled decimal string, including trailing zeros |
| VARCHAR | string with explicit byte length |
| BLOB | bytes, including empty blobs |
| Other types, including dates and nested values | Explicit CAST to VARCHAR or `to_json(... )::VARCHAR`; unsupported direct conversions fail |

Inputs accept null, bool, finite number, string and bytes. Serialize nested values deliberately.
The adapter uses the stable C API with deprecated/unstable API declarations disabled. `changes` is
DuckDB's reported changed-row count; it can differ from SQLite, including for RETURNING statements.
`last_insert_id` is null: use explicit keys, sequences or `INSERT ... RETURNING`. Successful empty
results remain empty lists; errors do not become fake results.

## Transactions, limits and cancellation

Use the begin/commit/rollback methods for DuckDB transactions. Raw transaction-control SQL is
rejected by this adapter; SQLite's existing raw transaction/savepoint behavior is unchanged. This
explicit boundary avoids guessing native transaction state from SQL text. A branch owns its
transaction; sibling branches cannot use that connection until completion. Unfinished branch
transactions roll back on interpreter destruction, and close rolls back pending work. Constraint
errors may leave DuckDB transactions aborted: explicitly rollback before continuing.

A connection serializes calls; independent sessions can run on real parallel branches. File locks,
transaction conflicts and engine worker scheduling may still limit throughput. Scripts execute in
order, without implicit rollback of earlier statements. SQL calls can have side effects; an error
while converting/materializing a result does not promise that earlier writes or external file writes
were undone. Applications must choose transaction boundaries deliberately.

Query/script options match the existing SQL contract: positive timeout seconds (default 30,
maximum 3600), max_rows (default 10000, max 1000000), max_bytes (default 8 MiB, max 64 MiB).
Limits are cumulative across a script. They bound rows/cell and key payload transferred into Axon,
not every SQLite/DuckDB allocation. DuckDB materializes its native result before chunk conversion;
use SQL filters, aggregation and LIMIT to avoid oversized engine results. Its memory_limit is a
separate engine budget and may not cover all allocations. SQL text is limited to 1 MiB and parameter counts to 10000.

Waiting for a connection lock checks the inherited budget. A per-request interrupt watcher calls
DuckDB's thread-safe interrupt function on expiry/cancellation and joins before another call can
use the connection. Parent budgets cannot be extended; local timeouts are catchable while the
parent remains active. Native filesystem open/close or third-party operations may not respond
immediately: these remain cooperative budgets, not hard real-time guarantees.

## Local analytics and compact model context

The separate adapter registers core functions, JSON and Parquet from its pinned engine archives. CSV
and Parquet read/write acceptance uses generated local files, grouped queries and window ranking.
Automatic extension installation/loading is disabled on initial connections; no remote extension
manager or HTTP-filesystem component is linked by this build. The SQL session is not a sandbox:
local file access follows host permissions, and users must not execute untrusted SQL.

The example computes totals and selects a small ranked subset locally, then constructs a typed
context dictionary for optional agents. No model response or token-saving benchmark is fabricated.
RAG, automatic embeddings and training are separate roadmap work.

## Process and protocol contract

The optional executable is supervised as a child process, not a daemon installed by Axon. It
exits with its parent; host cleanup terminates its process group/Windows job and removes the
private session directory. A healthy worker may remain alive until interpreter-family teardown
to reuse its engine across explicit connections. No port is opened and no background service is
registered. Independent requests/connections may overlap; each connection still serializes its
operations and retains transaction ownership rules.

Protocol `axon.db/1` uses atomic per-request JSON files in an owner-private temporary directory.
All values are tagged, including bytes encoded as hex, preventing collisions with user dictionary
keys. Request/owner IDs are decimal strings; responses are correlated by ID. Wire values are
limited to 60 nesting levels and frames to 512 MiB, in addition to SQL row/byte limits. Wire
encoding is larger than the SQL payload; prefer SQL filtering and aggregation for large data.
This first protocol favors portable correctness and recoverable framing over zero-copy bulk
transfer. Arrow/streaming transports remain possible future versions, not current capabilities.

The worker has 8 request threads and at most 128 admitted requests; additional pending requests
remain subject to host deadlines. Local query deadlines/parent cancellation create a targeted
cancel marker. If the worker fails to acknowledge within 2 seconds, Axon kills it and invalidates
all sessions sharing it. Startup has a 30-second budget, shortened by the parent. Diagnostic
output is capped at 64 KiB per stream. These are supervised/cooperative guarantees, not hard
real-time deadlines for OS I/O. SQL budgets also cover IPC waiting.

A lost process is never replaced transparently for an existing handle. Close stale handles and
connect explicitly again; named handles must be closed before their name is reused. Axon never
replays SQL after a timeout/crash: the outcome of an interrupted write/COMMIT can be uncertain.
Applications must decide recovery using transaction boundaries and business-level idempotency.
One worker failure can affect its other sessions; using another adapter executable path is not
a substitute for a designed tenant-isolation boundary. The executable and SQL follow host user
permissions and are not a sandbox.

## Builds and tests

The root build has no DuckDB SDK options or engine dependency. `BUILD_TESTING=ON` always runs
missing-executable/protocol/process fault tests without installing DuckDB. Its fake executable
exists only in tests and is never installed or packaged.

To test real DuckDB, build/install the independent component described in
[adapters/duckdb/README.md](../adapters/duckdb/README.md), then configure the core with
`AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE` pointing to that executable. This enables `db.duckdb`
and `cli.duckdb` against the real engine. It does not link or copy the executable into Axon.
The normal CI matrix stays engine-free. A separate workflow builds/packages the optional adapter
and runs real core integration acceptance with the extracted executable.

Base archives contain neither the adapter nor DuckDB licenses/binaries. The separate component
archive retains its engine notices and checksum. Linux archives retain native ABI dependencies;
macOS packaging/universal binaries remain pending. No VERSION, tag, release or existing asset is
changed by this work. See VALIDATION.md for evidence and platform limits.

## Non-relational implementation contract

MongoDB CRUD, aggregation and indexes are implemented in unreleased source through an
independent adapter; [MONGODB.md](MONGODB.md) is the implemented contract. The
[non-relational proposal](proposals/NONRELATIONAL_DATA.md) defines the shared facade,
external-service boundary, native/canonical type exchange and required real-service tests.
MongoDB adapter >=0.2.0 implements replica-set transactions under the
[transaction contract](MONGODB_TRANSACTIONS.md); collection-level bulk writes use [MONGODB_BULK.md](MONGODB_BULK.md); change streams remain pending. Generic dictionary
presence is available independently through [dict->has](DICTIONARIES.md).

## Cross-engine acceptance

The [four-engine guide](DATA_LAYER_ACCEPTANCE.md) constructs all independent adapters and composes
SQLite, DuckDB, PostgreSQL and MongoDB in one runnable Axon program. Local joins/context preparation,
exact values, independent parallel reads and explicit rollback/compensation preserve each backend's
semantics. A shared connection API does not provide cross-engine atomicity or auto-install services.
