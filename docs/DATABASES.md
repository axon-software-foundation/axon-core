# Native database adapters

This is the **unreleased source contract**. Existing beta.1 download assets do not acquire these
features until a new version is prepared, tested and published. `db->` is the common native module;
`sql->` remains a compatible alias for implemented SQL operations. Both use one runtime-local handle
and name registry. No DuckDB CLI, Python package, server or runtime DuckDB DLL is used.

## Common connections and capabilities

A configuration dictionary selects an implemented `driver`; it does not install a new adapter.
Direct `connect({})` still selects SQLite for compatibility. `flow.database` remains a map of
configuration aliases with explicit driver/database fields. Declarations and `validate` check
schemas without opening databases. Configurations may live in flows, main or functions.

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

The equivalent MODULES.md fence is executed by docs.examples; the complete standalone example is
`examples/validation/duckdb.axon`, executed by `cli.duckdb` and extracted-package acceptance.

| Operation | Contract |
| --- | --- |
| `db->validate(config)` | Pure driver-specific option validation; true or catchable SqlError |
| `db->connect(config)` | Open a runtime-local handle; common optional unique `name` |
| `db->connection(name)` | Look up an open handle across supported drivers |
| `db->is_open(handle)` | Check state; a closed valid handle returns false |
| `db->close(handle)` | Close once; true on success, false on repeated close |
| `db->capabilities(handle)` | Adapter capabilities; not filesystem permissions or a guarantee of dialect equivalence |
| `db->query(handle,sql,params=[],options={})` | List of row dictionaries |
| `db->execute(handle,sql,params=[],options={})` | rows, columns, changes, last_insert_id, in_transaction |
| `db->script(handle,sql,options={})` | Ordered statements and their metadata, without implicit atomicity |
| `db->begin/commit/rollback(handle)` | Explicit transaction control |
| `db->use(handle)` | Select the connection for existing `sql { ... }` blocks |

The alias `sql->` supports these calls too. `storage->query` remains compatible. Names and the
1024-open-connection cap are shared across drivers; names/capacity are reserved before filesystem
access, released after failed opens and reusable after close. Copied handle dictionaries refer to
the same resource. Handles do not cross processes or interpreter families and are not a security
boundary. The `db` identifier is not a new lexer keyword, but `db->` is now a native module namespace,
like `file->` and `sql->`; avoid agent names that collide with native module names.

Capability keys are `driver`, `sql`, `transactions`, `bound_parameters`, `query_limits`,
`cancellation`, `parquet`, `savepoints`. SQLite reports savepoints; this DuckDB adapter reports
Parquet and no savepoint support. Unknown operations/drivers/options fail instead of pretending to
work. MongoDB, DynamoDB, Redis, PostgreSQL and document/key-value operations are not implemented by
this patch. Future adapters can share lifecycle machinery while exposing their real capabilities;
no SQL-to-NoSQL translation is implied.

## DuckDB configuration

| Option | Default | Contract |
| --- | --- | --- |
| `driver` | explicit `"duckdb"` | Select this adapter |
| `database` | `":memory:"` | Private in-memory database or local file, relative to process cwd |
| `name` | empty | Optional shared-registry name |
| `readonly` | false | Existing file read-only; not valid for :memory: |
| `create` | true | With false, a file must exist before open |
| `threads` | 2 | Positive integer up to 1024, per database instance |
| `memory_limit` | `"256MB"` | Positive quantity with KB/MB/GB/TB units, e.g. `"512MB"` |

Empty/NUL paths, SQLite URI syntax and unknown/mistyped options fail. SQLite-only `foreign_keys`
and `busy_timeout` are not silently accepted for DuckDB. Memory/thread settings configure DuckDB's
own database instance, not a strict process RSS/thread cap. DuckDB uses a process-native instance
cache for same-file sessions; simultaneous sessions need compatible instance configuration. Separate
`:memory:` connections remain independent. DuckDB's own file-format/locking and multi-process write
restrictions apply; this is not a server or distributed database.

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

Core functions, JSON and Parquet are statically registered from the pinned upstream archives. CSV
and Parquet read/write acceptance uses generated local files, grouped queries and window ranking.
Automatic extension installation/loading is disabled on initial connections; no remote extension
manager or HTTP-filesystem component is linked by this build. The SQL session is not a sandbox:
local file access follows host permissions, and users must not execute untrusted SQL.

The example computes totals and selects a small ranked subset locally, then constructs a typed
context dictionary for optional agents. No model response or token-saving benchmark is fabricated.
RAG, automatic embeddings and training are separate roadmap work.

## Build, packaging and provenance

Linux/macOS use DuckDB 2.0.1 official static archives selected by native OS/architecture and
verified with SHA256 in cmake/Duckdb.cmake. Windows x64 MinGW instead builds the pinned official
source with the same compiler as Axon: upstream precompiled MinGW objects reference emulated-TLS
libstdc++ symbols removed by MSYS2 GCC 16. A static link group also rescans engine/extension
archives so cyclic references resolve. No private TLS replacement symbols are introduced.

`AXON_DUCKDB_BUILD_FROM_SOURCE` defaults to ON on Windows and OFF on Unix; Windows requires ON.
The isolated dependency build uses Release with upstream optimization flags even for an Axon Debug build, compiles only the
requested engine/core/JSON/Parquet targets, disables external extension/HTTP capabilities and
retains Axon's own warning policy. `AXON_DUCKDB_BUILD_JOBS` defaults to 2; the initial build takes
substantially longer and uses more disk than linking an archive. Later builds reuse the dependency.
Windows CI has a larger initial-build timeout and caches source/native outputs by configuration,
compiler version and CMake recipe hash. After changing a local compiler/toolchain, use a fresh
Axon build directory rather than retaining dependency objects from the previous compiler.

The source archive and tag commit are pinned in DuckdbSource.cmake. Source extraction includes
build inputs/configuration but excludes unused test data with symlinks, avoiding special Windows
symlink permissions. A source-build offline override is `AXON_DUCKDB_SOURCE_DIR` pointing to the
verified full source root; the Unix binary override remains `FETCHCONTENT_SOURCE_DIR_AXON_DUCKDB`.
Never point a source override at the CLI installation or a header-only archive.

Supported build selections remain Windows x64 MinGW, Linux x64/arm64 and macOS x64/arm64; these
selections do not establish tested support for every platform/distro. Binary size grows because
the engine and core/JSON/Parquet components are included. No CLI or runtime DuckDB DLL is needed.

Windows portable packages retain static runtime/OS-DLL import checks. Linux validation archives
still depend on system ABI/libstdc++/libcurl; no new cross-distribution compatibility promise is
made. macOS packaging and universal binaries remain pending. Native/package CI acceptance of the
new commit is required before publishing a new version. No version/tag/release is changed here.
The package includes docs, runnable acceptance and upstream licenses/notices.

Sources used for this implementation:

- https://duckdb.org/docs/2.0/clients/c/overview
- https://duckdb.org/docs/2.0/clients/c/prepared
- https://github.com/duckdb/duckdb/releases/tag/v2.0.1
- https://github.com/duckdb/duckdb/blob/v2.0.1/src/include/duckdb.h
- https://github.com/duckdb/duckdb/blob/v2.0.1/LICENSE

See INTEROP.md for the existing SQLite contract and PYTHON_INTEROP.md for external clients that
remain in isolated Python processes rather than becoming native handles.


Windows TLS background: https://www.msys2.org/news/#2026-05-11-native-thread-local-storage-tls-with-gcc-16

### Source-build diagnostics and compatibility patch

Axon and its source-built DuckDB dependency remain C++17. The isolated dependency uses
`-Werror` as well as its upstream enabled warning categories; Axon's normal strict policy
is unchanged. A fresh build must compile cleanly, independently of cache reuse.

Before configuring the pinned 2.0.1 source, `cmake/PatchDuckdbSource.cmake` verifies and
patches two internal headers. It replaces the reference aliases with a pointer-only wrapper
whose callable constraints are deferred until invocation, so forward-declared engine types
do not trigger C++17 `std::reference_wrapper` completeness-dependent introspection. It also
makes validity entry counting and full/tail-bit updates avoid unsigned overflow/underflow.
The patch retains upstream license headers, verifies both original and resulting hashes,
is idempotent, and rejects unreviewed source changes. An explicit offline source override
is patched in place, so use a dedicated copy of the pinned source tree.

Changing this recipe requires one dependency rebuild. Subsequent unchanged builds reuse
objects; unchanged configuration preserves the generated options timestamp. Deleting the
entire build directory causes a fresh source build. Cache reuse does
not suppress or correct diagnostics. Windows CI keys include the patch contents. Source
builds add `db.duckdb.validity`, covering forward references, conversions, callable behavior,
concurrent reference reads, mask boundaries, preserved tail bits and maximum-sized entry
count arithmetic without attempting huge allocations.

The compatibility script can also recover the exact hash-identified EntryCount-only state
left by the previous script failing during verification. It does not accept arbitrary edits.
Replacement strings encode tabs/newlines inside quoted strings; editing the script's indentation
or saving it with CRLF does not change the patch bytes. Both results are verified in memory and
as staged files before per-file replacement. Already patched headers retain their timestamps.
The final patched header hashes and C++17 engine behavior remain unchanged by this build-script fix.

Windows patch output is explicitly binary LF. Both in-memory and on-disk SHA256 checks remain
mandatory: a successful string hash alone does not establish the bytes written by a text-mode
stream. The staged writer expands a single placeholder, preserves literal C++ text and accounts
for CONFIGURE's template-line terminator so it does not add a blank line. This is a build-script
correction; the pinned original and final source hashes remain unchanged.
