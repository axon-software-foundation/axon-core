# Validation and evidence

Candidate: 0.4.0-beta.1, prepared on published alpha.2 commit
b4a32bb40b189e422a1aa2a7e02f98187e80bc7e. Alpha.2's exact-tag
[CI run](https://github.com/axon-software-foundation/axon-core/actions/runs/46036394835) passed;
that historical evidence does not validate changes in beta.1. Earlier patch observations below
are explicitly historical. See BETA_SCOPE.md for the current release gates.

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

## Common database facade and native DuckDB (unreleased)

Base: main `0b0acea` (SQLite lifecycle stabilization). Add `db.duckdb` and `cli.duckdb`,
bringing CTest to 68 entries. All 18 native SQLite groups remain exercised through the facade;
unknown-driver fixtures now use PostgreSQL because DuckDB is implemented. No former success
fixture is disabled or converted into a fake. The existing SQLite driver implementation is
retained behind the common native adapter boundary.

Eleven DuckDB native groups cover shared names/handles/capabilities, exact typed values and
parameter validation, statement extraction, transaction ownership/cleanup, limits, request/parent
budgets, host cancellation and recovery, shared writes, independent memory databases, same-file
sessions, persistence/readonly/close rollback, CSV/Parquet and pure configuration validation.
`examples/validation/duckdb.axon` contains twelve asserted groups, including local window ranking
and compact model context without claiming an LLM response. Successful direct execution from a
separate temporary directory with spaces leaves no files. An added MODULES.md example executes
the actual db-> configuration/alias syntax under docs.examples.

Local evidence: Linux x64, GCC 14.2.0, C++17, CMake 4.4.5, Release with warnings as errors;
68/68 CTest passed (9.50 seconds). A fresh configure downloaded and hash-verified the official
DuckDB archive without a local DuckDB source override. A separate build reused that verified
extracted source and the previously pinned SQLite source. The Linux portable archive was created,
extracted and its self-tests/examples, including duckdb.axon, Python and beta acceptance, passed.
No separately installed DuckDB CLI/Python package was used. Engine artifacts are static; no
runtime DuckDB shared library is copied into the package.

These results do not establish native Windows/macOS, Docker, untested architectures or a broad
Linux ABI baseline. CI must verify the new commit, including MinGW static linkage and clean-PATH
portable execution. Published beta.1 assets are unchanged; a new version/release remains separate.
See DATABASES.md for deliberate type/dialect/transaction and resource-budget boundaries.

## Windows DuckDB TLS/link stabilization

The initial Windows integration failed at link time: its upstream MinGW archives referenced
`__emutls_v._ZSt11__once_call` / `__emutls_v._ZSt15__once_callable`, while current MSYS2 GCC 16
uses native TLS and no longer provides those symbols. Extension references to core skiplist
helpers also required archive rescanning. This was a build integration defect, not a missing
DuckDB CLI installation or a passing runtime acceptance.

Windows now builds the pinned official DuckDB source with Axon's selected compiler in an isolated
Release dependency project. Core/JSON/Parquet remain static; no replacement TLS symbols or reduced
runtime tests are used. GNU linkers rescan the archive group. The pinned source archive/commit,
selective extraction without test-data symlinks, compiler/recipe-scoped CI cache and longer cold
Windows build budget are documented in DATABASES.md.

Local verification (Linux x64, GCC 14.2, CMake 4.4.5): the Unix archive path passed 68/68 CTest
with the corrected link group (10.48 seconds). A full source-built engine/core/JSON/Parquet then
passed all eleven native DuckDB groups and the complete 68/68 suite (10.39 seconds), with strict
Axon compilation. The source download/hash/extraction/configure pipeline was separately exercised
without an offline override, including the curated source tree and the real upstream tag commit.
The source-built Linux portable archive also passed extracted self-tests/examples, including
DuckDB and Python/beta acceptance. Workflow YAML and cache configuration were checked locally.
Native Windows GCC 16 execution,
its clean-PATH portable acceptance and GitHub CI remain required; Linux source builds are not a
substitute for those checks. No Axon language/runtime semantics changed in this correction.

## GCC 16 clean source-build regression

The Windows GCC 16.2 report contained 310 DuckDB diagnostics: 291 incomplete-type SFINAE
warnings and 19 validity-mask string-operation overflow warnings. The reviewed source patch
fixes their causes; it does not add warning-category exclusions or alter the C++17 language
contract. The isolated DuckDB build treats enabled warnings as errors, and SQLite no longer
opts out of Axon's strict warning policy.

Source builds register one additional CTest, `db.duckdb.validity` (69 total; Unix native
archive builds retain 68). It includes the real Pipeline header, forward-declared reference
storage, conversions/reference identity, deferred callable invocation, concurrent read-only
reference access, all mask boundaries through 512 bits for uint8/uint64 storage, preservation
of existing tail bits and guard storage, and EntryCount arithmetic near UINT64_MAX without
allocating an enormous buffer. These checks supplement the existing real database and Axon
acceptance suites; they do not establish exhaustive coverage of the upstream engine.

Patch application is hash-guarded and idempotent. A local check applies it to pristine pinned
headers twice and verifies rejection of an unreviewed source change. ExternalProject tracks
the patch file as an input; CI cache keys include its contents.

Validated locally on Linux x64 with GCC 16.2.0, CMake 4.4.5, C++17 and strict Release flags:
source-built engine/core/JSON/Parquet and Axon completed with zero compiler/CMake diagnostic
lines in the configuration/build logs; all 69 CTests passed (12.77 seconds). Direct Axon
acceptance passed all 12 DuckDB and 9 SQLite lifecycle groups. Linux archive creation,
extraction and self-tests passed. An unchanged configure preserved the native options file
timestamp; the subsequent packaging rebuild issued no compilation commands. The same
project changes also passed 68/68 tests through the Unix native-archive path with GCC 14.2
(15.58 seconds), with no compiler/CMake warnings. The original Pipeline header reproduces
the GCC 16 diagnostic under -Werror, and the original EntryCount fails the maximum-size
arithmetic regression; both corrected cases pass. This is Linux evidence, not a native
Windows/Apple Clang run. Windows source/package acceptance and this revision's CI remain
required; no new tag or public release asset was created.

## Source-patch formatting and interrupted-state recovery

The earlier CMake patch relied on physical tabs inside multiline bracket arguments. Expanding
those tabs in an editor reproduces the reported `DuckDB compatibility patch verification failed`:
EntryCount changes, while the multiline SetAllValid match fails. The corrected script uses
escaped quoted strings, validates both complete results before any source replacement, and
recognizes only the exact SHA256-pinned intermediate state for recovery. Unknown source edits
remain errors. Final patched header hashes are identical to the previously validated engine.

`tests/test_duckdb_source_patch.py` reads only the two verified regular header members from the
SHA256-pinned source archive. Twelve cases cover pristine application, repeated application
without timestamp changes, CRLF scripts, tab expansion, reindentation plus CRLF, known partial
recovery, mixed pristine/patched headers, unknown edits to each header and a deliberately bad
candidate that must leave both original headers unchanged. The harness reproduces the failure
against the previous script and passes with the corrected script. It performs no arbitrary tar
extraction and uses only the Python standard library.

The automatic source-download path retains the archive and registers `db.duckdb.source_patch`
(70 CTest entries). Explicit offline source overrides retain 69 entries; the harness may be run
separately against the pinned source archive. Unix binary-archive builds retain 68 entries.
Local Linux GCC 16.2 strict configure/build passed without compiler/CMake warnings; the complete
offline-source suite passed 69/69 (14.15 seconds). The automatically registered source-patch test
also passed separately (all twelve cases). Native Windows execution of this revision remains
required. No runtime syntax, C++17 requirement, VERSION, tag or public release asset changed.

### Windows text-mode staged-output regression

The native Windows report subsequently passed the in-memory candidate check and failed the
on-disk staged check. CMake 4.4.4's file(WRITE) implementation opens a text-mode stream, which
converts LF to CRLF under the Windows CRT. Earlier editor-formatting tests reproduced another
fragility but did not cover this platform behavior. The corrected staged writer uses
file(CONFIGURE) with explicit LF output (binary stream), a single placeholder to preserve literal
C++ text, and one removed substitution-tail LF to account for the template terminator.

The source-patch harness verifies a Windows text-writer model byte-for-byte, then runs the real
patch under that model on Unix; on Windows it exercises the native writer. The preceding script
fails this case with the same `validity staged verification failed` message as the Windows log.
The corrected script passes it, in addition to the prior eleven cases. Both final source hashes
remain unchanged; no C++ engine or language behavior is modified. Native Windows UCRT64 acceptance
still remains required; Linux emulation is not described as a native Windows execution.

Implementation references:
- https://github.com/Kitware/CMake/blob/v4.4.4/Source/cmFileCommand.cxx
- https://cmake.org/cmake/help/v4.4/command/file.html#configure

### Windows path forwarding in the regression helper

The maintainer's Windows UCRT64 GCC 16.2/CMake 4.4.4/Python 3.14.5 log confirms a completed
source build without compiler warnings, passing native DuckDB/validity checks, all twelve
DuckDB Axon groups and all nine SQLite lifecycle groups. CTest reported 68 passes, the expected
Windows io.write_failure skip, and one failure in the source-patch regression helper. Its macro
re-evaluated backslashes in native Windows paths under unset CMP0219, producing a policy warning
and invalid escape error. This was a test-harness failure, not a native database failure.

The helper now uses a function and explicitly propagates READ/SHA256 output variables to its
caller. Python passes forward-slash CMake paths. A literal Windows path containing backslashes
is included in the byte-checked writer probe even on Unix, where the preceding macro reproduces
CMP0219 plus the invalid escape error. Successful probe, repeat and patch runs reject CMake
warnings. No warning category is suppressed and no CMP0219-specific workaround is needed.
The standalone patch and probe declare the existing CMake 3.20 baseline; this also prevents
legacy variable-expansion policy warnings on older supported CMake versions.

The twelve source-patch cases passed with CMake 3.20.5 and CMake 4.4.5 on Linux. The registered
source-patch CTest also passed. Native Windows rerun of this corrected helper remains required.
No C++ engine/interpreter code, original/final source hash or test registration count changed.
