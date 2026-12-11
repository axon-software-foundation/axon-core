# PostgreSQL connections (unreleased source)

PostgreSQL remains an **owner-managed external service**. Install/start it separately, or select
a Docker/managed instance, and provision the database, account, network and TLS. pgAdmin is an
administration client, not the service itself. See [EXTERNAL_SERVICES.md](EXTERNAL_SERVICES.md).

Axon uses the existing `db->` facade and an optional, separately installed `axon-db-postgresql`
process. Its native client uses libpq 17+; the core never links libpq or bundles a PostgreSQL
server. Existing SQLite and external DuckDB configurations keep their respective contracts.
No core VERSION or published download is changed by this source addition.

## Standard configuration

```axon
flow Data {
    database={"primary":{
        "driver":"postgresql",
        "database":"application",
        "host":"database.example.com",
        "port":5432,
        "user":"axon_application",
        "password_env":"AXON_POSTGRES_PASSWORD",
        "sslmode":"verify-full",
        "sslrootcert":"/path/to/trusted-root.crt"
    }}
}
```

This is a declarative example; it does not deploy that host or connect until an explicit
`db->connect(Data.database["primary"])`. Configurations are also ordinary dictionaries in main
or functions. `flow.database` retains contextual schema validation and explicit driver/database
fields. `db->validate` checks schema only and does not resolve environment secrets or test a server.

| Option | Default | Contract |
| --- | --- | --- |
| driver | explicit postgresql | Select this implemented connector |
| database | postgres without a connection string | Database name, not a local file and never auto-created |
| host / hostaddr | 127.0.0.1 without a connection string / unset | DNS name/IP and optional numeric address; host remains the TLS identity when hostaddr is supplied |
| port | 5432 without a connection string | Integer 1..65535 |
| user | libpq defaults/environment | Server account |
| password_env | unset | Environment variable holding the password; missing explicit references fail |
| password | unset | Direct NUL-free password; prefer an environment reference/secret file |
| connection_string / connection_string_env | unset | Standard libpq URI or keyword connection string, directly or via an environment reference; mutually exclusive |
| sslmode | verify-full unless explicit in a connection string | disable, allow, prefer, require, verify-ca or verify-full |
| sslrootcert / sslcert / sslkey / passfile | libpq defaults | Trust roots, client certificate/key or password-file paths |
| application_name | axon | Server-visible application label |
| connect_timeout | 10 seconds | Positive finite seconds up to 300, shortened by parent budgets |
| readonly | false | Set default_transaction_read_only for this session; not a substitute for server role permissions |
| name | empty | Common runtime-local unique connection name |
| executable | AXON_POSTGRESQL_ADAPTER, then PATH | Separately installed axon-db-postgresql, not psql, postgres or pgAdmin |

Explicit fields override values expanded from a connection string. Without a connection string,
the documented host/port/database defaults apply. Explicit password and password_env are mutually
exclusive. libpq's usual supported environment/password-file behavior applies to unspecified
credentials; explicit secret references must exist. The connection string can carry advanced
libpq options; Axon does not invent a separate URI grammar or echo a malformed secret-bearing
string in a parse error.

For example, an application may provide an environment variable containing a URI and use
`{"driver":"postgresql","connection_string_env":"DATABASE_URL"}` in main. A flow still requires
its explicit database field, which overrides the URI database. DNS resolution inside libpq may
block despite asynchronous I/O; supply hostaddr alongside host when a strict DNS-free connection
budget is needed. These are cooperative budgets, not hard real-time guarantees.

## SQL and data contract

The common methods validate/connect/connection/is_open/close/capabilities/query/execute/script/
begin/commit/rollback/use are available. `sql->` aliases and existing raw SQL blocks share handles.
Capabilities report external_process execution, SQL, transactions, bound parameters, query limits,
cancellation and savepoints; Parquet is false. Names/capacity remain shared with SQLite/DuckDB.

Use native PostgreSQL positional placeholders and a list:

```axon
rows=db->query(connection,"SELECT $1::integer AS value,$2::text AS label",[42,"example"])
```

Missing, unused and sparse supplied bindings fail. With bound inputs, the lightweight scanner counts $n outside quoted
strings/identifiers, dollar-quoted bodies and nested comments; it does not rewrite SQL or replace
the server parser. Unbound statements are delegated directly to PostgreSQL, including SQL function
bodies whose $n references belong to the function rather than the client. Named dictionaries are unsupported for PostgreSQL (an empty dictionary is
accepted as no parameters). Values accept null, bool, finite number, NUL-free text and bytes.
PostgreSQL text parameters cannot contain NUL: use bytea/bytes for arbitrary binary payloads.
Strings are inferred by PostgreSQL; use explicit SQL casts when a parameter's target type is ambiguous.

| PostgreSQL value | Axon representation |
| --- | --- |
| NULL / boolean | null / bool |
| int2/int4/int8/OID | number within +/-9007199254740991, otherwise exact decimal string |
| float4/float8 | Finite number; NaN/infinity fail |
| numeric | Exact server text, preserving scale; special numeric values remain strings |
| bytea | bytes, including empty bytes |
| text, JSON/JSONB, UUID, dates, timestamps, arrays and other text-format types | Server text; explicitly parse JSON or convert as required |

Rows are dictionaries; duplicate column names fail and require aliases. execute returns rows,
columns, changes, last_insert_id=null, in_transaction, command and bounded notices. Use RETURNING
for generated values. changes reports INSERT/UPDATE/DELETE/MERGE affected rows; other commands
report zero and retain their native command tag. Query calls stream rows from libpq in single-row mode and enforce row/byte
limits, not a strict process RSS budget or server memory cap. Default query/script limits remain
30 seconds, 10000 rows and 8 MiB; maximum options are 3600 seconds, 1000000 rows and 64 MiB.
SQL is bounded to 1 MiB and 10000 parameters. Direct COPY streaming is unsupported and closes its
connection rather than leaving libpq in a half-consumed COPY state.

query/execute use the extended protocol's one-statement guard, so rejected multi-statement input
cannot execute an earlier write. script uses PostgreSQL's native simple-query batch semantics:
a batch normally runs in an implicit transaction unless explicit transaction commands change
that behavior. This differs from SQLite/DuckDB scripts; use explicit boundaries intentionally.
Returned script metadata reports final batch transaction state, not a historical state per command.

## Transactions, errors and cleanup

A connection serializes operations. Independent connections can overlap in parallel. Server
transaction state tracks both explicit methods and raw BEGIN/COMMIT/ROLLBACK/SAVEPOINT commands.
A branch cannot use or close another branch's active transaction. Failed transactions require
rollback; the commit method fails rather than reporting a rollback as a successful commit.
Unfinished branch transactions roll back during owner cleanup. Closing a session rolls back its
uncommitted server work.

Server query errors include SQLSTATE in the catchable SqlError message. Connection errors use
libpq diagnostics and do not always expose a separate SQLSTATE. Notices are bounded (32 entries,
8 KiB per request) and do not stream unbounded text to adapter stderr. Query errors/limits and
cancellation drain the protocol before reuse. Cancellation uses libpq's asynchronous cancel API;
if bounded cleanup fails, that connection is closed. Lost handles can be closed to release their
names, and reconnection is always explicit. is_open describes observed client state, not a network
health probe; an unobserved remote disconnect can be discovered on the next operation.

The operator manages server roles, privileges, TLS, availability, backups and connection capacity.
Connection setup does not automatically create accounts/databases or change service configuration. Lost writes/COMMITs can
have uncertain outcomes, and SQL is never replayed automatically. The external adapter is not a
sandbox.

## Acceptance modes

- `examples/validation/postgresql_config.axon`: pure validation/errors with no installed service.
- `examples/validation/postgresql.axon`: ten real-service groups using postgresql-config.json in
  the working directory. It uses session-local TEMP tables and cleans up explicit connections.
- `tests/run_postgresql_acceptance.py`: runs the C++ groups plus Axon acceptance in an isolated
  working directory; also tests negative connections. SCRAM negatives require an explicitly
  selected fixture known to enforce that authentication method.
- `tests/run_postgresql_fixture.py`: explicitly creates/owns a disposable native server fixture,
  optionally with generated TLS; stops only that fixture, never the user's installed service.
- `tests/run_postgresql_docker.py`: explicitly creates an isolated postgres:17 container with a
  generated name, loopback-only port and fixture-only credentials; removes only that container.

The native CI fixture uses real TLS and SCRAM, including wrong credentials, untrusted CA and
hostname mismatch. A local user service may have a different authentication/TLS policy; do not
interpret acceptance under trust authentication as password validation. Use a dedicated test
account/database. See the adapter README and delivery instructions for full build/test commands.

The TLS fixture generates its own temporary OpenSSL configuration, including the localhost SAN,
and selects it explicitly for the certificate-generation child process. It does not depend on or
change the operator's OPENSSL_CONF or an ODBC installation's configuration. The managed CTest
deliberately supplies a missing ambient OPENSSL_CONF path to keep this regression covered.
Fixture subprocess failures include captured diagnostics rather than only an exit code.

## Reproduce a complete Windows build

Install the UCRT64 GCC/CMake/Ninja/Python/OpenSSL tools and the UCRT64 postgresql client SDK
as described in adapters/postgresql/README.md. From Git Bash at the repository root:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"

cmake -S adapters/postgresql -B build-postgresql-adapter -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DPostgreSQL_ROOT=C:/msys64/ucrt64 -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-postgresql-adapter --config Release --parallel 4
ctest --test-dir build-postgresql-adapter -C Release --output-on-failure
cmake --build build-postgresql-adapter --config Release --target adapter_portable
export AXON_POSTGRESQL_ADAPTER="$(cygpath -m "$PWD/build-postgresql-adapter/adapter-extracted/axon-db-postgresql-v0.1.0-windows-x64/bin/axon-db-postgresql.exe")"

cmake -S . -B build-postgresql -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 -DPython3_EXECUTABLE="$AXON_PYTHON" \
  -DAXON_STATIC_RUNTIME=ON -DAXON_WARNINGS_AS_ERRORS=ON \
  -DAXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE="$AXON_POSTGRESQL_ADAPTER" \
  "-DAXON_POSTGRESQL_SERVER_BIN=C:/Program Files/PostgreSQL/18/bin"
cmake --build build-postgresql --config Release --parallel 4
ctest --test-dir build-postgresql -C Release --output-on-failure
./build-postgresql/axon.exe run examples/validation/postgresql_config.axon
```

The explicitly selected native fixture uses only temporary data and its own server/port. To target
an existing service instead, copy examples/config/postgresql.local.example.json to the ignored
postgresql-config.json, edit the endpoint/database/user/TLS configuration and provide the referenced
secret environment variable. Then use the same binaries:

```bash
"$AXON_PYTHON" tests/run_postgresql_acceptance.py \
  --axon ./build-postgresql/axon.exe --adapter "$AXON_POSTGRESQL_ADAPTER" \
  --cpp-tests ./build-postgresql/axon_test_postgresql.exe \
  --config ./postgresql-config.json --repeat 3
```

With Docker running in Linux-container mode, an alternative disposable deployment is:

```bash
"$AXON_PYTHON" tests/run_postgresql_docker.py \
  --axon ./build-postgresql/axon.exe --adapter "$AXON_POSTGRESQL_ADAPTER" \
  --cpp-tests ./build-postgresql/axon_test_postgresql.exe --image postgres:17 --repeat 3
```

On Unix, build the standalone component with an installed libpq 17+ development SDK; root configuration
is otherwise the same with native compiler paths, Unix executable paths and the actual server-bin
location (for example /usr/lib/postgresql/17/bin on Debian/Ubuntu). The workflow records full Linux
commands. DuckDB acceptance is enabled separately through AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE; it is
not a PostgreSQL prerequisite. Keep runtime libpq discoverable through the normal system loader.


## Windows transport and server validation boundary

The runtime and adapters share immutable private protocol files. Windows reads use a single native
file handle with explicit read/write/delete sharing and read exact byte counts. Only sharing or
byte-range-lock conflicts are retried for at most 500 ms, shortened by a supplied parent budget;
other failures retain a concrete Windows error code. This retries reading an already published
frame, never SQL, a transaction, connection setup or a write. Malformed frames remain failures.

Windows acceptance uses an independently installed server, not the server executable distributed
with the UCRT64 client SDK. The maintainer observed the UCRT64 PostgreSQL 19.0 backend terminate with
0xC0000028 on extended-protocol multi-statement rejection. The same guard succeeded against an
independent MSVC PostgreSQL 18.7 server. That server-build incident remains unresolved; no guard is
removed or marked successful because of it. A separate intermittent protocol-frame read failure
was then observed while retrieving a rejected connection, and motivated the native Windows reader.
The local client SDK and libpq remain external and continue building the same adapter.


## Rejected authentication and continued execution

A rejected connection must raise a catchable SqlError without terminating the adapter or losing
already-open sessions. The acceptance harness now includes an absent role, an absent database,
and, when --scram-checks is explicitly selected, an incorrect password. Each is followed by a query
on a held session (its backend PID must remain unchanged) and a newly opened successful connection.
These checks are implemented in examples/validation/postgresql_auth_recovery.axon. Its test-case
JSON is generated in the harness's isolated directory; do not run it with a missing/empty cases file.

Run against a dedicated local service, after building both component and core as above:

```bash
"$AXON_PYTHON" tests/run_postgresql_acceptance.py \
  --axon ./build-postgresql/axon.exe --adapter "$AXON_POSTGRESQL_ADAPTER" \
  --cpp-tests ./build-postgresql/axon_test_postgresql.exe \
  --config ./postgresql-config.json --repeat 3 --scram-checks
```

Use --scram-checks only when the selected service requires password authentication. A trust policy
can accept an incorrect password; the harness must not label that as password-rejection coverage.
The owned native and Docker SCRAM fixtures select this check automatically. Application connection
names are removed from harness-owned copies, allowing independent test sessions without changing
the caller's configuration file or the production name-registry contract.

An actual defect was reproduced by sending a non-UTF-8 pre-authentication error to the previous
adapter: JSON serialization failed and the adapter exited. Diagnostic envelopes now retain valid
UTF-8 and escape each unknown byte as literal \xHH (for example \xF3), without guessing a locale or
changing SQL values. This is covered by controlled protocol-only tests plus real-service recovery.
A protocol fixture is not a substitute for live authentication acceptance. Localized error wording
is diagnostic text, not a stable machine-readable API.
