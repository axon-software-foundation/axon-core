# Axon Core and Web roadmap

Current development version: **0.4.0-beta.1** (release preparation). Published alpha.2 baseline:
public main b4a32bb40b189e422a1aa2a7e02f98187e80bc7e. Implementation, validation and publication
are separate states. The [capability inventory](../FEATURES.md) records evidence; historical RFC
phases do not establish status. The fixed beta scope is in [BETA_SCOPE.md](BETA_SCOPE.md).

## 1. Stabilize the execution contract

Implemented with focused regressions: functions/closures, relative imports, CLI diagnostics,
three agent invocation forms, task input/output references, repeated-invocation isolation,
basic task graphs and post-delays. Scheduler shutdown and strict-build portability fixes are included.
Keep these contracts covered as the language evolves. Cooperative flow/agent/task deadlines, host
cancellation and provider-error propagation are implemented; see [EXECUTION_CONTROL.md](EXECUTION_CONTROL.md)
for scope and external blocking-call limits. Language-level parallel blocks and pipeline groups now
use native workers with isolated environments and synchronized services; see [PARALLEL.md](PARALLEL.md).
Pending: complete graph policy semantics and consistent native-module arity/type errors.

## 2. Publish beta.1

Alpha.2 is published. Beta.1 freezes its documented supported surface and adds integrated
HTTP/parallel/SQLite/Python/shell acceptance, including extracted-package execution and release
metadata checks. Required platform CI and manual candidate gates must pass before publication.
See RELEASING.md, GITHUB_LAUNCH.md, BETA_SCOPE.md and RELEASE_NOTES.md. Further beta versions
prioritize defects and feedback; STABLE_RELEASE.md defines RC/stable acceptance.

## 3. Platforms, packaging and beta

Linux native archives and Docker execution passed configured CI; establish a minimum system-library/ABI
baseline and distribution/architecture test matrix before promising portability.
Experimental native macOS CI passed, but the job remains non-blocking and packaging is not implemented.
Choose and test architectures before claiming Intel/Apple Silicon/universal support.
Add signing/notarization where applicable and document compatibility. Beta requires the committed scope
and declared platforms to be complete; RC/stable require resolved blockers and a compatibility policy.

## 4. Communications and integrations

- HTTP/REST: GET/POST/JSON with verified HTTPS, status/headers/body, errors, deadlines, bounded
  same-origin redirects and limits shipped in alpha.2, with real local HTTP/TLS
  fixtures. Beta.1 requires its own exact-candidate acceptance. See [HTTP_STATUS.md](HTTP_STATUS.md).
- gRPC, WebSockets and sockets: reconcile parser/interface plans with working transports and tests.
- MCP: define client/server role, protocol version, capabilities, transport, authorization,
  connection lifecycle, cancellation and errors. MCP is not an alias for REST or gRPC.

The public HTTP module remains independent of the specialized Ollama HTTP clients. gRPC, WebSockets
and MCP remain future implementation blocks. HTML parsing/scraping follows HTTP and is not implemented here.

## 5. Language and multi-flow

Strict arity is implemented for user-defined functions, with catchable errors and regression coverage.
Specify remaining return semantics, function representation and diagnostics. Design variadics, named arguments,
unpacking, selective imports and optional annotations before adding syntax.
Complete agent ownership by flow, context isolation and explicit flow invocation/chaining.
Clarify module collisions and exports. Migrate remaining legacy examples; verify each against current code
and declare external prerequisites instead of retaining unsupported snippets as reference.

## 6. Providers and multimodality

Expand real Ollama integration tests separately from the service-free suite. Define additional providers
(OpenAI/GPT, Anthropic/Claude and Google Gemini; other providers follow separately), authentication/TLS, limits, retries, streaming and
image inputs. Provider names in old examples are not implemented adapters.

## 7. Data, documents and interoperability

Expand memory/TTL/persistence, embeddings/HNSW, PDF, DOCX/XLSX, images and OCR integration fixtures.
Document native PDF architecture rather than claiming MuPDF. Unique OCR temporary paths are implemented; expand concurrent OCR acceptance. External Python typed exchange, explicit inputs, result/error reporting and cancellable subprocesses
shipped in alpha.2; beta.1 exact-candidate platform acceptance remains required. See PYTHON_INTEROP.md.
Native SQLite connections have Linux/Windows native/package acceptance. Contextual flow.database alias
registries and pure sql->validate shipped in alpha.2 and retain focused acceptance.
The shared db-> API and optional external DuckDB adapter are implemented in unreleased source.
DuckDB stays outside the core build and package; exact-commit platform acceptance remains required.
PostgreSQL service connections are implemented in unreleased source and need platform acceptance.
MongoDB CRUD, read-only aggregation, ordered indexes and native/canonical BSON exchange are
implemented in unreleased source through a separate client adapter; see [MONGODB.md](MONGODB.md).
Retain explicit configuration in flows, main and functions and the operator-managed service
boundary. The [non-relational proposal](proposals/NONRELATIONAL_DATA.md) still governs later
milestones: replica-set transactions are implemented in adapter >=0.2.0 under
[MONGODB_TRANSACTIONS.md](MONGODB_TRANSACTIONS.md); collection-level bulk writes are implemented in adapter >=0.3.0 under
[MONGODB_BULK.md](MONGODB_BULK.md); change streams remain pending. Native
platform/extracted-package acceptance must pass before a new beta; the current SQL API is preserved.
Redis/DynamoDB and Arrow remain proposed adapters/capabilities. Each backend must report its real
capabilities; a common facade does not imply interchangeable SQL/NoSQL semantics. See INTEROP.md for the current connection and transaction contract.
Specify remaining regex/error semantics and unsupported hashes without changing existing contracts silently.

## 8. RAG and learning

Design native ingestion, retrieval, context construction and evaluation. Specify `finetune`, datasets,
LoRA backend, checkpoints and export before implementation. Cognitive/Federated Imprinting need verifiable
specifications; historical learning declarations do not prove training or automatic RAG.

## 9. Distributed mesh

Discovery, topology, inter-machine transport, encryption, gossip and consensus remain future work.
Ultrasonic transport is a separate research track, not an available alpha transport.

## 10. Observability and ecosystem

Consistent metrics/traces, OpenTelemetry and cost estimates; editor grammar/VS Code/diagnostics;
Cython binding validation; registry and package/init/new/publish design. C++ interfaces alone do not
establish working tooling or runtime integration.

## 11. Axon Web

Align advertised capabilities and versions with the current reference and actual release assets.
Connect downloads/checksums, repository and community links. Review source/assets licensing.
The hosted playground is not operational: isolate execution and add limits before enabling public code.
Web code requires its own review; this Core change does not update hosting or deploy the website.

New feature proposals may refine these blocks. Mentioning a feature does not mark it implemented
or commit it to the next alpha.

Compatibility across future stable major versions follows [COMPATIBILITY.md](COMPATIBILITY.md):
plan migration and maintenance of the previous stable line before introducing breaking syntax.
This does not change the current prerelease version or create a supported 1.x/2.x branch.
