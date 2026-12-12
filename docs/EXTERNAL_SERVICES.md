# External services and runtime prerequisites

Axon connects to resources provisioned by the application owner. Declaring a flow, endpoint,
connection dictionary or adapter does **not** install, deploy, start, create or administer an
external service. This contract applies to implemented integrations and future connectors,
including MongoDB.

## Responsibilities

| Application owner / operator | Axon and its connector |
| --- | --- |
| Install or provision the service, locally, in a container, or through a provider | Validate the supported configuration schema |
| Start/stop the service, provision databases and accounts, and maintain availability | Open and close explicit application connections |
| Supply the correct IP/host, port, URL/endpoint, connection string or executable path | Use the implemented protocol and report connection failures |
| Configure firewall, routing, DNS, allowlists and container port mappings | Enforce supported request budgets, limits and cancellation semantics |
| Configure authentication, role permissions, certificates and secret delivery | Bind supported values, preserve documented types and expose real capabilities |
| Manage upgrades, backups, persistence, capacity and service-side resource limits | Clean up resources owned by the runtime; never silently replay uncertain writes |

The user may select an installed native service, a Docker container, a remote endpoint or a
managed provider when the connector supports it. Those deployment choices remain outside the
language core. Test helpers that create disposable fixtures do so only when explicitly invoked;
they do not become runtime service installers.

## Distinguish client, server and adapter

- A **server/service** owns and serves its data or models, for example PostgreSQL or Ollama.
- A **client/admin tool**, such as pgAdmin, connects to a server; installing the tool alone is
  not evidence that a server is running or reachable.
- An **Axon adapter** bridges the runtime's contract to an external executable/library/service.
  A separately installed adapter is not an embedded service or part of the base Axon archive.
- **SQLite** is the existing embedded-library exception: it requires no separate database server.
- **DuckDB** uses a separate local adapter and database file/in-memory instance; its normal CLI
  is neither a public server endpoint nor a replacement for the Axon adapter protocol.

## Integration prerequisites

| Integration | Owner-provided prerequisite | Connection boundary |
| --- | --- | --- |
| SQLite | File location and filesystem permissions | Embedded library; no server |
| DuckDB | Separately installed axon-db-duckdb executable | Explicit executable, AXON_DUCKDB_ADAPTER or PATH; local database file/memory |
| PostgreSQL (unreleased source) | Running PostgreSQL service, database/account and optional axon-db-postgresql adapter/client dependencies | Host/IP + port or libpq connection string, authentication and TLS |
| Python | External Python interpreter and the packages used by that block | Explicit interpreter/PATH and isolated child processes |
| Shell | Compatible installed host shell and invoked commands | Host process environment and shell dialect |
| Ollama | Running external Ollama service and downloaded model | Configured provider endpoint/model within implemented provider support |
| Tesseract OCR | Installed executable and language data | Executable/PATH and installed language packs |
| MongoDB (unreleased source) | Owner-managed service/cluster, permissions, independent axon-db-mongodb and C client runtime | MongoDB URI/environment reference; document operations via db->; see MONGODB.md |
| MCP/gRPC/other transports (planned) | Implemented compatible external server and its credentials/network policy | Protocol-specific endpoint after that connector is implemented |

This table does not turn planned drivers into working modules. See FEATURES.md and the module
reference for implemented operations. A common connection facade does not translate SQL into
MongoDB, Redis or DynamoDB operations.

## Configuration and secrets

Configuration may live in flow dictionaries, main, functions or an application configuration file.
`db->validate` is pure schema validation. A valid configuration is not proof that the executable,
service, database, credentials, role permissions or certificates exist. `db->connect` performs the
actual supported connection procedure.

Use IP/host/port, endpoint URL or a connection string as defined by the specific connector.
An adapter's executable path is different from the service endpoint. A connection to localhost
inside a container is also different from localhost on the host machine: publish the intended
port or use the appropriate container network address.

Prefer environment references or the external client's supported secret files for credentials.
Do not commit secret-bearing configuration, URLs, passwords, tokens or private keys. PostgreSQL
supports password_env and connection_string_env so an Axon source file need only contain the
environment variable name. The caller controls the child's environment. This does not create a
secret manager or replace server-side authorization.

Remote TLS verification depends on configured trust roots and the endpoint identity. PostgreSQL
connections default to verify-full unless an explicit connection-string/configuration sslmode
selects another policy. Plaintext fixture examples are limited to disposable loopback development
services; production network and TLS configuration remain the operator's responsibility.

Connection loss and cancellation can leave a write's outcome uncertain. The runtime does not
automatically replay SQL or reconstruct a lost session. Reconnect explicitly and apply application
transaction boundaries/idempotency. See DATABASES.md and POSTGRESQL.md for driver-specific details.

## Required content for every connector document

Every new or revised external connector must document: its implemented scope; the external
service/executable and minimum client prerequisites; what the operator installs and manages;
endpoint/connection-string syntax; authentication/TLS; lifecycle, timeouts and failure behavior;
local/container/remote deployment differences; real acceptance commands; and known limitations.
Keep services, their data and separately installed programs out of the base language package.
