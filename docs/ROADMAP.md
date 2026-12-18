# Axon Core and Web roadmap

Current source version: **0.4.0-beta.1**. The published beta and the additional capabilities
merged into main are different scopes. Implementation, validation and publication remain separate
states. [FEATURES.md](../FEATURES.md) records evidence; historical RFC phases do not establish
availability. [BETA_SCOPE.md](BETA_SCOPE.md) describes the published beta contract.

## Current implementation block

The shared data API has native SQLite and separate DuckDB, PostgreSQL and MongoDB adapters.
Four-engine acceptance, MongoDB replica-set transactions and bulk writes are implemented.
Native [database declarations](DATABASE_DECLARATIONS.md) add immutable configurations and per-flow
references while preserving dictionary/JSON APIs. This does not complete every future database capability.

Agent model attributes and native text protocols are now implemented in current source for OpenAI,
Anthropic and Gemini, with explicit Ollama HTTP(S) endpoints; see [MODEL_PROVIDERS.md](MODEL_PROVIDERS.md).
Protocol fixtures and TLS acceptance do not establish live account/model access. Streaming, tools,
multimodal inputs, remote embeddings and additional provider platforms remain separate scope.

Named [embedding clients](EMBEDDING_CLIENTS.md) now implement explicit Ollama batches and bounded
HTTP(S) lifecycle; valid legacy semantic calls remain separate. The [explicit RAG path](RAG.md) now adds UTF-8 ingestion/chunking, local SQLite collections, exact
cosine retrieval and cited evidence budgets with duplicate-vector reuse. Next: real-model/application evaluation and optional
advanced extractors/retrieval, preserving local data
preparation and the provider/service boundaries above. Further releases/publication remain paused
until explicitly requested; implementation does not create a version or tag.

## Agreed technical objectives

These objectives are not a numbered implementation schedule. Every delivery must preserve existing
contracts and include relevant Axon examples, regression tests, documentation and platform evidence.

| Objective | Current boundary and remaining work |
| --- | --- |
| Context, embeddings and RAG | Explicit dense RAG is implemented with UTF-8 ingestion/chunking, embedding clients, persistent SQLite, cosine retrieval and evidence budgets. Expand extractors, identity verification and retrieval/evaluation. Measure retrieval quality and token use; automatic RAG is not established by a memory interface. |
| Scraping | HTTP/REST is available. HTML extraction, normalization, bounded crawling, URL policy and useful content selection remain to implement and validate. |
| Protocols and integration | HTTP/REST and external data adapters are implemented. MCP, gRPC, sockets and WebSockets need contracts, lifecycle, authentication, cancellation and real transport tests. |
| Service/daemon mode | Proposal only: continuous listeners, events, periodic execution, backpressure, bounded queues, shutdown and recovery. Syntax is not frozen. A daemon is not just an infinite loop or cron wrapper. |
| Advanced orchestration | Native parallel workers exist. Extend explicit pools, concurrency limits, resource budgets, agent teams, multi-flow ownership and scheduling policies. |
| Consensus | Proposal: evidence-based agent deliberation, criteria, measurable evaluations, disagreement, stopping rules, decision records and traceability. Keep this distinct from distributed infrastructure consensus protocols. |
| Observability | Existing diagnostics are a base. Specify consistent configurable logs, metrics, tracing, resource/token accounting and a profiler before promising complete telemetry. |
| Algorithms and language | Continue validating control flow, functions, collections, modules and local data algorithms. Prioritize operations that prepare/filter evidence before model calls; retain compatibility and document costs and limits. |
| Retraining/fine-tuning | Define external training backends, datasets, job lifecycle, artifacts, evaluation and model promotion. Supplying context is not retraining; model training remains outside the core. |
| Ecosystem and distribution | Additional model providers/adapters, macOS deliverables, example applications and fair reproducible benchmarks. Native runtime implementation alone does not prove lower cost, latency or token usage. |

Detailed contracts and unresolved work follow. These sections preserve technical scope; their numbers
do not assign delivery dates or mark future features implemented.

## 1. Stabilize the execution contract

Implemented with focused regressions: functions/closures, relative imports, CLI diagnostics,
three agent invocation forms, task input/output references, repeated-invocation isolation,
basic task graphs and post-delays. Scheduler shutdown and strict-build portability fixes are included.
Keep these contracts covered as the language evolves. Cooperative flow/agent/task deadlines, host
cancellation and provider-error propagation are implemented; see [EXECUTION_CONTROL.md](EXECUTION_CONTROL.md)
for scope and external blocking-call limits. Language-level parallel blocks and pipeline groups now
use native workers with isolated environments and synchronized services; see [PARALLEL.md](PARALLEL.md).
Pending: complete graph policy semantics and consistent native-module arity/type errors.

## 2. Published beta and next release gates

Alpha.1, alpha.2 and beta.1 are published. The beta.1 scope includes integrated
HTTP/parallel/SQLite/Python/shell acceptance, including extracted-package execution and release
metadata checks. New candidates need their own required platform CI and manual acceptance before publication.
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

Ollama and native OpenAI Responses, Anthropic Messages and Gemini generateContent text adapters
are implemented in current source with explicit credentials, TLS, budgets and protocol acceptance;
see MODEL_PROVIDERS.md. Expand live vendor/model acceptance independently. Streaming, multimodal
inputs, tools and other provider platforms remain pending. Retry policies require explicit duplicate
request/cost semantics; this implementation does not retry automatically. Historical provider names
beyond the documented adapters do not establish working integrations.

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
