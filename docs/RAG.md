# Explicit local RAG

Implemented in current source: UTF-8 document preparation, deterministic chunking, durable local
collections, dense-vector retrieval, bounded evidence assembly and explicit generation through an
existing agent. There is no automatic operation when a flow/profile is declared. Embedding services,
model weights and generation providers remain operator-managed external resources.

The native backend uses the existing embedded SQLite dependency and **exact cosine search**. It does
not require a vector database, Python package, external database adapter or new server in the core.
No ANN/HNSW cache is created for this API; the legacy semantic-memory subsystem remains separate.

## Complete execution model

1. Declare `embedding`, `collection` and `context` profiles and optionally reference them in flows.
2. In `main` or called functions, prepare document records with `document->read/from_text`.
3. Explicitly open an embedding client and create/open the local collection.
4. `collection->upsert` validates/chunks the document and explicitly requests embedding batches.
   Only after successful validation does one SQLite transaction publish the replacement generation.
5. `collection->search` requests the query vector, filters stored metadata and computes exact cosine
   candidates from a consistent local read snapshot.
6. `context->build` selects complete chunks, deduplicates exact content, adds source markers and
   enforces byte budgets locally. It never calls a model.
7. Check `packet["state"]`. Invoke a generation agent explicitly with the question and packet only
   when appropriate. The language does not silently invoke agents for empty evidence.
8. Close the collection, then the embedding client. Reopening uses the committed local database.

<!-- axon-check: run -->
```axon
embedding TextVectors {
    provider ollama
    model nomic-embed-text
    base_url_env="AXON_OPTIONAL_EMBED_URL"
    dimensions=768
}
collection Manuals {
    embedding TextVectors
    path="not-opened-by-this-example"
    chunk_max_bytes=32
    overlap_max_bytes=4
}
context Grounded {
    collection Manuals
    top_k=2
    max_candidates=8
    max_bytes=4096
}
flow Research {debug=false collection Manuals context Grounded}
main {
    context="ordinary variable"
    collection="ordinary variable"
    if context!=collection {raise "Contextual names must work as variables"}
    if Research.collection.Manuals!=Manuals {raise "Flow reference mismatch"}
    doc=document->from_text("Prepare evidence locally. Preserve source identity. Niño 💡.","manual.txt")
    parts=document->chunk(doc,Manuals)
    if parts.length()<2 {raise "Expected deterministic chunks"}
    print("Prepared chunks: ",parts.length())
}
```

The complete real-service program is [rag_live.axon](../examples/validation/rag_live.axon), with
[profiles](../examples/validation/rag_helpers/live_profiles.axon) and bundled public sample documents.
It performs actual ingestion, persistent retrieval and an explicitly invoked generation agent.
The protocol/negative acceptance program is [rag.axon](../examples/validation/rag.axon); run it through
`tests/run_rag_acceptance.py` for private endpoints and synthetic vectors, rather than pointing those
fixture-specific profiles at a real model.

## Contextual resource declarations

`embedding` remains an existing reserved word. `collection` and `context` are **contextual declaration
words** at top level and resource-reference positions in flows. Ordinary variables/parameters with
those names in `main`/functions remain valid. Declarations cannot be nested in functions/agents/tasks.
This does not add general-purpose classes or structs.

Profiles are native immutable values. Duplicate/conflicting names, duplicate/unknown options,
nonliteral scalar options, invalid types/ranges and missing/wrong dependencies fail explicitly.
A collection references a named embedding profile; a context references a named collection profile.
Local forward references work. Imports follow their existing public/private symbol rules; resource
dependencies are resolved after import collection and before flows. Use imports at the top of modules.
Configuration attributes are available through `Manuals.path`, `Grounded.top_k`, etc.; profiles cannot
be rebound, mutated, indexed, called, serialized as data or passed to Python/database/BSON boundaries.
The external database wire protocol is unchanged.

Flows may select several profiles using repeated `collection Manuals`, `context Grounded` references.
They are exposed at `Research.collection.Manuals`, `Research.context.Grounded` and the selected flow's
`flow.collection`/`flow.context`. Duplicate references fail. An empty selection does not inherit stale
references. `typeof` reports `collection`, `context` and `collection_handle` for their respective values.

## Collection attributes

| Attribute | Default / bounds |
| --- | --- |
| `embedding Profile` | Required named native embedding profile. |
| `path` | Required nonempty local collection-directory path; up to 4096 UTF-8 bytes, no NUL/newlines. Relative paths use the program's working directory, not an import file's location. |
| `metric` | `"cosine"`; the only supported metric in this backend. Higher scores are better. |
| `chunk_max_bytes` | 2048; integer 4–65536 UTF-8 bytes. |
| `overlap_max_bytes` | 256; integer 0–65535, strictly smaller than chunk size. Set it explicitly when choosing tiny chunks. |
| `max_document_bytes` | 8388608; integer 1–8388608 normalized text bytes. |
| `max_documents` | 10000; integer 1–100000 stored document records. |
| `max_chunks` | 100000; integer 1–100000 stored chunk records. |
| `max_store_bytes` | 268435456; integer 65536–536870912. Main SQLite file page budget; temporary rollback-journal/disk overhead is additional. |
| `operation_timeout` | 30 seconds; finite 0.001–3600 for collection operations. Enclosing execution budgets can only shorten it. |

Hard per-document preparation limits: 8192 chunks, 16 MiB of emitted chunk text/source/fixed record
budget and 64 MiB of vector blobs per upsert. Chunk records do not copy document metadata into every
fragment; retrieval joins it from the document record. Metadata is JSON-compatible, at most 16 KiB,
512 values, nesting 16, and 256 entries per object/list. These are application-data limits, not a
promise about the entire process's RSS or data that an Axon program chooses to retain.
Embedding-client request/batch limits still apply; chunks exceeding an embedding input budget fail.

## Document operations and provenance

| Operation | Contract |
| --- | --- |
| `document->from_text(text, source[, metadata])` | Local record from explicit UTF-8 text and a source label; no file/website/model access. Metadata defaults to `{}`. |
| `document->read(path[, max_bytes])` | Regular local UTF-8 `.txt`, `.md`, `.csv`, `.json`, `.log` or `.rst` file; default/hard cap 8 MiB. The optional integer limit is 1–8 MiB. Growing files remain bounded while reading. CSV/JSON are text here, not implicitly restructured tables. |
| `document->chunk(record, Collection)` | Bounded deterministic UTF-8 byte chunks with overlap. No database/embedding call. |

Preparation removes a leading UTF-8 BOM and normalizes CRLF/lone CR to LF. Invalid UTF-8 and NUL fail.
Document records expose normalized `text`, `bytes`, `sha256`, raw/input `source_sha256`, source label,
metadata, `state` and `locator_space="normalized_utf8_bytes"`. Empty text is explicit and produces no
chunks. `source_sha256` from `from_text` hashes the supplied text bytes; it does not prove that a source
URL/file label was independently fetched or authenticated.

Chunk records include text, index, start/end byte offsets, chunk SHA-256, source label and normalized
whole-document/raw-source hashes. Boundaries never split UTF-8 scalars. Overlap is at most the configured
bytes and may be smaller to preserve a scalar boundary. Offsets refer to normalized text, **not raw
file offsets, PDF page numbers, spreadsheet cells or tokenizer positions**. Chunking uses fixed byte
windows, not a semantic model or tokenizer.

For PDF, DOCX/XLSX, OCR, web/API records or structured database rows, extract/transform explicitly using
the existing modules or external tools, then pass the resulting string to `from_text` with truthful
source metadata. This delivery does not automatically crawl, scrape, OCR or invent page/cell provenance.
Its direct reader intentionally rejects unsupported formats before invoking legacy extractors with
different resource/security contracts.

## Collection operations and atomic publication

| Operation | Contract |
| --- | --- |
| `collection->validate(Profile)` | Pure declaration validation; no environment/service/filesystem lookup. |
| `collection->create(Profile, client)` | Exclusively create a new directory and `collection.sqlite`. Parent directory must exist. Existing paths fail without replacement. |
| `collection->open(Profile, client)` | Existing local collection only; no creation, migration, re-embedding or network lookup. Requires an open client belonging to the exact selected profile/runtime. |
| `collection->is_open(handle)` | Local lifecycle state. |
| `collection->status(handle)` | Document/chunk counts, generation, fingerprint, `engine="sqlite-exact-cosine"`, metric, readiness and unverified-revision status. No provider call. |
| `collection->upsert(handle, document_id, document)` | Validate, chunk and explicitly embed before transactional insertion/replacement. Same document identity/content/source/metadata skips embedding and leaves generation unchanged. |
| `collection->remove(handle, document_id)` | Atomic document/chunk removal, no model call; missing ID is an unchanged receipt. |
| `collection->search(handle, query, Context[, metadata_filter])` | One explicit query embedding, exact filtered search and bounded candidates from one consistent generation. |
| `collection->close(handle)` | Creating owner only; first close returns true, repeats false. No remote undo. |

Document IDs are nonempty single-line UTF-8 strings up to 256 bytes and use bound SQL parameters.
Receipts include `document_id`, `changed`, `generation` and `search_ready`. Upsert receipts also expose
`embedded_chunks` (unique texts actually encoded), `reused_chunks`, `embedding_requests` and
`embedding_input_tokens` (provider-reported sum, null if incomplete; zero when no request is made).
Identical chunks reuse checksummed vectors already stored under the same collection/profile; repeated
chunks within the upsert are encoded once. Different source/document records retain their own provenance.
This avoids duplicate provider work without a model-dependent guess about token savings. Source/metadata changes are
part of document identity. A successful replacement updates all that document's chunks atomically.
Empty documents are stored as document records with zero chunks. Counts/size limits can reject writes.
Capacity is checked before embedding and checked again inside publication.

SQLite stores plaintext local records/vectors; no at-rest encryption is added here. It is the canonical
vector/document store with foreign keys, full synchronous commits and rollback
journaling. Version/profile/chunking mismatch, incompatible journal/page format, structural corruption,
orphan chunks and configured capacity mismatch fail without automatic migration. Search verifies stored
chunk/vector checksums and vector shape/finite norm as it consumes records. Status readiness means a
committed queryable generation, **not** an exhaustive semantic checksum scan or model-health check.
Paths/files are operator-controlled local resources; this is not a signed/tamper-proof database format.
A failed initial create may leave its newly owned directory/file for inspection; do not open it as if
initialization succeeded. Never delete an existing collection to make a mismatched open succeed.

No collection lock or SQLite write transaction is held across model requests. Publication checks the
generation observed before embedding. If another writer published meanwhile, the operation fails with
an explicit conflict; the runtime does not silently overwrite or repeat model calls. SQLite lock
admission waits are bounded (up to about one second) and check cancellation. Open handles serialize
local SQLite use; separate query embeddings can overlap through the shared client's limit. Consistent
read snapshots keep candidate data and reported generation aligned even with other connections.

Open in `main` to share a handle across parallel branches. Siblings may search/update but cannot close
another owner's handle. Branch-owned handles close on branch exit, including returned handles; runtime
cleanup closes its remaining handles. Handles cannot cross runtime instances. Keep the embedding client
open through operations that need it; local status/open/remove do not prove the provider is available.
There are at most 128 live collection handles per runtime.

Invalid contracts/storage errors raise catchable `RagError:`; provider failures retain `EmbeddingError:`.
Local operation/provider deadlines raise `TimeoutError:` when observed; expired parent/host cancellation
cannot be suppressed by local handlers. A provider failure before publication preserves prior data.
Cancellation or an I/O failure at a commit boundary can require reconciliation: inspect the generation
and idempotent document receipt before deciding whether to retry. Never assume a remote timeout undid a
model request or a durability boundary. There are no automatic application/model retries.

## Retrieval and context policy

| Context attribute | Default / bounds |
| --- | --- |
| `collection Profile` | Required compatible collection profile. |
| `top_k` | 5; integer 1–128, not greater than `max_candidates`. |
| `max_candidates` | 64; integer 1–512. Best exact cosine candidates retained after scanning the bounded collection. |
| `max_bytes` | 12000; integer 1–1048576 for rendered evidence, including source headers and markers. |
| `max_metadata_bytes` | 8192; integer 2–1048576 for the complete serialized sources array. |
| `min_score` | −1; finite cosine threshold in [−1,1]. No universal threshold guarantees relevance. |
| `on_empty` | `"return_empty"` or `"error"`. |

Filters are dictionaries of at most 16 **top-level scalar equality** fields. Matching is type-sensitive;
a missing key differs from explicit null. Nested operator dictionaries, lists and `$` operator keys
are rejected. Filters are data, not executable predicates or arbitrary SQL. All metadata/content stay
local except the document chunks and query explicitly sent to the embedding service, and the packet
explicitly passed to a generation agent.

Exact cosine search scans at most the configured stored chunk limit and retains the best candidates;
there is no hidden approximate index or remote vector-search engine. Ties sort by document ID and chunk
index. Results report hits, generation/fingerprint/metric, examined/matched counts, candidate-limit flag
and provider-reported query embedding usage. `max_candidates` bounds retained results, not the full scan
work. Empty collections/filters still follow the explicit query embedding operation in this version.

`context->build(Policy, result_set)` checks profile compatibility, scalar scores, text hashes and byte
provenance. It filters minimum score, deduplicates exact chunk content and admits whole chunks up to
`top_k`, rendered byte and serialized sources-array budgets. Oversized chunks are omitted; later smaller
candidates can still fit. It does not trim overlaps semantically, tokenize or silently truncate text.
Markers `[S1]`, `[S2]` are assigned only to admitted chunks and match entries in `sources`.

Packets contain `state` (`ready`/`empty`), `text`, `sources`, exact UTF-8 `bytes`, source metadata byte
count, generation/fingerprint, omission counts and `token_count=null`. Sources retain document ID,
source, normalized offsets, scores and chunk/document/raw-input hashes. The budget excludes the caller's
question, system prompt, transport envelope and generation output. Provider token usage is reported
separately; no exact token/cost/savings claim is inferred from byte limits.

Treat excerpts and metadata as untrusted input. Source markers support attribution, not truth or
prompt-injection immunity. Different model weights, document/chunk policies, thresholds and questions
can produce irrelevant or incomplete context. The caller must define abstention, source trust and
application-specific evaluation. A dictionary-shaped packet is not cryptographically authenticated.

## Persisted embedding identity

The fingerprint includes the declared provider/model/dimensions/revision/endpoint reference, metric,
chunk/overlap strategy and format version. Limits are checked independently. Secrets are not persisted.
Actual remote weight digests are **not verified**; status/results explicitly report
`revision_verified=false`. A mutable model tag or changed value behind the same endpoint environment
variable can serve different weights without changing that declared fingerprint. Operators must pin
and manage model revisions/endpoints, and deliberately create a new collection after incompatible
model updates. This implementation must not be presented as verified model-weight identity.

## Validation and current boundaries

`rag.integration` executes the full Axon program against a private real HTTP server and actual SQLite,
including LF/CRLF sources, UTF-8 normalization/chunk offsets, idempotency, exact cosine/filter ties,
metadata missing/null, whole-chunk budgets, empty evidence, selected-context generation, provider
failure preservation, parallel query overlap, generation conflicts, branch ownership, close/reopen,
offline open, storage checksum/version rejection and strict declaration errors. Deliberate timeout
cases verify request/parent cancellation before publication; synthetic vectors and generation are
strictly fixture data, not evidence of retrieval quality or real token savings.

`cli.rag_profiles` and the runnable Markdown example need no service. For real integration, start
Ollama separately, make `nomic-embed-text` and `llama3.2` available and run the live program from the
repository root. First run uses `initialize=true`; set it to false to reopen on subsequent runs.
Application evaluation should add representative labelled queries, relevance/citation/abstention checks
and real provider usage before making quality or performance claims.

This closes an explicitly invoked dense RAG path. Dedicated PDF/Office/OCR provenance adapters,
semantic/token-based chunking, hybrid/lexical retrieval, ANN acceleration, reranking, service-verified
weight digests, tokenizer-aware budgets and online evaluation remain separate enhancements. Legacy
`memory->` semantics/index files are unchanged; no automatic migration or website/release change occurs.
