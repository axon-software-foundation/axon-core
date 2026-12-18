# Named embedding clients

This API is implemented in current source. It creates vectors through an operator-managed Ollama
HTTP(S) service. It does not create an index, ingest documents, retrieve evidence or invoke a generation
agent. The separate explicit `collection`/`context` RAG API is documented in [RAG.md](RAG.md).
No release/version change is implied.

## Declarations and explicit execution

`embedding` is an existing reserved word. A top-level named declaration is immutable configuration;
it does not resolve environment variables, open files, contact a service, install Ollama or download
model weights. `embedding->validate` and `embedding->open` are also local and make no availability claim.
Only `embedding->encode` sends input text to the configured service. Invoke it explicitly from `main`
or a function called during execution. A flow reference selects a profile; it does not run it.

This complete example runs without Ollama or credentials:

<!-- axon-check: run -->
```axon
embedding LocalText {
    provider ollama
    model nomic-embed-text
    base_url = "http://localhost:11434"
    dimensions = 768
    max_in_flight = 2
}
flow Research {debug=false embedding LocalText}
main {
    if typeof(LocalText)!="embedding" {raise "Expected a native profile"}
    if Research.embedding.LocalText!=LocalText {raise "Expected profile identity"}
    client=embedding->open(Research.embedding.LocalText)
    if embedding->is_open(client)!=true {raise "Expected a local handle"}
    print(embedding->info(client))
    embedding->close(client)
}
```

Profiles can be imported and shared across flows. Local forward references are accepted. `_Private`
profile names remain private to their import module; an exported function may deliberately return one.
Duplicate/conflicting declaration names, duplicate options, unknown options and invalid schemas fail.
Profile attributes are scalar literals; expressions and inline credentials are rejected. Bare
`provider ollama` / `model nomic-embed-text` and quoted `provider="ollama"` / `model="..."` work.
Use a quoted model value after `=` when a model identifier needs characters outside bare-name syntax.

Each flow exposes only its selected profiles through `FlowName.embedding.Name`; the selected flow
also exposes `flow.embedding.Name`. Repeating a reference is an error. Named profile bindings cannot
be reassigned or shadowed; native values support identity equality but no mutation, indexing, calls,
arithmetic or container methods. `typeof(profile)` is `embedding`.

## Attributes

| Attribute | Default | Accepted meaning / bounds |
| --- | --- | --- |
| `provider` | `ollama` | Only implemented embedding provider in this delivery; generation providers are separate. |
| `model` | `nomic-embed-text` | Nonempty single-line identifier, at most 512 bytes. Model must already be available on the service. |
| `base_url` | `http://localhost:11434` | HTTP(S) base, optionally with a path prefix; `/api/embed` is appended. No userinfo, query or fragment. |
| `base_url_env` | absent | Environment variable name resolved at encode time; mutually exclusive with `base_url`. Missing/empty values fail without fallback. |
| `api_key_env` | absent | Optional Bearer credential environment reference; never an inline key. Authenticated requests require HTTPS except exact loopback addresses accepted by the model transport. |
| `ca_file` | absent | Explicit PEM trust file for shared HTTP transport; checked by transport when encoding. Normal TLS/hostname/revocation verification remains enabled. |
| `revision` | absent | Operator assertion, **not** a verified model-weight digest. |
| `dimensions` | 768 | Expected returned dimension, integer 1–16384; not a request to resize a model. |
| `request_timeout` | 30 seconds | 0.001–3600, includes admission waiting and transport; parent deadline can only shorten it. |
| `connect_timeout` | 5 seconds | 0.001–3600; bounded by the request/parent budget. |
| `max_batch_items` | 16 | Integer 1–256. |
| `max_input_bytes` | 262144 | Integer 1–4194304; total UTF-8 input string bytes per request. |
| `max_response_bytes` | 8388608 | Integer 1–67108864; transport response-body budget. |
| `max_in_flight` | 2 | Integer 1–64, shared by callers of the same handle. |

The aliases `endpoint` → `base_url` and `dim` → `dimensions` are retained. Supplying an alias and its
canonical spelling together is an error. Environment names use the established model-provider name
validation. Empty text options, nonfinite/fractional integer budgets and wrong types fail early.
`embedding->info` exposes safe lifecycle/identity/budget fields; it never resolves or returns a secret.

Additional hard per-call limits: 262144 vector components across the batch, an 8 MiB serialized request
budget and a decoded JSON-value budget derived from the requested batch shape plus 64 envelope values.
The transport also applies its existing header/deadline limits. Oversized envelope extensions fail
rather than allocating an unbounded tree. These limits are independent of the service's own limits.

## Operations and ownership

| Operation | Result / behavior |
| --- | --- |
| `embedding->validate(Profile)` | `true` after pure schema validation. Accepts a native profile, not a dictionary. |
| `embedding->open(Profile)` | Independent opaque handle, `typeof == "embedding_client"`; no service call. At most 1024 live open handles per runtime. |
| `embedding->info(client)` | Dictionary with `profile`, `provider`, `model`, `dimensions`, `max_in_flight`, `is_open`. |
| `embedding->is_open(client)` | Local lifecycle state; does not mean the service/model is available. Closed handles remain native values; test this operation rather than truthiness. |
| `embedding->encode(client, texts)` | Nonempty list of nonempty strings to ordered vector batch/identity/usage. A single string must be wrapped in a list. |
| `embedding->close(client)` | Creating execution owner only; `true` on first close, `false` on repeat. Cancels outstanding requests cooperatively; no retry or remote undo. |

Open a client in `main` before sharing it with independent `parallel` branches. Branches may encode and
inspect it; they cannot close another owner's handle. All calls share that handle's admission limit.
A client opened in a branch is closed when the branch interpreter exits, including a handle returned
as a branch result. Runtime shutdown closes remaining owned clients. Function calls within the same
interpreter retain the same owner. Distinct clients have distinct limits; no global model lock
serializes `embedding->encode`. Handles cannot cross runtime instances.

Inputs/configuration errors, missing environment references, closed resources, transport/TLS errors,
non-2xx responses and malformed provider output raise catchable `EmbeddingError:` messages. A local
request timeout raises `TimeoutError:`; an expired parent budget/host cancellation still unwinds the
parent scope. Failed calls do not close a healthy client. There are **no automatic retries or redirects**.
Error text excludes provider bodies and resolved endpoint/credential values. Configure secrets through
the user's environment; source strings themselves are still programmer-controlled data.

## Result and strict validation

`encode` returns ordinary data with these fields:

| Field | Meaning |
| --- | --- |
| `vectors` | Ordered list of vectors; one per input. Components are checked finite float32 values represented as Axon numbers. |
| `count`, `dimensions`, `profile` | Actual batch count, validated expected dimension, declaration name. |
| `identity` | `provider`, requested `model`, `dimensions`, optional `revision` or null, `revision_verified=false`, `normalization="none_applied"`. |
| `usage.input_tokens` | Exact provider-reported nonnegative integer ≤ 2^53−1, or null when not reported. Not an estimate or monetary-cost claim. |

The endpoint is Ollama `POST /api/embed`, with an input array and `truncate=false`; silent context
truncation is disabled. Returned model must match the requested model (an omitted `:latest` suffix is
accepted). Count/dimensions must match exactly. Malformed/duplicate-key JSON, error envelopes, invalid
usage, boolean/string/nonfinite/out-of-float32 components, conversion to zero from a nonzero value,
and zero-norm vectors fail. Components are never skipped or padded. No normalization is applied.
Model-name matching and the optional revision string do not verify service honesty or weight identity.
Persistent collections bind the declared profile/strategy fingerprint; actual model-weight verification
remains unavailable. See [RAG.md](RAG.md) for the identity and mutation boundary.

Profiles/handles cannot be serialized to JSON, passed to Python, encoded on the database wire or stored
as BSON documents. Return vectors/identity dictionaries are ordinary interoperable data; pass those
explicitly to JSON, SQL/Python processing or future retrieval operations.

## Tests and real service use

`embedding.clients` runs `tests/run_embedding_clients.py` with a real private HTTP server and synthetic
vectors: LF/CRLF, Unicode batches, independent profiles, paired concurrency, strict response failures,
readonly/native boundaries, schema errors, no-I/O open/validate, parent deadlines, recovery and valid
legacy HNSW persistence. These are protocol tests, not evidence of semantic retrieval quality.
`embedding.transport` uses real TLS with an ephemeral CA/CRL: verified trust/auth, untrusted CA,
hostname mismatch, cancellation, runtime identity, ownership and admission deadlines. No trust-store
changes or public model account is needed.

The service-free example is `examples/validation/embedding_profiles.axon`. For actual embeddings,
install/start Ollama separately, make `nomic-embed-text` available, then run:

```bash
ollama pull nomic-embed-text
./build-embedding/axon.exe run examples/validation/embedding_clients_live.axon
```

The live example sends fixed public sample texts, checks shape/usage metadata and independent parallel
calls, and closes its handle on success/error. It does not establish retrieval accuracy, model revision
or token savings. Change the configured dimensions to match a different model rather than padding it.

## Legacy semantic compatibility

Valid old profiles using only `provider`, `model`, `endpoint`, `dim` retain their last-definition
selection of the shared legacy `memory->embed/index/search/sem_persist/sem_load` subsystem. Its L2-based
scores and existing valid same-platform index format are unchanged. Profiles using any new canonical
attribute configure only named clients and never reset/reconfigure that legacy selector. Named calls
never consult its state. Keep explicit separate legacy/new profiles during migration.

Tightening is intentional: unsupported providers/attributes, duplicate fields, nonliteral values,
invalid dimensions, credential literals and name collisions that were formerly ignored or loosely
accepted now fail. This is not silent compatibility for invalid legacy configurations. Historical audit
probes of unsupported behavior stay pinned to their audit baseline; they are not new acceptance tests.
This delivery does not fix all legacy loader/transport risks identified in [CONTEXT_RAG_AUDIT.md](CONTEXT_RAG_AUDIT.md),
and the new bounded TLS/deadline contract must not be attributed to old `memory->` calls.
