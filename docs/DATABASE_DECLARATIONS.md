# Native database declarations

Current source adds an optional native configuration type. Existing dictionary/JSON connections and
`flow { database={...} }` registries remain supported. This is an additive language feature; no
release version or previously published binary is changed by this document.

## Declare, select and connect

<!-- axon-check: run -->
```axon
database Catalog {
    driver sqlite
    database = ":memory:"
    foreign_keys = true
    busy_timeout = 2
}
flow Research {
    debug = false
    database Catalog
}
func open_catalog(config) { return db->connect(config) }
main {
    connection = open_catalog(Research.database.Catalog)
    rows = db->query(connection, "SELECT ? AS answer", [42])
    if rows[0]["answer"] != 42 { raise "Unexpected answer" }
    print(rows)
    db->close(connection)
}
```

`database Catalog {...}` declares a native immutable configuration, not a dictionary, a connection,
a service, a general-purpose struct or a class. `typeof(Catalog)` is `database`.
`Catalog.driver` reads an explicitly declared attribute. `print(Catalog)` displays
`<database Catalog>`, without enumerating configuration values. Attribute reads are explicit and
can reveal values to the program; display redaction is not a secret vault.

`db->validate(Catalog)` checks the existing driver's schema without resolving environment variables,
searching PATH, launching an adapter, contacting a service or creating a database file.
`db->connect(Catalog)` opens a connection explicitly. `sql->connect` accepts the same declaration.
Connection handles, queries, transactions, cleanup and error contracts remain unchanged.

## Grammar and lifetime

- Declarations are top-level only, including in imported modules. They are rejected directly inside
  `main`, functions, flows, agents and tasks. `database` remains an ordinary variable/parameter name
  in executable code. A top-level `database Name {...}` is contextual syntax.
- Names must be identifiers and must not start with `__`. Public/private import rules still apply:
  `_PrivateCatalog` is module-private; a function may explicitly return its configuration value.
- Attributes require `key = scalar_literal`. Strings, finite numbers, negative numeric literals,
  booleans and null parse as scalars; each driver's existing schema then accepts or rejects them.
  `driver sqlite` and `driver = sqlite` are convenient bare-driver forms; `driver = "sqlite"` also works.
- Both `driver` and `database` are required. There are at most 64 unique attributes. Duplicate keys,
  unknown options, unsupported drivers and wrong types fail before `main` executes.
- Expressions, calls, variable references, lists, dictionaries and interpolated expressions are not
  configuration literals. Use the existing dictionary API when configuration must be computed.
- Local declarations may appear after the flows that reference them. Import statements must precede
  flows that reference declarations from those imports. Imports do not perform connections.
- Duplicate or conflicting declaration names fail. A declaration's binding cannot be reassigned or
  shadowed by a variable/parameter. Aliases may be reassigned; the shared configuration remains immutable.
- Attributes cannot be written through aliases, containers or flow references. Identity equality
  (`==`, `!=`) and truthiness are supported; arithmetic, indexing and methods are rejected.
  An omitted attribute is not silently synthesized: accessing it raises `DatabaseDeclarationError`.

Schema/name failures are runtime collection failures before `main`. `axon check` remains a syntax
check; it does not establish schema, service connectivity or successful credential resolution.
Malformed declaration syntax is reported during parsing. Mutation and unsupported-operation errors
are catchable `DatabaseDeclarationError`; connection/query failures retain `SqlError`.

## Several databases per flow

<!-- axon-check: run -->
```axon
database LocalCache { driver sqlite database = ":memory:" }
database Reports { driver duckdb database = ":memory:" threads = 2 }
flow Research {
    database LocalCache
    database Reports
}
flow Review {
    database LocalCache
}
main {
    if Research.database.LocalCache != Review.database.LocalCache { raise "Identity mismatch" }
    connection = db->connect(LocalCache)
    db->close(connection)
}
```

Each flow publishes its own selection as a dictionary whose keys are the referenced declaration names
and whose values are native configurations. Both `Research.database.LocalCache` and
`Research.database["LocalCache"]` select the configuration; `LocalCache["driver"]` is invalid.
A missing registry key follows existing dictionary semantics. `flow.database` refers to the active
flow, as before. Repeated references in one flow and mixing declaration references with the legacy
`database={...}` registry in that same flow are rejected. Different flows may use either form.

Sharing one immutable configuration does not share a live connection. Repeated `db->connect` calls
open separate sessions unless an explicitly configured connection `name` conflicts. The declaration
symbol is not an implicit registry label. Set `name = "reports-session"` only when a named runtime
connection is wanted, and retrieve it using `db->connection("reports-session")`.

## External services and secrets

<!-- axon-check: run -->
```axon
database Reporting {
    driver postgresql
    database = "analytics"
    host = "127.0.0.1"
    port = 5432
    user = "axon_app"
    password_env = "AXON_POSTGRES_PASSWORD"
    sslmode = "verify-full"
    sslrootcert = "C:/certificates/postgres-ca.pem"
}
database Documents {
    driver mongodb
    database = "knowledge"
    connection_string_env = "AXON_MONGODB_URI"
}
flow Data {
    database Reporting
    database Documents
}
main {
    if db->validate(Reporting) != true { raise "Invalid schema" }
    if db->validate(Documents) != true { raise "Invalid schema" }
}
```

These examples only validate configuration. The user installs and operates PostgreSQL/MongoDB and
installs the corresponding standalone Axon adapters. DuckDB also remains an external adapter and
engine. Declarations do not bundle SDKs, engines or servers into the core. Adapter discovery still
uses explicit `executable`, then the corresponding `AXON_*_ADAPTER`, then its documented PATH name.

For declarations, use `password_env` or `connection_string_env`; inline `password` and
`connection_string` are rejected. Environment references resolve when connecting, not when declaring
or validating. Existing dictionary/JSON credentials retain their previous compatibility contract.
TLS settings must match the actual service; a declaration does not weaken certificate verification.
For local PostgreSQL without TLS, explicitly select the appropriate documented local test settings.

See [EXTERNAL_SERVICES.md](EXTERNAL_SERVICES.md), [DATABASES.md](../../axon/repo/docs/DATABASES.md),
[POSTGRESQL.md](POSTGRESQL.md) and [MONGODB.md](../../axon/repo/docs/MONGODB.md) for complete adapter builds, connection
options, service setup, tests and platform limitations. This feature changes no adapter protocol
or deployment requirement.

## Boundaries and acceptance

Native configurations can be passed between Axon functions and parallel branches. They are rejected
as JSON payloads, SQL parameter values and Python interop inputs, including inside containers.
Pass selected primitive attributes when needed; do not export a resource configuration wholesale.
The data API normalizes configuration internally before sending its existing typed adapter protocol.

Run `examples/validation/database_declarations.axon` for service-free acceptance: four driver schemas,
local/imported declarations, multiple flows, immutable aliases, real SQLite, SQL blocks, rollback,
connection labels, isolated parallel sessions and legacy JSON compatibility. The Python harness
`tests/run_database_declarations.py --axon PATH_TO_AXON` executes it in an unrelated temporary working
directory using LF and CRLF source copies and rejects invalid declarations/references before main.
It also checks private import visibility. `database.declarations` registers the harness in CTest.

The three external driver configurations are schema-validated here; real-service acceptance remains
in the existing adapter and four-engine tests. A passing syntax or schema check is not evidence of
live PostgreSQL, MongoDB or DuckDB connectivity. No new model provider attributes are implemented
by database declarations; those remain a separate delivery.
