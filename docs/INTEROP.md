# Interoperability and native SQL

The interoperability goal is to make Python, SQL and host shells usable from ordinary Axon programs,
not only inside agents/tasks. Implementation and acceptance proceed in independent blocks.
Embedded SQLite and optional external DuckDB/PostgreSQL connections are implemented in source.
See [DATABASES.md](DATABASES.md) for the shared db-> API and separate adapter prerequisite.
See POSTGRESQL.md for the external server/client prerequisites. External
Python now has explicit inputs, typed returns and independent child processes; shell shares the
controlled process backend. See [PYTHON_INTEROP.md](PYTHON_INTEROP.md) for the complete contract.

## Connection contract

`sql->connect(config)` returns a runtime-scoped connection handle. Configuration may be a native top-level database declaration or an existing dictionary/JSON value.
Dictionaries may be constructed in a function, main or a flow registry; native declarations are top-level. Opening a connection
is explicit; a flow configuration does not open a database automatically. Keep live resource creation
inside executable code so it runs under the flow's execution budget.

```axon
flow Data {
    debug=false
    database={"primary":{"driver":"sqlite","database":":memory:","name":"primary"}}
}
func open_database(config) { return sql->connect(config) }
main {
    db=open_database(Data.database["primary"])
    rows=sql->query(db,"SELECT ? AS answer",[42])
    print(rows[0]["answer"])
    sql->close(db)
}
```

See `examples/validation/sqlite.axon` for the automatically executed example. This document's code
is illustrative; the equivalent MODULES.md fence is also executed by docs.examples.

| Configuration key | Default | Contract |
| --- | --- | --- |
| `driver` | `"sqlite"` | SQLite options below; DuckDB/PostgreSQL use separate adapters (DATABASES.md, POSTGRESQL.md); unknown drivers raise SqlError |
| `database` | `":memory:"` | Database file path, relative to the process working directory, or a private in-memory database |
| `name` | empty | Optional unique name while open, for `sql->connection(name)` |
| `readonly` | `false` | Open the file read-only |
| `create` | `true` | Allow creation when writable; ignored for read-only opens |
| `foreign_keys` | `true` | Enable SQLite foreign-key enforcement |
| `busy_timeout` | 5 seconds | Positive finite per-lock retry budget, at most 3600; request/parent deadlines still apply |

Unknown keys/types are errors. NUL in paths/names is rejected. Empty paths and SQLite `file:` URI
mode are rejected. This first contract uses explicit named fields, not an engine-specific connection
string parser. Future drivers will extend configuration deliberately rather than silently accept
credentials/options that are not used. It is not an SQLAlchemy URL API.

A handle can be passed as a function/task/agent argument or looked up by name from the same interpreter
family. Parallel branch snapshots share its underlying connection registry. Handles are process-local
resources, not serializable connections or a security boundary; copying the visible dictionary is not
an independent connection. Another SqlRuntime cannot use the handle. Closing removes its name, and a
later connection may reuse that name. At most 1024 open connections are retained by a runtime registry;
closed handles do not consume registry entries. Connection names and capacity are reserved before
opening a database; simultaneous opens with the same name have one winner. A rejected duplicate
or capacity overflow does not create its requested file. A failed open releases its reservation,
so a later attempt may reuse the name/capacity. This does not guarantee that every OS-level failure
removes a file that SQLite itself already opened or created.

## Contextual flow.database registry

Inside a flow, `database` is a contextual reserved property: its value must be a dictionary mapping
non-empty aliases to connection-configuration dictionaries. Every flow configuration must explicitly
contain `driver` and `database`; sqlite, duckdb, postgresql and mongodb configurations are supported. The ordinary connection
options above are checked by the same pure schema validator used by connect. Unknown options, invalid
types/paths and unsupported drivers raise FlowDatabaseError with the flow/alias context before main runs.
This is schema validation, not a connectivity, permission or credential test.

One database property is allowed per flow, with any number of aliases, including an empty registry.
Flows without a declaration expose an empty dictionary; the active flow does not inherit a previous
flow's database registry. Named flows retain independent registries even when they use equal aliases.
`FlowName.database["alias"]` selects configuration; `flow.database` refers to the current active flow's
registry under the existing flow-selection semantics. This change does not implement full multi-flow
invocation/ownership. A missing dictionary key returns null under existing Axon lookup semantics;
passing it to connect raises an error instead of silently choosing a default database.

Literal duplicate database declarations, alias keys and configuration keys are parser errors, so
`axon check` rejects them. Other configuration type/value checks run during declaration evaluation in
`axon run`; `check` is still a syntax checker, not a complete semantic/type checker. For configurations
built dynamically, ordinary dictionary construction semantics apply before the resulting values are
validated. Expressions in declarations still follow normal Axon evaluation; the runtime itself never
automatically opens their configuration recipes or reserves their names.

Outside a flow declaration, database remains an ordinary identifier, function parameter or dictionary
field. It is not added as a globally reserved lexer keyword. Creating a configuration inside main or a
function remains valid; direct sql->connect calls retain their previous defaults, including an empty
configuration selecting a private in-memory SQLite database.

Aliases are recipes, not live connection names or singleton handles. Reusing an unnamed recipe can open
independent connections, including from parallel branches. A configuration's optional name still belongs
to the runtime's live connection registry and must be unique while open; flow aliases do not add an
implicit namespace to it. Closing a handle does not remove its configuration. Opening an in-memory
configuration again creates a fresh database.

`sql->validate(config)` returns true for a valid direct connection configuration and raises a catchable
SqlError otherwise, without opening a database, reserving a name or checking filesystem availability.
It shares the exact option validation used by connect. Validation does not accept connection handles as
configuration and does not activate pending drivers.

### Migration from the first SQLite patch

The earlier flat `flow F { database={"driver":"sqlite","database":":memory:"} }` shape is rejected.
Wrap it as `flow F { database={"primary":{"driver":"sqlite","database":":memory:"}} }`, then open
`F.database["primary"]`. Direct calls such as `sql->connect({"driver":"sqlite","database":":memory:"})`
are unchanged. The SQLite examples, the maintainer's extended sqlite_test.axon and checked Markdown
examples are migrated together.

## SQL operations

| Call | Result / behavior |
| --- | --- |
| `sql->validate(config)` | Pure configuration validation; true or catchable SqlError |
| `sql->connect(config)` | Open and return a connection handle |
| `sql->connection(name)` | Look up an open named connection |
| `sql->is_open(db)` | Boolean for a handle from this runtime |
| `sql->close(db)` | Close, rolling back an unfinished transaction; true once, false if already closed |
| `sql->query(db, statement, params=[], options={})` | List of row dictionaries |
| `sql->execute(db, statement, params=[], options={})` | Dictionary with rows, columns, changes, last_insert_id and in_transaction |
| `sql->script(db, text, options={})` | Execute multiple statements in order; list of their execute-style results |
| `sql->begin(db)`, `sql->commit(db)`, `sql->rollback(db)` | Explicit transaction control; return true on success |
| `sql->use(db)` | Select the connection for sql blocks in the current lexical environment |
| `storage->query(db, statement, params=[], options={})` | Alias for sql->query; the old query-without-connection placeholder is removed |

Both query and execute accept one statement, and reject a second before executing the first.
Trailing whitespace, empty semicolons and SQLite line/block comments are accepted. Extra SQL is
rejected without preparing the trailing statement: some PRAGMAs otherwise change settings during
preparation. Prepare-time PRAGMAs in the first statement are also deferred until the complete input
passes this guard. Valid PRAGMA calls and trigger bodies retain their normal SQLite behavior.
This is a statement-count guard, not a sandbox or a blanket guarantee that every failing SQL call
has no side effects (for example, result-limit failures after DML). Scripts deliberately retain
ordered multi-statement execution.

They may execute statements with side effects; query merely returns the rows directly. Use execute
when you need metadata. `changes` is the total-changes delta for this statement, including trigger or
foreign-key effects. `last_insert_id` is the connection's last insert rowid, not proof that the current
statement inserted a row. Duplicate column names are rejected; assign aliases explicitly.

Parameters are bound through SQLite's C API, not interpolated into code. A list binds positional
parameters. A dictionary binds named parameters, using their exact names (including `:`, `@`, `$`)
or the unprefixed name. Missing/extra parameters fail. Lists/dictionaries cannot be bound as cell
values: serialize them deliberately if the schema stores JSON. `script` and raw blocks do not accept
parameter interpolation; use query/execute with bound parameters for external data.

## Values and limits

SQL NULL becomes Axon null. TEXT becomes string, BLOB becomes bytes (including empty BLOBs), finite
REAL becomes number. INTEGER values in +/-9007199254740991 become numbers; larger signed 64-bit
integers become decimal strings to preserve precision in Axon's double-based number representation.
Axon boolean parameters bind as 0/1; SQLite does not preserve a separate boolean result type.
An empty row list is a successful empty result; a failure raises SqlError, never a fake empty list.
Non-finite inputs/results raise errors.

Query/script options are:

- `timeout`: positive finite seconds, default 30, maximum 3600; cannot extend a parent deadline.
- `max_rows`: positive integer, default 10000, maximum 1000000.
- `max_bytes`: positive integer, default 8 MiB, maximum 64 MiB; counts materialized cell payloads
  and column/key bytes, not every allocator/SQLite working-memory byte.

Script limits are cumulative across all its result sets. Exceeding a limit raises an error rather
than returning a silently truncated list. Statements are limited to 1 MiB, SQLite individual values
to 16 MiB and bound parameter indices to 10000. Results are materialized; streaming cursors and bulk
binding are later additions. Large datasets should be filtered/aggregated in SQL before returning them.

## Transactions, parallel and cancellation

Calls on one connection are serialized with a per-connection lock. Independent connections do not
share Axon's global native-module lock, although SQLite/file locks can still serialize database work.
A transaction is owned by the interpreter branch that starts it. A sibling branch cannot use that
connection until the owner commits/rolls back; this prevents accidental transaction interleaving.
Create independent connections when branches need independent transactions. Separate `:memory:` opens
are separate databases. SQLite retains its normal file-locking/single-writer constraints.

A branch's unfinished transactions roll back when that branch interpreter is destroyed. Explicitly
close connections when finished; remaining handles close when the owning interpreter family is destroyed.
Use try/catch with rollback for transactional work. Scripts do not introduce an implicit transaction:
earlier autocommitted statements can remain applied if a later statement fails. Group atomic work
with begin/commit/rollback. SQL failures, limits and cancellation do not promise rollback of unrelated
external side effects. On some SQLite errors an explicit transaction is automatically rolled back;
check execute metadata or SQLite state through SQL when recovery requires distinguishing that case.

SQLite progress/busy callbacks check inherited cancellation/deadlines without throwing across C callbacks.
Waiting for a connection lock is interruptible. A local request timeout is catchable while its parent
budget remains active. Native filesystem operations may still block outside callback opportunities;
these are cooperative budgets, not hard real-time guarantees. The runtime owns busy/progress handlers;
use the connection's busy_timeout configuration rather than expecting PRAGMA busy_timeout to persist
between runtime calls. Host filesystem permissions apply; SQL and Python/shell are not a sandbox.

## Raw blocks

After `sql->use(db)`, `sql { ... }` runs the text through script on that connection. The last statement's
rows are published as typed `sql.result`, `sql.__result__` and `__result__`; `sql.results` contains all
statement metadata. Selection is lexical, so functions/branches can choose their own connection.
Braces in SQL strings, quoted identifiers and comments do not close the Axon block.
There is no implicit database creation and no Axon variable string substitution into SQL.

## Build and evidence

The build fetches official SQLite 3.54.1 amalgamation sources with pinned SHA256, then links SQLite
statically into CLI/interpreter tests. The first configure needs Internet unless
`FETCHCONTENT_SOURCE_DIR_AXON_SQLITE` points to extracted verified sources. No Python, sqlite3 CLI,
SQLite DLL or server is needed at runtime. See cmake/Sqlite.cmake and THIRD_PARTY_NOTICES.md.

SQLite uses its native threadsafe build with math functions; runtime loadable extensions are omitted.
This does not promise availability of every optional SQLite extension or another engine's SQL dialect.

`sql.native` covers parameter binding/injection, types, large integers, transactions, concurrency,
limits, cancellation/recovery, file persistence, read-only access, foreign keys and file-lock deadlines.
Interpreter cases cover main/function/flow/agent composition, raw SQL, named lookup, parallel reads,
transaction isolation/cleanup, catchable errors and storage aliasing. `cli.sqlite` runs the example
from an unrelated working directory. `cli.sqlite_lifecycle` executes the nine-group lifecycle example from a separate working directory
with spaces, checks real files and uses native SQLite only. Additional native cases cover concurrent
name reservation, the 1024-connection limit without filesystem side effects, valid PRAGMAs and
multi-instruction triggers. Native Windows/macOS/package acceptance is required for this patch.

## External Python/shell boundary

Python blocks use explicit inputs, typed return values and isolated executable processes; shell
bindings use environment variables and return the documented process envelope. See
[PYTHON_INTEROP.md](PYTHON_INTEROP.md) for the current contract and prerequisites. These mechanisms
may run Python database clients independently, but they do not turn those clients into native Axon
SQL drivers. MongoDB has a separate optional document adapter with an explicit native/canonical
BSON contract; see [MONGODB.md](MONGODB.md). Other NoSQL models remain pending. The C++ keyword
is not an implemented C++ interop backend.
