# Changelog

## [Unreleased]

- Add contextual immutable collection/context profiles and explicit local RAG: bounded UTF-8 document
  preparation, deterministic byte chunks, atomic SQLite generations, exact cosine/filter retrieval,
  cited evidence budgets, checksummed duplicate-vector reuse and explicit selected-context generation. Add protocol/persistence/failure/
  concurrency acceptance, service-free/live Axon examples and the full RAG reference. Model weights
  remain unverified external resources; legacy semantic memory and existing index formats are unchanged.


- Add immutable named embedding profiles and explicit `embedding->validate/open/encode/info/is_open/close`.
  Ollama batches use shared HTTP(S), strict finite float32/dimension/count validation, deferred secrets,
  bounded admission/deadlines and owner cleanup; existing valid legacy semantic calls remain separate.
  Add real loopback/TLS regressions, pure/live Axon examples and the embedding client reference.
  Rename the proposed RAG resource to `collection`; collection/context execution remains pending.

### Fixed

- Linux Docker candidate resolves its digest-pinned Ubuntu 24.04 base from ECR Public instead of
  Docker Hub and uses an isolated anonymous Docker configuration, avoiding inherited credentials
  and the failing Hub token endpoint without weakening build/runtime validation.
- Python blocks normalize physical source newlines before dedent, preventing CRLF Windows checkouts
  copied into Linux containers from producing spurious IndentationError. Regression acceptance keeps
  real indentation errors, typed results, parallel execution, deadlines and beta integration covered.

### Added

- Agent model attributes for per-agent endpoint/environment credentials, request/connect deadlines,
  trusted CA files and response budgets; existing provider/model and default Ollama calls remain supported.
- Native bounded text adapters for OpenAI Responses, Anthropic Messages API 2026-10-21 and Gemini
  generateContent, using the existing HTTP library without vendor SDKs, retries or redirects.
- Real loopback protocol and ephemeral TLS acceptance, LF/CRLF sources, strict configuration failures,
  multi-provider parallel calls, task context, usage mapping, error redaction and optional live examples.

- Native top-level `database Name {...}` configurations with immutable attributes, per-flow references,
  pure four-driver schema validation and explicit connection opening; legacy dictionary/JSON APIs remain supported.
  Real SQLite and LF/CRLF negative-contract acceptance protect compatibility and native type boundaries.

- Four-engine Axon acceptance combines native SQLite, external DuckDB, PostgreSQL and MongoDB:
  parallel reads, local joins, explicit exact values, compact context, partial-write reconciliation
  and cleanup. Owned authenticated TLS fixtures and extracted-core acceptance preserve service boundaries.
- A consolidated technical-objective roadmap distinguishes existing surfaces from proposed RAG,
  protocols, service mode, orchestration, deliberative consensus, observability and external training.

- Independent MongoDB adapter 0.3.0 and db->bulk_write with six write models, ordered/unordered
  execution, safe indexed partial results, exact BSON IDs and conservative pre-dispatch budgets.
- Explicit session/owner integration for transactional bulk, legacy-adapter feature guards and
  MongoDB-only JSON examples, including real insert/update transport failures without write replay.
- Original command-response count observation avoids classic SDK counter narrowing and prevents
  later network failures from being masked by an earlier indexed write error.

### Added

- External MongoDB adapter 0.2.0: explicit session-bound begin/commit/rollback on replica sets,
  snapshot/majority transactions, branch ownership and unfinished-owner cleanup. Commit failures
  quarantine the connection for explicit reconciliation; application statements are never replayed.
- Owned single-node replica-set acceptance with SCRAM/TLS and a real commit-network failpoint;
  standalone rejection/CRUD recovery and optional protocol-feature negotiation with legacy adapters.
- Direct MongoDB-only JSON-configured examples for CRUD/BSON and transactions, with external
  adapter construction, complete commands and service/deployment requirements documented.

### Fixed

- Keep strict MongoDB client SDK builds compatible with OpenSSL 4.1 through reviewed
  hash-guarded verification/ASN.1 API updates; retain certificate/hostname/IP checks and
  warnings as errors. Add real DNS/IP certificate acceptance and source-drift regressions.

### Added

- Optional external MongoDB adapter with document CRUD, bounded read-only aggregation,
  ordered indexes, pure connection schema validation and explicit native/canonical BSON
  exchange through db->. Client SDK/runtime and service remain separate from the core.
- Real SCRAM/TLS service acceptance, BSON conversion regressions, service-free configuration
  checks and independent Linux/Windows adapter workflow. Bulk writes and change streams remain pending; transactions are covered by the separate replica-set milestone.

### Fixed

- Report the existing binary runtime kind as bytes from typeof instead of null; validate
  binary identity through SQLite bindings and actual MongoDB round trips.

### Added

- Native `dict->has(document, key)` checks exact string-key presence without mutation or
  value coercion, with catchable DictError diagnostics, service-free Axon acceptance and
  executable documentation. Existing dictionary indexing and ordinary identifiers remain unchanged.
- Non-relational data contract proposal and future stable-major compatibility policy;
  MongoDB operations remain pending and no release version changes in this delivery.

### Fixed

- Keep the external PostgreSQL adapter alive when pre-authentication/OS diagnostics contain
  non-UTF-8 bytes: escape unknown diagnostic bytes before protocol JSON publication. Preserve
  valid UTF-8 and SQL data; add same-process protocol and real-service authentication recovery tests.


### Added

- Optional external PostgreSQL adapter behind db->, with libpq 17+, standard endpoint/connection
  strings, explicit secrets/TLS, typed rows, positional parameters, transactions/savepoints,
  asynchronous cancellation and real service/TLS acceptance. No PostgreSQL client/server is
  linked or bundled in the base core; external client runtime and service prerequisites are explicit.
- Shared external-service documentation policy, including owner responsibilities for deployment,
  credentials, networking and future MongoDB integration. Native/Docker test fixtures are explicit
  acceptance tools and do not become runtime service installers.

### Added

- Standard `db->` facade, shared SQL connection registry and driver capabilities, preserving
  `sql->` and `storage->query` compatibility and native SQLite behavior.
- Optional DuckDB connections through the separately installed `axon-db-duckdb` executable.
  Discover the adapter using configuration, `AXON_DUCKDB_ADAPTER` or PATH; validate its protocol
  before opening sessions. DuckDB is never fetched, linked or packaged by the core build.
- Independent DuckDB adapter project with bound values, transactions, cancellation, local
  CSV/Parquet analytics, resource settings and upstream provenance/license records.
- External-process fault tests and runnable Axon acceptance for missing dependencies, typed
  results, query recovery and the real optional adapter. Existing beta.1 assets are unchanged.

### Fixed

- Reserve SQLite connection names and registry capacity before opening database files;
  release reservations after failed opens. Reject multi-statement query/execute calls
  without preparing trailing SQL or applying prepare-time PRAGMAs. Add lifecycle,
  concurrent-open, savepoint and rollback regressions plus executable Axon acceptance.

- file->write/append and json->write/csv->write now close their output streams before
  returning success, detecting buffered write/close errors and returning false instead
  of reporting success prematurely. Add portable acceptance and a real Linux /dev/full
  failure/recovery fixture; no atomic-replacement or durable-storage guarantee is implied.

- Preserve escaped Unicode and complete JSON values; reject malformed/trailing content,
  duplicate keys, invalid UTF-8/surrogates, excessive nesting and non-finite serialization.
  Format finite doubles with locale-independent round-trip precision without integer casts.
- Preserve multiline/escaped CSV fields and keys from later dictionary rows. Quote numeric-
  or bool-looking strings, support bool list cells, reject ragged/ambiguous malformed records
  and unsupported cells. CSV null/missing values remain empty text on readback.
- Surface native file/format errors as catchable module errors and serialize before opening
  CSV/JSON destinations. Write those formats in binary mode for stable Windows field bytes.
  Malformed/partial input and previously lossy coercions require migration; see MODULES.md.

- CSV/JSON module calls validate argument counts, primary input types and options, with
  catchable module-specific errors. Reject invalid CSV delimiters/header/row containers,
  invalid paths and non-finite/fractional/out-of-range JSON indentation (0–32).
  Invalid write arguments are rejected before opening files. Valid defaults and JSON
  dictionary/list passthrough are preserved; legacy JSON text parsing is unchanged.
  Calls relying on implicit coercion, ignored extra arguments or missing-input defaults
  must pass valid typed arguments. Add native/CLI/documentation acceptance and recovery tests.

- Logical `and`/`&&` and `or`/`||` now short-circuit in source order while preserving
  boolean results. Skipped operands no longer raise errors or execute native side effects.
  Required operands still execute exactly once and propagate errors. Code relying on eager
  side effects must move them into separate statements.
- Add interpreter regressions and a service-free CLI acceptance example for guards,
  truthiness, native SQLite effects, recovery, nested expressions and parallel branches.

## [0.4.0-beta.1]

### Added

- A defined beta support scope and release acceptance checklist.
- Cross-module acceptance using simultaneous HTTP requests, native SQLite transactions,
  typed Python inputs/returns, compact context construction and structured shell results.
- The same integrated acceptance runs against extracted portable packages; optional real
  Ollama generation remains a separate manual check.
- A release metadata regression check compares VERSION, CLI output, changelog, release-note
  heading and the CI tag before packaging can succeed.

### Changed

- Prepare beta.1 metadata, current references and browser-based publication instructions.
- Freeze the documented beta surface; later drivers/transports and advanced shell channels
  remain roadmap work. No runtime syntax or implementation changes from alpha.2.

### Compatibility

- No additional migration from alpha.2. Python 3.9+ is required for interop and the full
  validation suite; model weights, Ollama, Python and third-party Python packages are not bundled.
- Native Windows x64 and Linux x86_64 remain the archive targets. macOS CI is experimental.
- Preparation is not publication: accept exact-tag CI artifacts before publishing beta.1.

## [0.4.0-alpha.2]

### Added

- Cooperative flow/agent/task deadlines, host cancellation and interruptible sleep/provider calls.
- Native parallel blocks and pipeline groups with isolated snapshots, bounded workers, source-order
  publication and sibling cancellation. Failed groups do not commit branch bindings.
- Public HTTP/HTTPS GET, POST and JSON calls with typed responses, verified TLS, resource limits,
  inherited budgets and opt-in same-origin redirects.
- Native SQLite connections, named lookup, bound parameters, typed rows, explicit transactions,
  per-connection concurrency, cancellation and controlled lifecycle.
- Contextual flow.database registries supporting multiple configuration aliases; pure sql->validate.
- Explicit multiline Python inputs, ordinary Python return and typed context-local __result__.
  Every block runs in a fresh external process; Python tuples become Axon lists.
- Controlled Python/shell process lifetimes, separate stdout/stderr and actionable errors/tracebacks.
- Executable documentation checks, SQL/HTTP/process fixtures and complete Axon acceptance examples.

### Changed

- User-defined functions require exact positional arity before arguments/body side effects execute.
- Provider failures raise errors rather than silently returning the input or null.
- Shell blocks publish stdout/stderr/exit_code dictionaries. Existing shell aliases and the direct
  stdout-string return from shell->exec remain available.
- Python blocks require explicit parameter bindings and return; implicit injection, stdout sentinels
  and stringified results are replaced. Python 3.9+ is required for interop and full build tests,
  but not for native Axon/SQLite execution.
- flow.database now maps aliases to configurations; the old flat configuration must be wrapped
  in an alias such as primary. Registry declarations do not open connections.

### Fixed

- Native PDF progress regression, waiting-worker scheduler shutdown and portable warning failures.
- Canonical import diagnostics, controlled raises and existing task input/output validation.
- Temporary-directory collisions in external interop/OCR paths; synchronized remaining native services.
- Windows batch command echo contaminating shell stdout.
- Native Windows Python executable paths being parsed as CMake escapes during portable packaging.
- Flow-database and Python test source/script resolution without relying on sibling source folders.

### Documentation and packaging

- Align English language/module references with tested behavior; retain historical examples as such.
- Preserve the single root MIT license and dependency/provenance notices.
- Include current examples/references and checksums in extracted portable acceptance.
- Validate Linux/Windows Debug and Release, experimental macOS and Linux Docker in CI.
  Native platform/ABI limits and exact-tag artifact acceptance remain documented.

### Migration

See docs/PYTHON_INTEROP.md, docs/INTEROP.md and docs/RELEASE_NOTES.md. This is a prerelease:
syntax/APIs may change. DuckDB, PostgreSQL, MCP and other roadmap integrations are not included.

## [0.4.0-alpha.1]

First published prerelease. The scope and evidence below describe that historical baseline.

### Included

- One `VERSION` source for CLI, CMake and archive names.
- Functions/closures, canonical relative imports, diagnostics and CLI exit codes.
- Whole-agent, individual-task and pipeline calls; task input/output references and invocation isolation.
- Task/agent/flow post-delays and controlled uncaught-raise handling.
- Scheduler shutdown synchronization fix and waiting-worker regression.
- Strict warning builds, Linux fortified-header OCR checks, explicit graph-test aggregate initialization
  and C++-only Apple libc++ flags.
- Windows x64 static MinGW portable packaging, notices, checksums and extracted-package smoke tests.
- CI for Linux, Windows, experimental macOS and Docker; contribution/security/report templates.

### Evidence and limits

The public-main baseline `7a1537f` passed all six Axon CI jobs, including the experimental macOS job.
Baseline suites contained 31 runtime cases, 78 interpreter cases and 22 CTest entries.
Windows portable execution and live Ollama task chaining were separately confirmed manually.
New Markdown checks are listed under Unreleased until reviewed and merged.
Linux archives have no declared cross-distribution ABI baseline. macOS has no package target.
HTTP/REST, MCP, timeout enforcement, actual parallel language execution and additional providers
remain pending. Model weights, Ollama and Tesseract are not bundled. Signing is pending.
