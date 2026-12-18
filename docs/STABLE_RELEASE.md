# From beta.1 to a stable release

Beta.1 is published, with its fixed scope in BETA_SCOPE.md. Main includes additional unreleased
data capabilities. Select and validate a new candidate separately; version preparation is not publication.

## Beta surface

Preserve documented core values/control flow, functions/imports and diagnostics; agent/task
chaining; cooperative budgets/cancellation; native parallel snapshots/join; HTTP/HTTPS; native
SQLite and flow database registries; external typed Python and existing basic shell execution.
Ollama remains an optional external integration. See the individual contracts for limits.

Beta acceptance includes deterministic cross-module composition and recovery, strict native CI,
exact archive identity/integrity, target-OS extraction and real model handoff separately.
Documents/OCR/images/semantic memory remain available with experimental coverage. Advanced graph
policies, new data drivers and transports are separate tracks; the whole roadmap is not a stable prerequisite.

## During beta

Prioritize confirmed defects, documentation and user feedback in the agreed surface. Preserve
working behavior and regression coverage. Any incompatible change must document migration and
reassess the candidate. Publish a new beta version for candidate corrections; do not silently
replace an existing release archive or reuse its checksums.

## RC and stable acceptance

- Resolve known blockers in the agreed scope and record remaining issues/workarounds.
- Accept real Ollama/task chaining and provider error/recovery on the exact candidate.
- Revalidate fresh Windows/Linux packages on target systems, including clean-machine execution,
  optional external Python and beta.integration against extracted payloads.
- Establish and document the supported Linux distro/system-library baseline before a broad
  compatibility promise. macOS packaging, signing and additional architectures are separate work.
- Align runnable examples, dependencies, support/compatibility policy, notices and reporting channels.
- Prepare a version PR, exact-tag CI artifacts and new checksums for an RC/stable candidate.

Publish 0.4.0 only after those gates. Removing a prerelease suffix alone is not stability evidence.
The optional external DuckDB adapter and common db-> API require exact-commit platform acceptance.
DuckDB must remain outside the base build/package. PostgreSQL is added in unreleased source with independent service/client prerequisites; require
exact-commit native/TLS/platform acceptance. MongoDB's first document-adapter milestone is in
unreleased source; require real SCRAM/TLS, type and extracted-package acceptance before the next
beta. Replica-set transactions require their own exact-commit native acceptance;
bulk writes likewise require exact-commit native/partial-failure acceptance before publication;
change streams remain later work;
additional document/key-value engines need capability-specific contracts. Shell
arguments/environment/stdin, MCP, gRPC, scraping, additional provider platforms, context/RAG automation,
training and mesh stay visible in ROADMAP.md. Prefer native computation and compact context
transfer when implementing them, so local work reduces unnecessary model-token consumption.

Native text-provider protocols now have isolated HTTP/TLS acceptance; live account/model checks,
provider-specific capabilities and publication gates remain distinct. See MODEL_PROVIDERS.md.

## Future major-version changes

Follow [COMPATIBILITY.md](COMPATIBILITY.md) before a stable syntax/API break: a new major
version, migration evidence and an explicitly maintained previous stable line. No 1.x/2.x
release or long-term-support period is established by the current prerelease work.

## Next data-surface candidate

Require [four-engine acceptance](DATA_LAYER_ACCEPTANCE.md) alongside the existing per-engine,
protocol, transaction, partial-failure and native platform checks. Repeat the scenario with the
exact extracted candidate and separately installed adapters. This confirms one composed contract,
not distributed transactions, automatic RAG, all external deployment versions or the entire roadmap.
Freeze the supported surface and remaining limitations before choosing a beta/RC/stable version.
