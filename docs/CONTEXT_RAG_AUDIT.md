# Context, embeddings and RAG: implementation audit

Historical audit: findings below describe the pinned baseline, not the latest named-client API.
[EMBEDDING_CLIENTS.md](EMBEDDING_CLIENTS.md) records the subsequent implementation and its preserved
legacy boundary. In the updated proposal, the user-facing resource word is `collection`.

Audit baseline: `7702582939f33241b0a69142c37ad0d0c31aec3d` (main, database declarations PR #39).
The provider-attribute delivery is open as PR #40 at the time of this audit; do not overwrite it
or treat it as merged evidence. The user separately reported successful real OpenAI generation
and previously successful Ollama generation. Anthropic/Gemini have protocol/TLS evidence from
that delivery, not a reported real-account generation run. Text-generation support does not
establish embedding support.

This delivery changes no parser, runtime, transport, index or persistence implementation.
The [contract proposal](proposals/CONTEXT_RAG.md) is a proposal, not an executable API reference.

## Inventory and reuse decisions

| Surface | Actual current behavior | Reuse and required work |
| --- | --- | --- |
| Local data preparation | Functions, lists/dictionaries, files, JSON/CSV, hashing, native SQL/data adapters and parallel branches exist. | Reuse for document selection, stable IDs, provenance and compact evidence. These primitives do not by themselves implement RAG. |
| Text extraction | `file->read` dispatches TXT/raw text, JSON/CSV, PDF, DOCX and XLSX. PDF `file->read` returns flattened text; `pdf->parse` exposes page records when extracted. | Wrap current readers in structured document records. Preserve genuine locators; never invent page/cell precision. Bound resource use and handle missing/scanned/encrypted/no-text cases explicitly. |
| Runtime/session engines | `RuntimeMemory` stores typed values with locks; `SessionMemory` has bounded histories, but persistence/rehydration are stubs. | Reuse useful mechanics, not the claim of complete durable multi-flow sessions. |
| Public key-value memory | `memory->store` converts values to strings. Four named maps support TTL and explicit persistent-file operations. Empty stored strings read as null; `has` distinguishes presence. | Preserve existing behavior during this stage; do not use it as a typed document/vector store. Explicit JSON round-trip is possible. |
| Scope ownership | Public memory maps live in Interpreter::SharedState and are shared by parallel branches. No actor-entry/flow-exit clearing was found for those maps. | Scope names alone do not establish per-actor/per-flow isolation. Define ownership explicitly before extending memory lifecycle. |
| Embedding declarations | Parsed top-level `embedding Name {key=value}` selects one shared SemanticMemory. Last definition replaces the previous instance. Named declarations are not independent runtime clients. | Preserve existing syntax as a compatibility surface, but implement a distinct named-profile registry for the proposed API. |
| Embedding provider | SemanticMemory::embed always posts an Ollama-shaped request to `/api/embed`. Provider/api_key configuration does not dispatch to another provider or add authentication. | Reuse the idea of an embedding profile. Replace the transport/decoder behind a separately validated provider capability. Completion adapters do not automatically provide embeddings. |
| Vector index | Vendored HNSW, L2 distance, incremental integer labels, automatic capacity growth and a string-metadata document map. | Reuse the reviewed dependency; place validated embeddings, explicit metric and a durable document registry around it. Do not directly promote the existing class to a multi-corpus engine. |
| Search | One query embedding, approximate nearest neighbors and a transformed distance value. No metadata filters, stable document IDs or context assembly policy. | Define metric-aware results, bounded candidate work, stable provenance and empty/error distinction. |
| Semantic persistence | SEMX v1 wraps document/vector entries and a native HNSW binary block via a predictable temporary filename. | Preserve old files as legacy input; introduce bounded, versioned, validated and recoverable canonical storage. Native HNSW bytes are not a cross-platform portability contract. |
| HTTP / data services | Bounded HTTP/HTTPS transport and embedded SQLite already exist. External DB adapters remain separate processes/services. | Reuse HTTP for embeddings and SQLite for an optional local canonical corpus store. Introduce no new mandatory engine/service into the core. |
| Current tests | Typed runtime-memory unit tests, a public shared-memory parallel test and checked key-value examples exist. The semantic example is syntax-only. | Add independent embedding/vector/index/persistence and retrieval-quality acceptance in later implementations. Current passing core tests are not exhaustive semantic/RAG coverage. |

## Findings that gate the new corpus API

### A1 — Dimension changes discard the current semantic collection

[SemanticMemory::index](../runtime/src/semantic_memory.cpp) updates `_dim`, clears `_entries` and
resets HNSW when a returned vector has a different length. This is not a compatible model migration.
A new corpus must reject a dimension/profile mismatch without replacing existing records.
Migration or re-embedding must be an explicit operation with its own staged generation.

### A2 — The published score name is not the implemented metric

The header calls SearchResult::score cosine similarity, but the implementation uses an L2Space
and returns `1 / (1 + squared_L2_distance)`. For orthogonal unit vectors `[1,0]` and `[0,1]`, that
value is about 1/3; cosine similarity is 0. No general cosine normalization is present.
Do not reinterpret old score thresholds as cosine thresholds. The proposal records metric,
normalization and score semantics explicitly, with signed cosine scores where applicable.

### A3 — Transport and parsing can disguise failures

The semantic helper uses a separate blocking IPv4 TCP implementation. It strips headers without
checking HTTP status, has no ExecutionControl/deadline/cancellation parameter or response-body bound,
sends once without a complete-send loop and has no HTTPS implementation. A `provider` label is not
used to select a backend. The float parser skips failed conversions and accepts numeric prefixes;
it does not comprehensively reject wrong shape, non-finite values or malformed JSON.

A controlled HTTP 503 with a vector body is currently accepted. A malformed component can be skipped,
changing the vector length and potentially triggering A1. A failed query embedding returns an empty
search list, which is indistinguishable from successful retrieval with no evidence.

Use the existing bounded HTTP module, strict JSON/shape validation and catchable embedding failures
in the next implementation. No keys or request/response error bodies should leak into diagnostics.

### A4 — Persistence is not an atomic, portable or untrusted-file contract

Persistence opens the destination with truncation before completing the write and uses
`path + ".hnsw_tmp"`. Loading trusts counts/dimensions enough to allocate, mutates active state before
full validation and may fall back to rebuilding HNSW after native-block failure. Stream checks,
overall allocation bounds, version/profile compatibility, duplicate-label checks and all-or-nothing
replacement are not established. Integer/float serialization and native HNSW layout are not a
specified cross-architecture interchange format.

Do not load arbitrary untrusted index files or treat an existing index as a safe atomic snapshot.
No malformed/oversized-file or crash-injection test was executed for this audit. These observations
come from source review, not a claim that every corruption scenario was reproduced.

### A5 — Concurrency exists, but embedding I/O holds a coarse native lock

The language's public memory operations run under `SharedState::native_mutex`, including blocking
embedding requests. This serializes the current semantic operations and can delay other native
operations sharing that lock. It is not evidence of independently concurrent embedding clients.
The new design must move provider I/O outside index locks, use bounded per-client concurrency and
publish consistent corpus generations. Do not remove locks without a replacement ownership model.

### A6 — Memory values and named scopes are not a complete context system

`MemoryStore` stores strings, not typed objects. TTL is checked by get/has, while keys/size can still
include expired records. Its loader may return success after a truncated entry sequence and merges
entries; it is not an all-or-nothing structured context snapshot. The parallel facade shares maps
rather than deriving per-actor/flow/session namespaces. None of this establishes durable multi-turn
conversations, semantic cache identity, document provenance or model-specific token budgeting.
Keep these semantics documented and avoid expanding their promises during RAG work.

### A7 — Extraction and retrieval evidence must remain distinct

`file->read` reads the complete source into memory. PDF/DOCX flattened strings do not preserve all
source structure. PDF readers can return diagnostic placeholder strings for missing extractable text;
those strings must not become evidence. The proposed document layer must distinguish data text from
extraction diagnostics and expose page/sheet/row/paragraph locators only when genuinely available.
Reader integration needs its own bounded fixtures; a JSON/CSV integrity pass does not certify every
PDF/Office/OCR format or semantic retrieval scenario.

## Evidence obtained for this audit

The manual baseline-only [audit tool](../tests/audit/probe_legacy_semantic.py) starts a
loopback service with small controlled vectors and runs the actual CLI. It characterizes, rather
than endorses, the following current behavior:

- Last embedding declaration wins; an unsupported provider label still sends an Ollama-shaped request.
- Two controlled vectors can be indexed and retrieved; the orthogonal score is about 1/3.
- A different vector dimension replaces the existing collection.
- A small valid same-platform semantic file round-trip works.
- HTTP 503 is ignored when a vector body can be parsed; malformed components can be skipped.
- A failed embedding query becomes an empty result list.

The tool makes no call to a real embedding model, demonstrates no semantic quality and deliberately
avoids k=0, hostile/corrupt files, unbounded allocations and concurrent malformed operations. It is
not registered as a desirable-behavior CI regression: later fixes should change these observations.

The executable [context_preparation.axon](../examples/validation/context_preparation.axon) uses only
current language features. It verifies local filtering, explicit source IDs, same-ID/same-text deduplication (retaining the first locator),
, whole-record UTF-8 byte limits, empty evidence, explicit JSON/string-memory persistence,
independent parallel preparation and cleanup. It is a manual data-preparation example, not a new
native chunker, embedding client, vector retriever or RAG API. Its budget covers rendered evidence
text and citation markers, not the full provider request, model context window or exact tokens.
Run [run_context_preparation.py](../tests/run_context_preparation.py) for isolated LF/CRLF acceptance.

## Recommended next implementation block

Implement a named, validated Ollama embedding client using shared HTTP and explicit handles first.
Require bounded batches, strict finite vectors, stable dimensions/profile identity and catchable
errors/cancellation before connecting it to corpus mutation. Add service-free protocol/TLS fixtures
and a separate live-Ollama `.axon` acceptance. Then implement structured ingestion/chunking, a durable
corpus registry and metric-aware retrieval, followed by evidence-budget/context assembly.

Do not silently change legacy `memory->...` semantics or rewrite old index files as a side effect.
No source release, beta/stable tag, website change or existing API migration occurs in this audit.
