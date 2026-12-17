# Axon Core CI

[.github/workflows/ci.yml](../.github/workflows/ci.yml) runs on push, pull request and manual dispatch.
All six jobs passed for published alpha.2 at `b4a32bb`; beta.1 changes require a new run.

| Job | Checks | Distribution boundary |
| --- | --- | --- |
| Linux GCC Debug/Release | CTest, suites and examples; Release also checks extracted archive | Native archive only; no distro-wide ABI guarantee |
| Windows UCRT64 Debug | CTest and examples with GCC | Source validation |
| Windows UCRT64 Release | Static portable, PE imports, hashes and extracted execution with reduced PATH | Windows candidate for review |
| macOS Apple Clang experimental | Native Release, CTest and examples | Non-blocking; no package or universal-binary claim |
| Linux Docker candidate | Multi-stage build/tests, then non-root execution | Local CI image; not published |

All builds use strict warnings. No baseline job requires Ollama, model weights, OCR or service credentials.
Markdown examples are checked through `docs.examples` in CTest; model-dependent snippets are syntax-only.
See [VALIDATION.md](VALIDATION.md) for counts and evidence boundaries.

macOS uses `continue-on-error: true`. A green workflow alone can hide a failing experimental job;
inspect its own conclusion. Do not claim architectures beyond the runner actually used.

## Permissions and integrity

Actions are pinned to full commits; Dependabot proposes updates that still need review and CI.
The workflow token has `contents: read` and checkout does not preserve credentials.
Fork PRs use `pull_request`, not privileged `pull_request_target` execution.
Candidate artifacts are retained for 14 days; CTest logs are uploaded on failure when available.
Compiler/configuration logs remain in the job log even when no CTest file was produced.

On tags, `check-release.sh` requires `v` followed by VERSION and a matching changelog heading.
The workflow does not create releases, push commits, sign binaries or publish images.

## Pinned curl downloads

Bundled curl (the Windows default, also usable on Unix) downloads curl 8.23.0
from `https://curl.se/download/curl-8.23.0.tar.xz` first, with the GitHub release
archive as an ordered fallback. Both URLs are constrained by the same existing
SHA-256; TLS certificate verification is explicit. The download has a 120-second
operation timeout and a 30-second inactivity timeout. No runtime HTTP timeout,
TLS backend, dependency version or compiler warning policy is changed.

This avoids making every clean Windows build depend on GitHub's transient signed
release-asset redirect, which has returned HTTP 618. CMake performs source fallback
inside the build; maintainers should not routinely need to rerun a job. If neither
source provides the verified archive, configuration still fails rather than using
unchecked contents or skipping validation. A verified archive already in the build
directory can be reused. This change does not add a shared Actions cache.

## Diagnose and release

Open the first failing step and preserve its complete diagnostic. A Windows BAD_COMMAND may mean
application-control policy prevented process startup; inspect system/CodeIntegrity evidence.
A timeout needs a located blocking operation, not an arbitrary increase in its limit.

Use artifacts from a trusted tag run in the official repository for releases, not an unreviewed PR/fork.
The Actions artifact-container digest differs from the portable `.zip.sha256`; do not substitute one
for the other. Follow [GITHUB_LAUNCH.md](GITHUB_LAUNCH.md) for exact-tag acceptance.
Configure required checks using actual job names. Keep experimental macOS non-required until its
support policy is decided; this document does not change branch protection.

## Python interop tests

BUILD_TESTING now requires Python 3.9+ (standard library only). Linux and Docker build stages
install python3; UCRT64 installs mingw-w64-ucrt-x86_64-python. CTest supplies the interpreter selected
by CMake through AXON_PYTHON. The new process, positive/parallel Axon and nine syntax-fixture checks
run without pandas, scikit-learn, Ollama or public HTTP. Optional ML acceptance is documented in
PYTHON_INTEROP.md and is not a CI dependency. Python is not copied into portable packages.

## Beta candidate checks

The source suite contains 55 CTest entries, including `beta.integration` and `release.metadata`.
The former uses real loopback HTTP, native SQLite and external Python/shell; it needs no live model.
The latter compares the exact CLI version with VERSION, the first changelog release, notes and CI tag.
`check-release.sh` also checks the release-note heading before compilation. Release packaging runs
integrated acceptance again against the extracted binaries and included example/runner. Live
Ollama acceptance remains a separate manual gate. No new workflow permissions are required.


## Optional external database component

The existing Axon CI matrix builds/packages the core without DuckDB. Its protocol fault tests
need no external engine. `duckdb-adapter.yml` is a separate Linux/Windows integration workflow:
build the optional executable, run component checks, create/extract its separate archive, then
run core acceptance against that extracted executable. Windows builds the SDK once per compiler/
recipe cache key in this workflow only; Debug/Release core jobs never build the SDK.

Adapter candidates are uploaded as `duckdb-adapter-*`, separate from base Axon artifacts. They
are not automatically attached to releases or installed into the core. Component checks are new
job names: assess them before merging this feature. Existing protected-branch check names remain
unchanged. The workflow uses path filters; do not require a path-filtered check for every unrelated
PR unless repository policy also supplies an always-running gate.


## Optional PostgreSQL service integration

`postgresql-adapter.yml` independently builds/packages the optional client adapter on Linux and
Windows UCRT64. libpq 17+ is a client SDK/runtime prerequisite for that component; the base
Axon workflow does not acquire or link it. The archive keeps libpq and server programs external.
Linux obtains PostgreSQL packages from the official PGDG APT repository; Windows uses the UCRT64 SDK.

Each job runs the full core suite with the extracted adapter and an explicitly owned temporary
PostgreSQL cluster, SCRAM credentials and generated verified TLS. The harness tests valid
connections, refused endpoints, missing databases/secrets, rejected passwords, CA trust and TLS
hostnames. Linux additionally targets a disposable Docker deployment. Fixture tools never change
or stop an existing service. No Docker or PostgreSQL server becomes a normal runtime dependency
of Axon. Adapter candidates are uploaded separately; neither workflow publishes a release.

The native Windows and Docker jobs must pass on the actual PR before acceptance. Their presence
in this workflow is not evidence that they ran in the development environment. See POSTGRESQL.md,
EXTERNAL_SERVICES.md and VALIDATION.md for scope and operator responsibilities.


### Windows PostgreSQL server selection

The PostgreSQL component job uses windows-2025 and its PGBIN-provided independent server for the
owned fixture. UCRT64 still supplies the compiler and libpq SDK/runtime. This separates server and
client toolchains and avoids using the UCRT64 PostgreSQL 19.0 server build that crashed during the
maintainer's extended-query rejection test. The full SQL rejection test remains enabled. The runner
must provide the configured server tools; absence is a job failure, never a silent skip/fallback.

The general external-transport test adds byte-exact multiline frames and Windows sharing-lock and
parent-budget regressions. Its fake protocol worker remains test-only; real PostgreSQL acceptance
continues to use an actual server. No workflow result is claimed until its PR job has run.

## Independent MongoDB connector

`.github/workflows/mongodb-adapter.yml` builds/tests the separate client adapter on Linux and
Windows UCRT64, extracts its archive, then runs the complete core suite with an owned SCRAM/TLS
MongoDB fixture. Pinned prerequisites are explicitly downloaded with SHA256 checks by a test-only
script; no core configure/build step downloads a MongoDB client/server. Linux builds client 2.5.8
outside the core; Windows builds an isolated OpenSSL-backed client with distinct runtime library
basenames to avoid loading a system Schannel DLL. Neither operation belongs to the base build. The fixture uses 7.0.30.
The adapter runtime SDK remains an external dependency; it is not hidden inside the core archive.
The fixture bootstrap helper is never installed. The existing SQL/HTTP/Python/core jobs remain active.

The explicit MongoDB prerequisite step applies the reviewed OpenSSL 4.1 compatibility patch
and runs its source-integrity/idempotence tests before SDK compilation. Warnings stay errors.
Both DNS-SAN and IP-SAN real-service fixtures run through CTest when MongoDB paths are configured.

`mongodb.transactions` additionally starts its own single-node replica set, keyfile, temporary
users and verified TLS. The test-only helper initiates that owned replica and arms a failCommand
network failure for commit uncertainty. This is never run on the operator's existing service.
Core tests also exercise legacy handshake compatibility and reject unsupported transaction
requests locally without killing an older adapter. See MONGODB_TRANSACTIONS.md for full builds.

Adapter 0.3.0 candidates are extracted from versioned component archives before integration.
CTest also registers mongodb.bulk (standalone) and mongodb.bulk_transactions (replica set with
real insert/update transport failpoints). Both run English Axon examples with temporary JSON
profiles; the existing Python coordinator only prepares resources and invokes the actual runtime.
No additional Python implementation of database operations is introduced. Bulk/classic SDK command
observation distinguishes confirmed indexed write errors from later unknown transport outcomes.

## Data-layer integration

`.github/workflows/data-layer.yml` adds `Four real engines / Linux` on relevant PRs/main pushes
and manual dispatch. It builds/packages all three independent adapters, configures the complete
real-service suite, requires `data.layer` to be registered, packages the core and repeats the
scenario using the extracted package's runner/example and extracted adapters. PostgreSQL/MongoDB
fixtures own their temporary data, credentials and processes. The job publishes failure diagnostics,
not releases, and does not change the existing per-adapter or platform checks. Windows full commands
are in [DATA_LAYER_ACCEPTANCE.md](DATA_LAYER_ACCEPTANCE.md); integrated macOS packaging stays pending.

## Linux Docker base-image authentication and source newlines

The candidate image uses digest-pinned Docker Official Ubuntu 24.04 from ECR Public in both Ubuntu
stages. Its isolated job-local empty DOCKER_CONFIG avoids inherited registry credentials. The default
base-image path no longer uses Docker Hub's token endpoint; no Docker Hub/AWS login is needed.
CTest, native/extracted packaging and non-root runtime smoke checks remain mandatory. Registry
access failure is not treated as a passing build.

`python.line_endings` runs real LF and CRLF source copies, including multiline Python, imported Axon
helpers, parallel interop, deadlines and beta HTTP/data/interop acceptance. `python.process` also checks
raw CR/mixed newlines, tabs, physical multiline strings, preserved escapes and genuine indentation
errors. This catches a Windows-checkout-to-Linux Docker regression without needing Docker for the
focused test. See [DOCKER_BUILD.md](../DOCKER_BUILD.md) for the actual container build and smoke checks.
