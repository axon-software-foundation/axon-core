# Changelog

## [Unreleased]

### Added

- Common db-> connection facade and driver capabilities, retaining sql->/storage->query compatibility
  and the existing SQLite behavior. Runtime-local names, capacity and handles are shared across drivers.
- Native pinned DuckDB 2.0.1 static adapter with bound parameters, exact integer/decimal conversions,
  transaction ownership/cleanup, interruptible query budgets and configurable engine resources.
  Include local core/JSON/Parquet analytics, native regression cases and executable Axon acceptance.
  See DATABASES.md for explicit dialect/type/platform boundaries; published beta.1 assets are unchanged.

### Fixed

- Preserve Windows backslashes in the source-patch test's file-operation helper by using
  function scope instead of macro substitution. Normalize CMake input paths, propagate
  READ/SHA256 outputs explicitly, and declare the standalone script's CMake 3.20 baseline.

- Write the hash-verified DuckDB patch candidates in explicit binary LF mode on Windows.
  Preserve the final newline and literal C++ content, and regress Windows CRT text-write
  conversion on Unix CI as well as on Windows before accepting patched source bytes.

- Make the DuckDB source compatibility patch independent of editor indentation and script
  line endings. Recover only the hash-identified interrupted EntryCount-only patch, verify
  both candidate headers before replacing either, and regress formatting/recovery in CTest.

- Fix GCC 16 DuckDB source diagnostics without disabling warning categories: use a
  completion-independent C++17 reference wrapper and overflow-safe validity-mask arithmetic.
  Build the isolated native dependency with warnings as errors, preserve C++17, and
  invalidate CI dependency caches when the pinned compatibility patch changes.

- Build Windows DuckDB with Axon's active MinGW compiler instead of mixing pre-GCC-16
  emulated-TLS objects with the current UCRT64 runtime. Rescan the static engine/extension
  archive group to resolve cyclic helper references. Cache the native dependency in Windows CI.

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
