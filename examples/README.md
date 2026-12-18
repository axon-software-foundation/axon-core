# Example inventory — 0.4.0-beta.1

Use `validation/` and `flows.axon` for release acceptance. Historical examples are retained for
migration and are not all current executable language documentation. Canonical syntax is in
[LANGUAGE.md](../docs/LANGUAGE.md); native APIs and integration limits are in [MODULES.md](../docs/MODULES.md).

A syntax-only sweep of all 31 existing `.axon` files at baseline `7a1537f` passed 30 and failed
`flows_v1.axon`. A passing parse does not prove runtime behavior, external integrations or graph policies.

| Files | Status and prerequisites |
| --- | --- |
| `validation/rag_profiles.axon` | Service-free contextual declarations, forward references, UTF-8 chunks and local embedding handle; no collection directory is created. |
| `validation/rag.axon` | Full RAG protocol and recovery acceptance; run via `tests/run_rag_acceptance.py` for private endpoints and test data. |
| `validation/rag_live.axon`, `validation/rag_helpers/live_profiles.axon`, `validation/rag_documents/*` | Actual persistent RAG and generation with external Ollama/models; run from repository root and choose first-create versus reopen explicitly. |
| `validation/embedding_profiles.axon` | Service-free named profiles, flow references and local open/close; no environment variables required. |
| `validation/embedding_clients.axon` | Full protocol acceptance via `tests/run_embedding_clients.py`; creates private HTTP endpoints and dummy credentials. |
| `validation/embedding_clients_live.axon` | Optional live Ollama `nomic-embed-text`; explicit real vector batches and parallel requests. |
| `validation/model_providers.axon` | Full protocol acceptance; run through `tests/run_model_providers.py` for isolated loopback endpoints and test credentials. No live model generation. |
| `validation/model_providers_live.axon` | Optional real generation with selected Ollama/cloud agents; replace cloud model placeholders and supply the selected credential environment. `prepare` only computes local context. |
| `validation/database_declarations.axon`, `database_helpers/connections.axon` | Native immutable configurations, flow references, imports, real SQLite, parallel sessions and legacy compatibility; no external service required |
| `validation/file_write_status.axon` | Write/append status, buffered output, JSON/CSV readback, open errors and recovery; writable fresh cwd, no external services |
| `validation/data_format_integrity.axon` | Unicode, malformed data, numeric precision, CSV schema/multiline fields, file preservation and parallel recovery; writable cwd, no external services |
| `validation/native_data_arguments.axon` | CSV/JSON argument errors, defaults, file preservation and parallel recovery; writable cwd, no external services |
| `validation/logical_short_circuit.axon` | Logical guards, boolean results, error recovery, real in-memory SQLite side effects and parallel branches; no external services |
| `validation/functions.axon`, `main.axon`, `math.axon`, `nested/format.axon` | Service-free validation entry points/import helpers; functions and canonical imports |
| `validation/tasks.axon`, `delays.axon`, `flows.axon` (in the parent directory) | Service-free runtime contracts and timing checks |
| `validation/ollama_tasks.axon` | Live Ollama and llama3.2 required; generation confirmed manually on Windows, not in baseline CI |
| `flows_v1.axon` | Historical non-executable sketch: contains `...` and old declarations; fails current parser. Use `flows.axon` instead |
| `axon_complete_v1.axon`, `axon_complete_v2.axon`, `showcase.axon`, `task_graph_demo.axon`, `research_flow.axon`, `real.axon` | Historical demonstrations; parse, but include policies/transports or external integrations that are not fully implemented/validated. Not release acceptance programs |
| `compute_use.axon`, `timeouts.axon`, `modules/*.axon` | Developer/provider experiments; require review and a live model where tasks call Ollama. Execution budgets are cooperative; see docs/EXECUTION_CONTROL.md |
| `docs.axon`, `io.axon`, `pdf.axon`, `pdf_images.axon`, `ocr_basic.axon` | Local document/image fixtures and writable output locations required; OCR also needs Tesseract/language data. Private fixtures are not bundled |
| `embed.axon` | Running Ollama embedding model and local persistence data/path as configured; integration not covered by baseline CI |
| `functions.axon` | Legacy function demonstration also executes Python through the shell and writes files; use `validation/functions.axon` for a dependency-free check |
| `memory.axon`, `dates.axon`, `text.axon` | Parse, but printed demonstrations are not an assertion-based acceptance suite; review paths, TTL/time-dependent expectations and string escapes before relying on output |

`prompt` and `prompts` are accepted aliases. A plural prompt field alone does not make an example
unsupported. Conversely, accepted `io`, learning/validation or transport declarations do not establish
a working implementation. Do not execute untrusted examples with sensitive files or credentials available.

The executable Markdown examples are checked directly by `docs.examples` in CTest. New reference
examples should include expected-value assertions and clearly declare any external dependencies.

Parallel validation: `validation/parallel.axon` runs without providers;
`validation/ollama_parallel.axon` requires real Ollama generation. See
[parallel execution](../docs/PARALLEL.md) for snapshot/join semantics.

`validation/http.axon` is manual HTTPS acceptance against the public repository API; it requires
Internet access. Automated HTTP/TLS fixtures use loopback and are included in CTest.

- `validation/sqlite_lifecycle.axon`: nine native SQLite lifecycle groups, including rejected
  opens without file creation, PRAGMA guard recovery, savepoints, close/branch rollback,
  shared writes, independent transactions, lock timeouts and cleanup. No external service;
  requires a writable working directory and removes its unique files on success.
- `validation/sqlite.axon`: native SQLite connection configuration, bound parameters, transactions,
  named lookup, functions, parallel reads and raw SQL. Requires no external database/Python/LLM.

- `validation/flow_database.axon`: complete positive acceptance for contextual database registries,
  multiple aliases, pure validation, ordinary variables, flow separation, functions/parallel and lifecycle.
- `validation/sqlite_test.axon`: extended SQLite data-layer acceptance; leaves a uniquely named SQLite
  file for inspection. It now uses the same flow database registry shape.
- `validation/flow_database_errors/*.axon`: intentional failures, not successful examples. Each file
  states its expected check/run phase and diagnostic. CTest verifies their expected exit status 1.

### External Python acceptance

- validation/python_interop.axon: complete standard-library-only contract, seven PASS groups.
- validation/interop_parallel.axon: independent process/function branches.
- validation/python_errors/: nine expected syntax failures plus flow_timeout.axon (expected runtime timeout); CTest asserts them.
- validation/python_ml.axon plus python_helpers/ml_training.py: optional scikit-learn example.
- python_helpers/worker.axon and transform.py exercise imports relative to an imported Axon function.

Use Python 3.9+ and optionally set AXON_PYTHON to a virtual-environment executable. Historical
showcases with implicit Python inputs or Python __result__ assignments need migration; see
[PYTHON_INTEROP.md](../docs/PYTHON_INTEROP.md). Python caches/builds are not source deliverables.

### Beta integration acceptance

`validation/beta_acceptance.axon` composes parallel HTTP, native SQLite, explicit Python,
compact model context and shell recovery. Run it through `tests/run_beta_acceptance.py --axon
<executable>`; the runner creates its local HTTP fixture and `beta-fixture.json` automatically.
Do not run the Axon file alone without that configuration. Add `--ollama` for a real optional
Ollama/llama3.2 call. Both source and portable layouts include the runner and example.


- `validation/external_data_errors.axon`: four groups that run without DuckDB installed: pure
  configuration checks, actionable/catchable missing-executable errors, option validation and
  independent SQLite recovery with reserved-name cleanup.
- `validation/duckdb.axon`: twelve groups using the **real separately installed** `axon-db-duckdb`
  adapter: types/bytes/exact numbers, parameters, transactions/ownership, deadlines/recovery,
  local CSV/Parquet, aggregation/ranking, persistence/readonly, raw SQL and cleanup. Configure
  `AXON_DUCKDB_ADAPTER` or PATH first. No Python runtime or model is needed.


- validation/postgresql_config.axon: pure external-service schema checks and missing-adapter/name
  recovery without an installed PostgreSQL service.
- validation/postgresql.axon: ten groups against a real operator-managed service, with TEMP tables,
  typed parameters/results, savepoints/owner cleanup, independent parallel sessions, limits and
  cancellation. Copy an explicit connection profile to postgresql-config.json in the working
  directory, or use tests/run_postgresql_acceptance.py with a profile and external adapter.
- validation/postgresql_connection_errors.axon: generated negative profiles from the real-service
  harness. Native TLS/SCRAM and Docker helpers own disposable fixtures only when explicitly run.


- validation/postgresql_auth_recovery.axon: rejected user/database/password followed by successful
  use of an existing and a new connection in the same execution. Run through
  tests/run_postgresql_acceptance.py, which creates the isolated case files from your test profile.
  Password-rejection coverage requires --scram-checks and an actual password-authenticated service.

### Dictionary presence

`validation/dictionary_presence.axon` runs without services or Python. Nine asserted groups
cover missing versus null, false-like values, exact keys (Unicode/NUL included), unchanged
indexing, strict errors and recovery, argument evaluation, JSON structures, parallel calls
and ordinary variable names. It is registered as `cli.dictionary_presence` in CTest.
It prepares generic structures for future non-relational connectors; it does not connect to MongoDB.

### External MongoDB acceptance

- `validation/mongodb_config.axon`: pure flow/connection configuration, missing-adapter/name
  recovery, unsupported cross-driver calls and existing SQLite binary compatibility; no service/SDK required.
- `validation/mongodb.axon`: eleven real-service groups, prepared by `tests/run_mongodb_acceptance.py`
  with an explicit profile and independent adapter. Uses unique collection names; deletes its records
  but can leave two empty collections. Fixture-only negative profiles add real SCRAM/TLS failures.
- `tests/run_mongodb_fixture.py`: owned temporary mongod, SCRAM and verified TLS; does not use
  the operator's existing service data/port. Its bootstrap helper is developer-test-only.

See [the MongoDB contract](../docs/MONGODB.md) before running real-service acceptance.

### MongoDB-only JSON examples and transactions

From the repository/package root, copy `config/mongodb.local.example.json` to
`examples/config/mongodb.local.json` (the local file is ignored). Set AXON_MONGODB_URI and
AXON_MONGODB_ADAPTER plus the external SDK runtime search path; credentials stay outside git.

- `validation/mongodb_json.axon`: twelve MongoDB-only groups, no SQL/SQLite/Python, covering
  CRUD, nested values, null/missing, indexes, aggregation, exact BSON, binary, budgets, parallel
  connections and cleanup. Works with a standalone service; generates unique collection names.
- `validation/mongodb_transactions.axon`: seven replica-set transaction groups, including
  commit/rollback, isolation, failed-state recovery, owner guards/cleanup and independent sessions.
- `validation/mongodb_standalone_transactions.axon`: owned-fixture rejection of begin on a
  standalone service while CRUD remains usable.
- `validation/mongodb_commit_uncertain.axon`: owned-fixture-only commit failpoint acceptance;
  do not run directly against your service. It checks quarantine and explicit reconciliation.

The first two examples delete only their generated records and explicit indexes; empty
collections/default _id indexes can remain. Failures may leave test records in the printed unique
namespace. Use a disposable database. Run `axon run examples/validation/mongodb_json.axon` or
`axon run examples/validation/mongodb_transactions.axon` after the builds in
[the complete transaction guide](../docs/MONGODB_TRANSACTIONS.md).

### MongoDB bulk writes

- `validation/mongodb_bulk.axon`: twelve MongoDB-only groups using
  `examples/config/mongodb.local.json`, with all six models, aggregate counts, indexed partial
  errors, generated/exact IDs, binary/upserts, full prevalidation, budgets and parallel sessions.
  A replica set additionally runs transaction/owner/cleanup groups 09-11. Empty collections can
  remain after generated records are deleted. A failed many-write model can have partial effects.
- `validation/mongodb_bulk_uncertain.axon`: owned-fixture-only insert/update connection failures;
  it needs generated private case JSON and must not be run directly against an operator service.

Run from the repository/package root after the [complete 0.3.0 builds](../docs/MONGODB_BULK.md).
Copy the existing config/mongodb.local.example.json only if you have not customized the ignored
local profile; set the external SDK runtime path, adapter path and URI for a disposable database.
Use mongodb.bulk and mongodb.bulk_transactions CTest names with --no-tests=error to confirm
both real acceptance cases were registered. Existing MongoDB examples remain available.

## Four-engine integration

`validation/data_layer.axon` uses SQLite, external DuckDB, PostgreSQL and MongoDB with
`data-layer-config.json` in cwd. It prepares a deterministic context with no model call, exercises
partial failure/recovery and closes resources. Copy `config/data-layer.local.example.json` only if
a customized local root profile does not already exist. Configure real endpoints, TLS and secrets
outside git. For complete adapter construction and owned disposable-service acceptance, see
[DATA_LAYER_ACCEPTANCE.md](../docs/DATA_LAYER_ACCEPTANCE.md). No SQL is sent to MongoDB.

## Python source newline acceptance

`validation/python_line_endings.axon` requires external Python only, and demonstrates multiline
bindings, nested code, triple-quoted text, literal escapes, parallel calls and catchable indentation
errors. Run it directly or use `tests/run_python_line_endings.py --axon EXECUTABLE` to exercise actual
LF/CRLF source copies and the existing interop/parallel/timeout/beta scenarios. This is useful when a
Windows working copy is built inside Linux Docker. See [PYTHON_INTEROP.md](../docs/PYTHON_INTEROP.md).
