# Validation and evidence

Candidate: 0.4.0-beta.1, prepared on published alpha.2 commit
b4a32bb40b189e422a1aa2a7e02f98187e80bc7e. Alpha.2's exact-tag
[CI run](https://github.com/axon-software-foundation/axon-core/actions/runs/46036394835) passed;
that historical evidence does not validate changes in beta.1. Earlier patch observations below
are explicitly historical. See BETA_SCOPE.md for the current release gates.

## Explicit RAG in current source

`rag.integration` runs the full RAG Axon program against real private HTTP sockets and persistent
SQLite: LF/CRLF, multilingual input, idempotent publication, exact cosine/filtering, whole-chunk context
budgets/citations, explicit generation, failure preservation, request/parent deadlines, parallel queries,
generation conflicts, owner cleanup, reopen and offline local validation. It also rejects modified
stored chunk/vector checksums, wrong format versions and invalid declarations. Fixtures are protocol
evidence, not semantic quality or live model acceptance. `cli.rag_profiles` and the runnable RAG reference
require no service. The separate live example requires operator-managed Ollama/models. See [RAG.md](RAG.md).

## Named embedding clients in current source

`embedding.clients` validates LF/CRLF Axon programs through isolated real HTTP fixtures, schema/import/
flow/readonly contracts, bounded parallel callers, deferred environment lookup, strict vector errors,
no retries/redirects, timeout recovery, parent expiration and valid legacy semantic index compatibility.
`embedding.transport` verifies real trusted/untrusted TLS, hostname rejection, auth headers, host
cancellation, close cancellation, queued parent deadlines and runtime/owner isolation. Synthetic vectors
are test-only protocol data, not model quality evidence. `docs.examples` executes the service-free
reference. Live Ollama requires the separate example; do not report it as run from these fixtures.
See [EMBEDDING_CLIENTS.md](EMBEDDING_CLIENTS.md). Adapter source builds are checked against the extended native value type; the external database wire
protocol is unchanged. MongoDB codec tests reject both embedding resource types as BSON data.

## Native database declarations in current source

`database.declarations` runs `tests/run_database_declarations.py` against the real CLI, copying the
complete `examples/validation/database_declarations.axon` and its module helper into LF and CRLF
source trees. It runs from an unrelated temporary working directory and rejects malformed schemas,
name collisions, invalid flow references, misplaced declarations and private import access.
Positive acceptance uses real SQLite, transactions, independent parallel sessions, readonly native
attributes, explicit type boundaries and existing JSON/dictionary configuration APIs.
`docs.examples` executes the complete examples in [DATABASE_DECLARATIONS.md](DATABASE_DECLARATIONS.md).
External driver schemas are validated without opening services; live engine evidence remains the
separate adapter and four-engine acceptance suites. Full baseline/platform checks remain required.

## Agent model attributes and text protocols

`provider.attributes` executes the full [Axon protocol example](../examples/validation/model_providers.axon)
in LF/CRLF copies through real isolated loopback HTTP services. It verifies per-provider wire formats,
authentication header placement, task output context, agent/task/pipeline calls, four independent
requests with paired overlap on bounded two-or-more-worker pools, no automatic replay/redirect,
bounded responses, child/parent deadlines, error-body redaction,
secret deferral and invalid configuration diagnostics. Fixtures are test-only protocol responses,
not live model generation or evidence of a commercial account's access/quota.
`provider.tls` verifies all three cloud adapters against ephemeral trusted/untrusted/hostname-mismatch
fixtures with normal HTTP revocation policy and checks cancellation before dispatch and usage counts.
`docs.examples` executes the complete service-free Markdown examples in MODEL_PROVIDERS.md.
The live Axon example remains optional and requires operator-selected models and credentials.

## Run the baseline

From the source root on Linux or experimental macOS:

```bash
bash scripts/validate.sh Release -DAXON_WARNINGS_AS_ERRORS=ON
```

Windows Git Bash with MSYS2 UCRT64 GCC/Ninja:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
bash scripts/validate.sh Release -G Ninja -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 -DPython3_EXECUTABLE="$AXON_PYTHON" -DAXON_WARNINGS_AS_ERRORS=ON
```

CMake 3.20+, CTest, a C++17 compiler and the selected build tool must be installed.
Use a new `AXON_BUILD_DIR` when changing generator/compiler. The script configures/builds,
runs CTest and both suites through `axon test`, then executes functions, imports, tasks and
delays examples. It stops on failure. Python 3.9+ is required for the complete test suite; no model,
OCR tool or public network service is required.
The baseline's external-service detection can print an informational Ollama-unavailable message.

## Logical short-circuit stabilization after beta.1

Six interpreter regression groups cover both operator spellings, all boolean combinations,
non-boolean truthiness, skipped and required errors, required left operands, native SQLite
evaluation count/order, nested expressions and independent parallel branches.
`cli.logical_short_circuit` executes the full service-free acceptance program; `docs.examples`
also executes the logical guard example from LANGUAGE.md. This adds one CTest entry (56 total).
The interpreter case count below describes the historical baseline, not these additions.

```bash
./build-validation/axon run examples/validation/logical_short_circuit.axon
```

On Windows use `./build-validation/axon.exe`. No model, Python block, shell command,
network service or persistent database is used by this example. The complete CTest suite
still requires the documented test dependencies. Changed behavior: skipped RHS effects no
longer occur; move intentionally unconditional work to a separate statement.

## Native CSV/JSON argument stabilization

Eight interpreter regression groups cover missing/extra arguments, primary input types,
row container shape, invalid delimiters (including NUL/CR and UTF-8 multibyte text), finite
bounded indentation, paths, unknown functions, diagnostic messages, valid defaults and
parallel recovery. `cli.native_data_arguments` executes eight acceptance sections, including
invalid writes that preserve sentinel files and valid write/read/cleanup. Two CLI negative
cases verify uncaught CsvError/JsonError diagnostics and exit status 1. Together these add
three CTest entries after the logical correction (59 total). MODULES.md includes a runnable
error/recovery example checked by docs.examples.

```bash
./build-validation/axon run examples/validation/native_data_arguments.axon
```

Use `.exe` on Windows and a writable directory. The example refuses to overwrite existing
`axon-native-arguments.json` / `.csv` test files and removes files on successful completion.
No external service, model or Python block is required. It tests argument validation, not
complete CSV/JSON format conformance, atomic writes or all native-module contracts.

## Data format integrity after native argument validation

`documents.integrity` adds ten focused C++ groups covering JSON grammar, Unicode/surrogates,
invalid UTF-8, depth, exact finite-double round trips (including extremes/subnormals), custom
comma-decimal locale, multiline CSV, quoted scalar types, full dictionary schema and malformed
CSV. `cli.data_format_integrity` runs nine sections of the real Axon acceptance program,
including file preservation and parallel recovery. Two CLI negative cases assert exit status 1
and format errors; an interpreter group checks catchability and the HTTP JSON-body error boundary.
The numeric regression also covers the libc++ range-condition behavior for valid nonzero
subnormal doubles: accept only a fully consumed finite subnormal result, retaining rejection
of overflow, syntax errors and nonzero underflow-to-zero. Both JSON and CSV are checked in C++
and the existing Axon acceptance program; no test is disabled to accommodate the platform.
Together these add four CTest entries (63 at the format-only boundary). MODULES.md also supplies an executable example.

```bash
./build-validation/axon run examples/validation/data_format_integrity.axon
```

Use `.exe` on Windows, a writable cwd and no preexisting axon-format-integrity.json/.csv.
The example refuses existing test files and removes its files on successful completion.
No model, public network or Python block is required. Numeric tests verify stored doubles,
not arbitrary-precision arithmetic; CSV null/missing values intentionally return empty text.

## Write/close result stabilization

`cli.file_write_status` runs five portable Axon sections: write/append readback, buffered
payloads and overwrite, JSON/CSV fidelity, directory-target open failures, and recovery/cleanup.
`io.write_failure` runs real small and large rejected writes for all four functions against
Linux `/dev/full`, then verifies recovery to a normal file. This fixture uses no substitute
for production I/O. CTest reports it as skipped (exit code 77) when the device is unavailable;
that does not establish deferred-error coverage on those platforms. Total: 65 CTest entries.

```bash
./build-validation/axon run examples/validation/file_write_status.axon
```

Use `.exe` on Windows and a writable cwd. The sample refuses existing axon-write-status test
files/directory and removes its resources on success. Returning false does not roll back partial
writes or certify atomic/durable storage; existing pre-opening format validation is unchanged.

## What the checks establish

- Runtime suite: 33 cases covering graph traversal, actor state, scheduler and runtime/session memory.
- Interpreter suite: 141 cases covering expressions, functions, task input/output and delays, among others.
  Eight new cases cover strict user-function arity, closures, recovery and rejection before side effects.
- Baseline CTest: 55 entries, including the two suites, CLI regressions/version and `docs.examples`.
  The new CLI cases check direct and imported arity failures, exit status and call-line diagnostics.
  CTest reuses suites; do not add these counts as independent unit tests.
- `docs.examples` reads the actual `axon` fences from README, LANGUAGE and MODULES. Each is marked
  `run` or `check`: self-contained examples execute with assertions, model-dependent examples receive
  syntax checks only. An unmarked fence, parser error, execution error or timeout fails the check.
- Seventeen execution-control cases cover budgets, inheritance, cancellation and provider failures.
- `provider.transport` adds nine real loopback socket cases; no model or external network is used.
- `cli.flow_timeout` and `cli.provider_missing` assert exit status 1 for unhandled errors.
- CLI negative cases must appear passed: the test asserts the expected failure/diagnostic of the program.
- `cli.http_invalid_url` rejects non-HTTP schemes without an external request.
- `http.transport` has 14 local HTTP/TLS cases, including trusted CA and failed trust/hostname checks.
  TLS fixtures generate a temporary PKI and serve a signed CRL over loopback for Schannel.
  The revoked-chain case checks OpenSSL CRL validation everywhere and the HTTP client on Schannel.
- Interpreter HTTP cases include strict JSON/options, catchable timeouts and rendezvous-proven request overlap.
- `pdf.progress` now registers the standalone PDF regression in CTest.
- A recording provider in interpreter tests verifies actual constructed messages; it is not a production
  provider and is not evidence of live model responses.

Run only documentation checks (use your configured build type):

```bash
ctest --test-dir build-validation -C Release --output-on-failure -R '^docs\.examples$'
```

Individual examples are in [examples/validation](../examples/validation).
`axon check` only checks the entry file; use `run` for import resolution and runtime behavior.
The runtime suite includes intentional invalid actor transitions; their diagnostic is expected
when the enclosing negative test passes.

## Recorded platform evidence

The public HTTP working-tree change passed strict local Linux GCC 14.2 Release tests. The HTTP/TLS
transport suite also passed against the pinned minimal curl 8.23.0 build. The existing 33 runtime
cases and expanded 129 interpreter cases remain part of CTest. These observations do not validate
Windows Schannel, macOS, Docker or the final packaged download; those require this change's CI.

The parallel change passed local strict Linux GCC 14.2 Release validation. Its added cases include
21 interpreter concurrency/isolation cases, two generic scheduler cases and two CLI checks.
The 124-case interpreter and 33-case runtime suites were also exercised with ThreadSanitizer;
no races were reported in those cases. Local optional integration checks also exercised real Tesseract
OCR and Python in parallel branches, including multiline context injection and print/result handling.
This is focused evidence, not proof that arbitrary native calls or third-party adapters are thread-safe.
Windows/macOS and the live Ollama parallel example remain manual/CI acceptance requirements.

The execution-control patch was built locally on Linux GCC 14.2 Release with warnings as errors
and fortified headers. Its 28 CTest entries passed, including 103 interpreter cases and nine transport
fixture cases. Windows/macOS and real Ollama failure/recovery require acceptance of this patch.

The strict user-function arity change was locally built on Linux with GCC 14.2, Release,
`AXON_WARNINGS_AS_ERRORS=ON` and `_FORTIFY_SOURCE=2`. All 25 CTest entries passed, including
31 runtime cases, 86 interpreter cases and the checked Markdown programs. Windows and macOS
validation of this change still belongs to the PR's CI; previous runs do not certify this patch.

The baseline [Axon CI run](https://github.com/axon-software-foundation/axon-core/actions/runs/44988638334)
at `7a1537f` passed all six jobs: Linux GCC Debug/Release, Windows UCRT64 Debug/Release,
experimental macOS Apple Clang and Linux Docker. That run had 22 CTest entries before `docs.examples`.
The documentation/package changes need a new CI run; old checks do not validate new files.

Windows strict GCC 16.2 builds and the portable were also tested manually on a second Windows machine.
Real Ollama task chaining was manually confirmed on Windows using `llama3.2`.
Local Linux OCR checks covered reading a synthetic image and rejecting failed/stale output;
OCR is not part of the baseline CI matrix. These observations do not certify every tool/model version.

## Optional integration checks and remaining gaps

```bash
./build-validation/axon run examples/validation/ollama_tasks.axon
```

Use `.exe` on Windows. Start Ollama and install `llama3.2` first. Confirm actual model calls and
inspect that the second task receives the first output; generated prose is nondeterministic.
A skipped call or passthrough result does not count as success.

Further integration coverage is needed for PDF/Office fixtures, OCR languages, images,
semantic retrieval/persistence, all memory TTL cases, shell/Python platforms and model/GPU options.
macOS packaging, Linux distro/ABI compatibility, signing and other architectures remain open.
A syntax-only sweep of all 31 existing `.axon` examples passed 30; `examples/flows_v1.axon`
failed parsing because it retains placeholders/old declarations. See [examples/README.md](../examples/README.md).
Historical examples outside the validation directory may require files/services or contain old syntax;
they are not silently treated as validated release examples. Their migration is tracked in the roadmap.

## Initial native SQLite acceptance (historical)

The working-tree SQL implementation adds sql.native (11 focused C++ cases), eight interpreter
regressions, cli.sqlite and an executed MODULES.md example. These SQL runtime cases require no Python, database server
or sqlite3 executable. They cover native bindings, transactions, cancellation, limits, persistence,
read-only files, foreign keys, parallel composition and unfinished-branch transaction rollback.
Linux Release passed 34/34 CTest checks; Debug native SQL acceptance and the pinned source fetch are
also checked locally. Native Windows/macOS and clean-machine acceptance remain pending for this patch.

## Contextual flow database registry

The registry block adds four interpreter cases and one native SQL validation case (12 SQL cases total).
CTest now has 48 entries, including the complete flow_database.axon positive acceptance, the maintainer's
extended sqlite_test.axon and twelve expected-failure declaration files. The latter verify check/run
phases, controlled diagnostics and that main never executes for an invalid declaration. Positive cases
cover ordinary database variables/parameters, active/default/named flow registries, lazy configurations,
validation without opening, main/functions/parallel, recipe reuse, transactions and lifecycle.
The positive SQLite/Markdown examples are migrated to the same registry shape.

## External Python/shell process acceptance

The working tree adds five CTest entries (53 total): python.process, python.python_interop,
python.interop_parallel, python.deadline and python.syntax_errors. The process executable has 12 focused cases;
syntax acceptance checks nine expected-failure Axon files. The full positive example has seven
PASS groups covering inputs/outputs, errors, source-relative imports, classes/functions, context
isolation, parallel and shell handoff. The 141 pre-existing interpreter cases remain unchanged.
Python 3.9+ is required for BUILD_TESTING; scikit-learn/pandas are not automated-test dependencies.
The optional python_ml.axon example requires scikit-learn and is separate from CTest; local execution
passed with scikit-learn 1.8.0. Strict Linux Release passed 53/53 CTest. The merged implementation
baseline passed native Windows/macOS CI; alpha.2 version/tag acceptance is a separate step. See PYTHON_INTEROP.md for the exact contract.

## Alpha.2 preparation boundary

The implementation baseline 6f34ba7 passed all six Axon CI jobs: Linux GCC Debug/Release,
Windows UCRT64 Debug/Release, experimental macOS Apple Clang, and Linux Docker. Windows Release
includes the corrected portable Python path and extracted-package acceptance. This is evidence
for that commit, not a future version PR/tag. Revalidate the version-preparation commit and exact
v0.4.0-alpha.2 artifacts, with fresh checksums; never relabel an alpha.1 archive.

## Beta.1 preparation

Two additional checks bring CTest to 55 entries. `beta.integration` runs the actual Axon CLI
against a standard-library loopback fixture; a rendezvous requires two API requests to overlap.
It validates typed SQLite aggregation, a tentative insert rolled back after a constraint error,
explicit Python bindings/tuple conversion/copy isolation, compact context, HTTP 503 recovery,
Python exception recovery and shell result cleanup. No LLM response is fabricated.

`release.metadata` compares VERSION, CLI, first changelog entry, release-note heading and CI tag.
This directly covers the alpha.2 tag/VERSION mismatch that stopped its initial tag build.
The extracted portable checks now run the same integrated program from a directory with spaces.
The runner and Axon example are included in the portable; Python remains an external dependency.

Run the source harness after the complete build in RELEASING.md. Add `--ollama` for actual model
context handoff, then run ollama_tasks.axon for real two-task chaining. Review generated facts
manually and record OS/runtime/model details. Automated fixtures alone do not establish live
model behavior. Beta.1-specific native Windows/macOS/Docker and manual Ollama acceptance must
be recorded after the preparation PR/CI; they are not inferred from alpha.2.

### Local beta.1 evidence — 27 November 2026

A fresh source tree matched every blob of public main b4a32bb before applying this preparation.
A separate Linux Release build used GCC 14.2.0, CMake 4.4.5, Python 3.12.14 and
AXON_WARNINGS_AS_ERRORS=ON. All 55/55 CTest entries passed, including beta.integration and
release.metadata. The CLI reports 0.4.0-beta.1. SQLite used the existing verified pinned source
override; native system curl/OpenSSL were used. No runtime C++ source was changed.

A focused metadata regression probe accepted a branch and matching beta tag, and rejected seven
cases: mismatched/empty tags, stale VERSION, stale notes, an older first changelog release,
invalid semantic version and a CLI/source version mismatch. The shell pre-build check separately
accepted branch/matching-tag metadata and rejected an alpha.2 tag for this beta source.

Native Windows/macOS, Docker and live Ollama acceptance for this new revision remain pending;
use its own PR/tag CI and record manual results rather than carrying forward alpha.2 evidence.

The Linux portable target also passed archive creation, extraction and payload hash comparison,
native suites/examples, external Python and the integrated HTTP/SQLite/Python/shell runner against
the extracted executable from a directory with spaces. This local package records a preparation
checkout, not an official beta tag; do not upload it as a final release artifact. Final beta assets
must be generated/accepted from the reviewed beta tag with their own hashes and source identity.


## SQLite lifecycle and statement-guard stabilization

This block adds `cli.sqlite_lifecycle` (66 CTest entries total) and expands `sql.native`
from 12 to 18 focused groups. New regressions demonstrate that duplicate connection names and
registry overflow are rejected before opening/creating their target files. Concurrent requests
for one name create exactly one database, and failed opens release pending reservations.

The single-statement guard no longer prepares rejected trailing SQL. Tests cover a trailing
`PRAGMA foreign_keys=OFF`, a prepare-time PRAGMA as the first statement of a rejected batch,
valid PRAGMA changes, comment/semicolon tails and trigger bodies with internal semicolons.
Constraint enforcement and data remain intact after the rejected calls.

`examples/validation/sqlite_lifecycle.axon` has nine executable groups: rejected/failed opens,
statement-count guard, savepoints/constraint recovery, persistence/close rollback/stale handles,
branch transaction ownership, unfinished-branch rollback, shared writes/independent workers,
file-lock timeout/recovery, and limits/raw SQL/cleanup. It requires only native SQLite and a
writable current directory; successful execution deletes its unique database files. Host
cancellation remains covered by the existing native test, rather than simulated inside Axon.

The newly added duplicate-file and trailing-PRAGMA regressions fail against the unmodified
baseline. Local results and OS/compiler boundaries for this delivery are recorded in its PR body;
passing a local run does not establish Windows/macOS or future-commit acceptance.


## External DuckDB component (unreleased)

The core build has no DuckDB engine dependency. Its default suite adds `db.external_transport`
and `cli.external_data_errors`, exercising missing-executable/schema/registry recovery and a
test-only fault executable. Eleven transport groups cover tagged primitive/nested/binary/NUL
values, malformed/deep inputs, PATH and Unicode/spaced paths, startup/protocol errors, SQL error
recovery, concurrent response correlation, parent/local cancellation, forced termination, process
death, malformed responses, diagnostic bounds and private-directory cleanup. These tests do not
claim to execute SQL in DuckDB.

Real acceptance requires a separately built/installed adapter and the optional root setting
`AXON_DUCKDB_ADAPTER_TEST_EXECUTABLE`. This registers `db.duckdb` (eleven C++ groups) and
`cli.duckdb` (twelve Axon groups) against the real engine. SQLite's existing tests remain required.
The default suite has 68 CTest entries; real-adapter integration adds two, for 70. Source SDK
validity/patch tests belong only to the independent adapter project, never the base suite.

The component's portable target extracts its own archive before checking its executable. The
separate CI workflow runs real SQL acceptance with that extracted adapter. Normal core CI and
base archive smoke checks remain engine-free, including asserted missing-dependency recovery.
Native Windows and macOS evidence must come from their corresponding CI/user runs; local Linux
checks do not establish cross-platform execution. No previously published binary is replaced.


Local Linux verification for this delivery: GCC 16.2 Release configured/built cleanly with
warnings-as-errors; the engine-free core suite passed 68/68, and the real integration suite passed
70/70 using the separately packaged/extracted GCC 16.2 adapter. GCC 14.2 Release also passed
70/70 with the independent real adapter. Eleven transport groups and all real SQL/Axon groups
passed; three repeated runs of the focused transport/DuckDB tests passed. The moved source-patch
harness passed all twelve cases against the pinned archive. A source-project configuration probe
preserved literal LF options and their timestamp across unchanged reconfiguration.

Both separate adapter extraction/version checks and base portable extraction/self-tests passed.
The default core compile graph contained no DuckDB SDK/adapter sources, and the base archive
contained no DuckDB engine libraries, executable or engine notices. The GCC 16.2 Linux Axon CLI
was 3,213,752 bytes; the optional adapter was about 76 MB. These are native local measurements,
not Windows/macOS sizes or a performance benchmark. Windows component/source-build and macOS
runtime acceptance for this revision remain CI/user checks; no Windows binary was produced here.


## Optional PostgreSQL service acceptance (unreleased source)

The default core registers `cli.postgresql_config` without libpq, a server or an adapter. It
checks connection schema, missing dependencies, flow configuration and shared-name recovery.
With `AXON_POSTGRESQL_ADAPTER_TEST_EXECUTABLE`, the build also creates axon_test_postgresql.
`AXON_POSTGRESQL_SERVER_BIN` enables `postgresql.managed`, an owned disposable real native service
with SCRAM and verified TLS. Alternatively, `AXON_POSTGRESQL_TEST_CONFIG` enables `db.postgresql`
and `cli.postgresql` against an existing dedicated user-managed test database.

The C++ suite has thirteen groups: registry/capabilities; primitive/binary/exact values;
SQL binding and one-statement guards; failed transactions and ownership; savepoints/owner cleanup;
native batch behavior; streaming limits/recovery; deadlines/cancellation; concurrent writes and
independent sessions; read-only/lifecycle; lost-backend recovery; connection strings/overrides;
and unsupported COPY cleanup. `examples/validation/postgresql.axon` has ten executable groups
covering the public syntax, raw SQL, result envelopes, parallel sessions and cleanup. The harness
also runs a connection-string environment variant and negative endpoint/authentication/TLS cases.
Fixtures require real PostgreSQL; no fake adapter proves SQL correctness.

`tests/run_postgresql_docker.py` targets a disposable loopback-only container explicitly, while
`tests/run_postgresql_acceptance.py` can target an operator-provided local/remote service. All SQL
acceptance tables are TEMP. The tests terminate only their own dedicated test backend to verify
connection loss; use a dedicated test account/database, not production credentials. `readonly`
is a session preference, not a security mechanism.

Counts depend on the optional services selected: default core 69 tests; adding the owned native
PostgreSQL fixture gives 70; adding the two real DuckDB tests as well gives 72. The standalone
PostgreSQL component has two tests (version/protocol and lexical parameter validation). These
counts do not count individual assertions. See the delivery validation record for what actually
ran; Windows/Docker/macOS validation must not be inferred from Linux-only results.


## PostgreSQL rejected-connection recovery regression

The standalone component has four CTests. adapter.diagnostic_text preserves valid multilingual
UTF-8, escapes unknown bytes/NUL and verifies JSON-safe publication. adapter.auth_diagnostics uses
a test-only loopback PostgreSQL startup rejector: legacy/invalid diagnostic bytes and valid UTF-8
must produce SQL error envelopes while the SAME adapter PID remains alive and serves subsequent
requests. The unchanged pre-fix adapter fails this regression by exiting during JSON publication.

Real-service acceptance additionally runs postgresql_auth_recovery.axon. It holds one valid session
open, attempts an absent user/database and (under --scram-checks) an incorrect password, then checks
the held backend PID and a fresh valid connection after each rejection. The native TLS/SCRAM and
Docker SCRAM jobs run this automatically via run_postgresql_acceptance.py. Caller configuration
names are removed only from isolated test copies. No production DB, user or connection is created.
No core CTest count increases: these cases extend the existing managed/real-service harness.

## Dictionary presence acceptance

`cli.dictionary_presence` executes the nine asserted groups in
`examples/validation/dictionary_presence.axon` without a model, Python or database service.
`cli.dictionary_argument_error` checks the nonzero CLI exit and uncaught DictError diagnostic.
Interpreter tests additionally check bool results, exact keys, nonmutation and recovery.
The executable MODULES.md dictionary example is included in `docs.examples`.
These tests do not establish MongoDB support or exhaustive correctness of unrelated modules.

## External MongoDB milestone

`cli.mongodb_config` runs without an installed SDK/adapter/server. The independent adapter's
`adapter.bson_codec` tests exact native/canonical types and rejected representations. The real
`mongodb.managed` test is registered only when adapter/server/test-helper paths are explicitly
configured; it creates a separate SCRAM/TLS service and exercises the eleven-group Axon example.
Other core builds do not gain an SDK requirement. `docs.examples` also executes pure MongoDB
configuration validation, and extracted core packages run the service-free configuration example.
Native workflow definitions are not acceptance evidence until their exact commit checks pass.

OpenSSL 4.1 client compatibility uses a pinned-source, idempotent patch with original/result
SHA256 guards. Run tests/test_mongodb_client_patch.py against the original SDK archive.
`mongodb.managed_ip` additionally validates a real IP-SAN certificate and rejects an incorrect
DNS identity. These cases complement the original DNS-SAN/trust/authentication acceptance.

`mongodb.fixture_certificates` is registered with the managed MongoDB tests. It checks that
the disposable CA and server leaf are distinct, the chain has server authentication purpose,
and DNS/IP identities and untrusted CAs are rejected correctly. It also verifies independence
from an unrelated OPENSSL_CONF. This regression protects Windows mongod from duplicate
CA/leaf insertion; the real managed tests still establish server startup and client behavior.

## MongoDB replica-set transactions

`mongodb.transactions` runs the existing document acceptance plus seven asserted transaction
groups and a real commit-network-failure case. It requires explicitly configured external
adapter/server/test-helper paths and creates an authenticated single-node replica set with TLS.
It validates multi-collection commit/rollback, isolation, failed-transaction recovery, branch
ownership, unfinished/failed branch cleanup, independent transactions and close/reconnect.
The standalone DNS/IP fixtures reject begin while retaining CRUD and run mongodb_json.axon.
The test-only failpoint runs only in the owned replica fixture, never against a user profile.

`db.external_transport` adds optional handshake feature parsing, malformed metadata rejection
and legacy-adapter transaction rejection that preserves CRUD. Protocol fakes remain test-only;
transaction semantics use a real MongoDB service. Builds and direct examples are documented in
[MONGODB_TRANSACTIONS.md](MONGODB_TRANSACTIONS.md). Native Windows/macOS and any additional
server/SDK/deployment must establish their own exact-commit evidence.

## MongoDB bulk writes

`mongodb.bulk` runs the twelve-group MongoDB-only JSON example on an owned standalone service;
transaction-only groups are explicitly skipped there. `mongodb.bulk_transactions` runs the same
example on an owned SCRAM/TLS replica set, including transaction isolation/rollback/owner cleanup,
then fails a first insert and an update after an earlier duplicate through real command failpoints.
The second case protects against SDK aggregates masking a later transport failure. No write replay
or successful partial envelope is accepted after those failures. `db.external_transport` additionally
rejects bulk calls locally for a legacy MongoDB adapter without damaging its existing CRUD.

The Axon example verifies all six models, original indexes, exact BSON IDs/native binary/upserts,
ordered prefix versus skipped suffix, unordered/no-match behavior, partial many-write effects,
1000/1001 model limits, aggregate BSON and metadata budgets, prevalidation without writes and
independent sessions. The original CRUD/transaction/interop/SQL tests remain active. Models that
fail outside a transaction may themselves have changed some documents; reported counters are
not a full reconciliation. See [MONGODB_BULK.md](MONGODB_BULK.md) for exact semantics and builds.

## Four-engine composition

The opt-in `data.layer` CTest uses real native SQLite and independently installed DuckDB,
PostgreSQL and MongoDB adapters. It composes owned PostgreSQL/MongoDB authenticated TLS fixtures
and runs `examples/validation/data_layer.axon` twice from a private unrelated working directory.
The harness verifies exact context contents in addition to the nine Axon acceptance groups.
All six external resource paths must be configured; absent registration must be detected with
`ctest --test-dir build-data-layer -C Release -R '^data\.layer$' --verbose --no-tests=error`.
See [DATA_LAYER_ACCEPTANCE.md](DATA_LAYER_ACCEPTANCE.md) for full from-empty build, package and
extracted-core commands. Existing per-engine suites remain necessary. A successful Linux run
is not native Windows/macOS acceptance or a general performance/token-saving benchmark.

## Python source line endings

`python.line_endings` writes actual LF/CRLF fixtures into a temporary tree and runs the real Axon and
Python processes. It includes the documented newline example, imported Python interop, parallel interop,
flow timeout (exit 1, TimeoutError and no continuation) and the beta local HTTP integration. Tests never
rewrite the checkout or normalize the expected error away. The C++ `python.process` suite separately
covers CR/mixed input, tabs, nested indentation, multiline strings and unchanged explicit escapes.

For this fix the focused gate is `ctest --test-dir build-python-crlf -C Release -R '^(python\.|beta\.integration$)' --output-on-failure --no-tests=error`.
Run the complete suite and the actual Docker build after the focused gate. The Docker runtime remains
non-root and retains version, test and task-example smoke checks.
