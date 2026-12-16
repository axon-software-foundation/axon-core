# Non-relational data contract

Status: design contract with an initial implementation in unreleased source.
See [MONGODB.md](../MONGODB.md) for the exact implemented surface and limitations; replica-set transactions are implemented in adapter >=0.2.0;
collection-level bulk writes are implemented in adapter >=0.3.0; change streams remain proposed. This proposal alone is not implementation evidence.
Implementation base: main `e29ccace604e9eb1dc292d5dfcd1068d587373bc`.

## Purpose and boundary

Extend the existing `db->` facade with document operations, using MongoDB as the first
non-relational backend. Keep SQL, documents and future key-value operations distinct by
capability. A common lifecycle does not imply a common query language or identical consistency.
Application code keeps configurations in main, functions or flow.database alias dictionaries.
No new flow, agent or task syntax is required.

The operator installs, secures and maintains the service. A separately installed
`axon-db-mongodb` process would link the supported external MongoDB client libraries.
Neither the server, shell, client SDK nor adapter executable enters the base Axon build or
portable archive. This proposal does not select a client-library version before build and
license verification on the supported platforms. See [external responsibilities](../EXTERNAL_SERVICES.md).

## Connection configuration

Proposed configuration fields:

| Field | Meaning |
| --- | --- |
| `driver` | `"mongodb"`; select a connector, not a new language namespace |
| `database` | Explicit target database; required, including inside flow aliases |
| `connection_string_env` | Environment variable containing the MongoDB URI; preferred for secrets |
| `connection_string` | Explicit URI; mutually exclusive with connection_string_env |
| `executable` | Optional independently installed adapter path or PATH command |
| `name` | Optional name in the existing cross-driver connection registry |

Reject unknown options, incorrect types, empty values and embedded NUL. A URI database, if
present, must agree with `database`; `authSource` is an independent authentication setting.
No silent credential or database overrides. URI options and configuration precedence must be
documented and tested before additional connection fields are exposed.

Discovery: explicit executable, then `AXON_MONGODB_ADAPTER`, then `axon-db-mongodb` on PATH.
Do not invoke mongosh, Python or a substitute engine as a fallback. Do not install anything.
`db->validate` validates configuration without starting a process or contacting a service.
`db->connect` checks the protocol and makes an authenticated service request; an SDK client
object alone is not proof of a working connection. Error messages must redact credentials/URIs.
TLS certificate and hostname verification are required by default when TLS is selected;
plaintext loopback development must be an explicit documented choice.

## Shared lifecycle and capability discovery

Retain connect, connection, is_open, close and capabilities, shared name reservations, the
connection limit and cleanup after failed opens. Existing SQL call signatures and SqlError
behavior remain unchanged. Add document capabilities without removing existing keys.

Proposed additions: `documents`, `aggregation`, `bulk_write`, `indexes`, `canonical_ejson`
and `change_streams`. Unimplemented capabilities report false. `transactions` must reflect
both connector support and deployment eligibility; standalone MongoDB must not advertise
multi-document transactions. Server authorization can still reject an eligible operation.
Capability discovery is not a health probe or a guarantee of permissions. A topology change
may invalidate a previously reported capability; handle the server error explicitly.

First milestone: CRUD, aggregation, indexes, bounded reads, type conversion, lifecycle and
recovery. Explicit session transactions now have separate real replica-set acceptance in
[MONGODB_TRANSACTIONS.md](../MONGODB_TRANSACTIONS.md). Bulk writes are covered by [MONGODB_BULK.md](../MONGODB_BULK.md).
Change streams belong to the later service/streaming milestone.
Do not report the entire non-relational layer complete after the first connector milestone.

## Proposed document operations

All names and signatures below are proposals, not executable reference examples.

| Call | Result / rule |
| --- | --- |
| `db->find(handle, collection, filter={}, options={})` | Bounded list of document dictionaries; empty matches return [] |
| `db->find_one(handle, collection, filter={}, options={})` | Document or null when no document matches |
| `db->insert_one(handle, collection, document, options={})` | Acknowledged result with inserted_id |
| `db->update_one(handle, collection, filter, update, options={})` | matched_count, modified_count and optional upserted_id |
| `db->replace_one(handle, collection, filter, document, options={})` | Explicit whole-document replacement |
| `db->delete_one(handle, collection, filter, options={})` | deleted_count; never an implicit delete-many |
| `db->aggregate(handle, collection, pipeline, options={})` | Bounded result list; pipeline is an ordered list of stages |
| `db->create_index(handle, collection, keys, options={})` | Index name; keys are ordered [field,direction] pairs |
| `db->list_indexes(handle, collection, options={})` | Bounded list of index descriptions |
| `db->drop_index(handle, collection, name, options={})` | Explicit named-index removal |

No SQL translation. Filters and update documents keep the backend's documented semantics.
Dictionary values are data, not embedded shell/JavaScript source. This is not a sandbox:
application code must validate user-supplied filters/operators and collection names.
Index key order and sort order use lists of pairs because Axon dictionaries are not an ordered
BSON field sequence. Duplicate fields, ordered-document equality and duplicate-key BSON
cannot be represented faithfully by ordinary dictionaries; reject unsupported cases rather
than silently collapsing them. A separate ordered representation needs its own future contract.

Start with acknowledged writes only. Unknown options fail; unsupported operations fail before
side effects. Upsert requires explicit opt-in. Aggregation stages that write (`$out`, `$merge`)
are rejected in the first read-only aggregate operation, including nested occurrences where
applicable; do not claim aggregation is read-only by convention alone. General administrative
commands and server-side code execution are outside this milestone.

## Data exchange: native mode and explicit canonical mode

Axon currently has null, bool, number (double), string, bytes, list and dictionary. It has no
native ObjectId, Decimal128, date or exact int64 scalar. Define two explicit encodings through
`options.encoding`: `"native"` (default) and `"canonical_ejson"`.
Encoding applies to operation data arguments and returned document values/identifiers, not to
connection handles, collection names, option dictionaries or result-envelope metadata.
Do not infer encoding from document contents. The two modes cannot be mixed inside a document.

| Value | Native mode | Canonical Extended JSON mode |
| --- | --- | --- |
| null / boolean / string | Direct mapping; validate UTF-8 | Standard JSON scalar |
| Axon finite number | BSON double on write | BSON type selected through explicit canonical wrapper |
| BSON int32 / int64 on read | Number only within +/-9007199254740991; otherwise conversion error | `$numberInt` / `$numberLong` decimal strings |
| BSON finite double | Number | `$numberDouble` representation |
| nested object / array | Recursive dictionary / list conversion | Recursive canonical document / list |
| Axon bytes / BSON binary subtype 0 | Direct bytes, including empty values | `$binary` base64 and explicit subtype |
| Other BSON binary subtypes / UUID | Error; never discard subtype | `$binary` with preserved subtype |
| ObjectId / date / Decimal128 / timestamp | Error; never guess string or number conversions | Explicit standard canonical representations |
| Non-finite doubles | Error | Explicit canonical numeric representation; never Axon numeric NaN |
| Regex / minKey / maxKey | Error | Standard canonical representation, subject to tested support |
| Deprecated types / code / unusual BSON | Error | Reject until a documented, tested representation exists |

Canonical mode uses ordinary Axon dictionaries/lists containing the standard EJSON wrappers;
exact integer and decimal payloads remain strings. It is an explicit codec boundary, not a new
reserved word, magical variable or an implicit interpretation of every dictionary in Axon.
In native mode, a dictionary shaped like `{"$oid":"..."}` remains an ordinary document;
server restrictions may reject such a field, but the codec must not reinterpret it as an ID.
Canonical mode must reject ambiguous/invalid wrappers, duplicate fields and representations
it cannot preserve. It must not silently fall back to relaxed JSON.

Native mode preserves supported values but does not promise original BSON numeric type
identity on read/write. Canonical mode is the path for preserving supported BSON type identity;
it is not a general BSON backup format. Dictionary ordering and duplicate BSON field names
remain outside this contract in both modes. Preserve binary subtype, exact numeric payloads,
date milliseconds and ObjectId bytes in the supported round-trip tests.

A missing field remains absent from the result dictionary; a present null remains a key with
null. Existing Axon lookup alone cannot distinguish them. The generic
`dict->has(document, key)` membership operation is now implemented in unreleased source; it
checks key presence, not truthiness, and leaves ordinary indexing semantics unchanged. See
[the dictionary contract](../DICTIONARIES.md) and its executable acceptance example.
Generated ObjectIds make native-mode results unrepresentable: applications using native mode
must provide supported explicit IDs (for example strings), or choose canonical mode. Validate
this requirement before writes; never discover it only after inserting an automatic ID.

## Limits, concurrency and errors

Use existing request deadlines and parent cancellation without extending the parent's budget.
Before publishing defaults, specify finite document depth, request bytes, result document count,
result bytes, batch size, connection selection and socket budgets; validate them locally.
Results exceeding a limit raise an error, not a success-shaped truncated list. Distinguish a
user-requested result limit from an exceeded safety budget. Always close server cursors on
completion, failure, cancellation, abandoned iteration and connection teardown.

A connection serializes operations; independent connections may overlap in parallel blocks.
An implemented replica-set transaction has one branch owner and explicit cleanup. Do not share mutable native
client/session objects across threads without the supported client's ownership rules.
No automatic runtime replay or reconnect-and-retry of writes. Explicitly configure the SDK's
retryable-write policy as well; otherwise a no-replay promise would be misleading. A lost
reply can mean an unknown write outcome, even if the client raises an error.

Document operation failures use a new documented `DataError:` diagnostic family; preserve
existing SQL errors. Include backend code/category and safe labels without credentials or
full request bodies. Preserve adapter availability after ordinary authentication/query errors;
lost processes invalidate affected sessions. Connection-name reservations must be reusable.
Cancellation must settle or invalidate a session before its next request. Do not return null,
[], PASS or a fake connection for an operational failure.

## Acceptance plan and delivery gates

Each executable delivery must include an asserted `.axon` example, its fixtures, complete
configure/build/test commands, prerequisites, full English PR title/body and known skips.
Proposed snippets must never enter executable documentation tests as working features.

| Gate | Evidence required |
| --- | --- |
| Structure primitives | dict presence handles null/false/0/empty values; invalid arity/types; existing indexing regression |
| Codec | Nested structures, Unicode/NUL values, invalid UTF-8 keys/values, empty arrays/maps/bytes, depth/size boundaries |
| Exact types | int64 boundaries, Decimal128, ObjectId, dates, UUID/subtypes, canonical wrapper collisions and invalid wrappers |
| Real CRUD | Insert/find/update/replace/delete; unique IDs; projection/sort/limit; index create/list/drop; deterministic cleanup |
| Local computation | Real aggregation builds a compact context dictionary without needing a model |
| Negative recovery | Bad credentials, absent executable, invalid protocol, DNS/refused port, unauthorized operation, bad filters and duplicate keys |
| TLS | Trusted CA/hostname success, untrusted CA and wrong hostname failure; no disabled verification |
| Limits and parallel | Overlapping independent requests, bounded results, cancellation, owner cleanup and subsequent healthy calls |
| Cross-driver | SQLite, DuckDB and PostgreSQL operations, named registry and ownership remain covered |
| Transactions follow-up | Real replica-set commit/abort/conflicts/unknown outcome and branch isolation, never a fake standalone success |
| Packaging | Base archive has no MongoDB binaries/SDK; extracted independent adapter runs with documented prerequisites |

Run against a real standalone service for initial operations and an isolated replica set for
transactions. Local installed service, Docker and remote service are deployment choices, not
three different APIs. Fakes are allowed only for protocol/error unit tests; they are not proof
of MongoDB compatibility. Do not run destructive acceptance against an arbitrary production
namespace; generate a disposable database and clean up only resources owned by the test.

## Later extension points

Key-value, Redis, DynamoDB, graph stores and streaming need separate capabilities and operation
contracts; changing `driver` alone cannot provide every database model. Reuse lifecycle,
explicit configuration, secrets, supervision, limits and error recovery. Add model-specific
operations under the same facade only when their semantics and acceptance are defined.
MongoDB support does not imply Atlas vector search, GridFS, change streams, automatic RAG or
training. Those remain separately validated roadmap items.

Remote model providers (OpenAI, Anthropic and Google Gemini) remain a separate provider layer
with environment-based API credentials, verified HTTPS, limits, cancellation and explicit costs.
They can consume compact locally prepared context; their existence is not implied by a database
adapter or by a working public HTTP request.

## Primary references

- [MongoDB BSON types](https://www.mongodb.com/docs/manual/reference/bson-types/)
- [MongoDB Extended JSON v2](https://www.mongodb.com/docs/manual/reference/mongodb-extended-json/)
- [MongoDB transaction deployment requirements](https://www.mongodb.com/docs/manual/core/transactions-production-consideration/)

These references describe backend semantics, not implemented Axon functionality.
