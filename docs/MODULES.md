# Native modules — 0.4.0-beta.1

Native calls use `module->function(...)` without imports. The dispatcher is in
[runtime/src/interpreter.cpp](../runtime/src/interpreter.cpp); image, codec and hash operations
are delegated to [modules.cpp](../runtime/src/modules.cpp). Implementation and validation are
separate: the examples below assert selected behavior, not complete conformance of each API.

`db->connect` and `db->validate` also accept native immutable database configurations;
`sql->connect` retains the same compatibility. Configuration declarations and live handles are
different types. See [DATABASE_DECLARATIONS.md](DATABASE_DECLARATIONS.md).

Model calls use agent attributes rather than module configuration dictionaries; see
[MODEL_PROVIDERS.md](MODEL_PROVIDERS.md) for provider protocols, credentials and budgets.

## Strings, numbers and lists

`find`/`index` is a **literal** substring search returning a zero-based index or `-1`.
Use `match` for the first regex match string (or null), `find_all` for all matches,
`test`/`matches` for regex search, `replace` for replacement, `split` for splitting and
`sub(pattern, replacement, count)` for a limited number of replacements. Regex syntax is
ECMAScript; `[0-9]` avoids string-escape ambiguity. Invalid regexes are not handled uniformly:
`match` returns null, `test` returns false and `replace`/`split` may fall back to literal operations.

<!-- axon-check: run -->
```axon
main {
    s = "Hello 123"
    if s.find("123") != 6 { raise "literal find" }
    if s.find("[0-9]+") != -1 { raise "find is not regex" }
    if s.match("[0-9]+") != "123" { raise "regex match" }
    if s.find_all("[0-9]+").size() != 1 { raise "regex list" }
    if s.test("^Hello") != true { raise "regex search" }
    if s.replace("[0-9]+", "X") != "Hello X" { raise "replace" }
    if s.split("[ ]+")[1] != "123" { raise "split" }
    if "a1b2".sub("[0-9]", "X", 1) != "aXb2" { raise "sub" }
    if " axon ".strip().upper() != "AXON" { raise "string methods" }
    n = -2.6
    if n.abs().floor() != 2 { raise "number methods" }
    if n.ceil().tostr() != "-2" { raise "number conversion" }
    items = [1, 2]
    items.append(3)
    if items.pop() != 3 { raise "list pop" }
    if items.first() != 1 || items.last() != 2 { raise "list ends" }
}
```

Additional implemented methods include string `contains`, `startswith`, `endswith`, `lower`,
`lstrip`, `rstrip`, `length`, `repeat`, `toint`, `tofloat`; number `round`; list `size`,
`contains`, `join`, `reverse`, `isempty`. String length/indexing uses bytes, not Unicode graphemes.
Do not assume a string `.tostr()` conversion: the current numeric `.tostr()` implementation
is distinct from string methods.

## Dictionary key presence

`dict->has(document, key)` returns a bool for an exact string key. Present null, false, zero,
empty strings and empty containers all count as present. No key is inserted and no nested
path is traversed. Invalid arity/types and unknown dict calls raise catchable `DictError:`.
`dict` remains an ordinary variable name; `dict->` is a native module namespace.
See [DICTIONARIES.md](DICTIONARIES.md) for semantics and the executable acceptance example.

<!-- axon-check: run -->
```axon
main {
    record = {"score":null, "enabled":false, "items":[]}
    if dict->has(record, "score") != true { raise "present null" }
    if dict->has(record, "enabled") != true { raise "present false" }
    if dict->has(record, "absent") != false { raise "absent key" }
    if record["absent"] != null { raise "existing indexing contract" }
    if dict->has(record, "absent") { raise "lookup inserted a key" }
    try { dict->has(record, 42) } catch err {
        if err != "DictError: dict->has: key must be a string" { raise err }
    }
}
```

## JSON, CSV and files

<!-- axon-check: run -->
```axon
main {
    data = json->parse('{"answer":42}')
    if data["answer"] != 42 { raise "JSON parse" }
    if json->parse(json->stringify(data))["answer"] != 42 { raise "JSON roundtrip" }
    rows = csv->parse("name,value\naxon,42\n")
    if rows.size() != 1 || rows[0]["name"] != "axon" { raise "CSV parse" }
    if csv->parse(csv->stringify(rows))[0]["name"] != "axon" { raise "CSV roundtrip" }
    if file->write("doc-example.txt", "axon") != true { raise "file write" }
    file->append("doc-example.txt", " core")
    if file->read("doc-example.txt", true) != "axon core" { raise "file read" }
    if file->exists("doc-example.txt") != true { raise "file exists" }
    file->delete("doc-example.txt")
}
```

| API | Behavior / boundary |
| --- | --- |
| `file->read(path, raw=false)` | Auto-detects CSV/TSV, JSON, PDF, DOCX, XLSX; otherwise returns text. `true` forces raw text. Missing files return null with a warning |
| `file->write(path, text)`, `file->append(path, text)` | Writes with the process user's permissions; returns true only after a successful stream close, false on open/write/close failure |
| `file->exists(path)`, `file->delete(path)`, `file->mkdir(path)`, `file->rmdir(path)`, `file->ls(path)` | Native filesystem operations; not a sandbox |
| `json->parse(text)`, `json->stringify(value, indent=0)`, `json->write(path, value, indent=2)` | Strict complete JSON text, UTF-8/Unicode escapes, finite doubles; details below |
| `csv->parse(text, delimiter=",", header=true)`, `csv->stringify(rows, delimiter=",")`, `csv->write(path, rows)` | Native CSV conversion; delimiter is exactly one byte, excluding NUL, CR, LF and quote |

### CSV/JSON argument contract

The six CSV/JSON calls above reject missing/extra arguments and invalid argument types with
catchable `CsvError:` / `JsonError:` messages naming the call. Unknown CSV/JSON functions also
raise an error. The accepted argument counts are 1–3 for CSV parse, 1–2 for either stringify,
exactly 2 for CSV write, exactly 1 for JSON parse, and 2–3 for JSON write.

- CSV parse requires string text, an optional single-byte delimiter and optional bool header.
  The default delimiter is comma; tab is valid. Empty text returns an empty list.
- CSV stringify/write require a list whose rows are all dictionaries or all lists; an empty
  list remains valid. CSV format and cell rules are defined below.
- JSON parse accepts string text or an existing dictionary/list (legacy passthrough).
  Use the string `"null"` for JSON null; a missing argument or an Axon null input is an error.
- JSON indentation must be a finite integer from 0 through 32; zero is compact. Defaults
  remain 0 for stringify and 2 for write. String/bool/fractional/negative/non-finite values
  and excessive indentation are rejected before conversion to a native integer.
- CSV/JSON write require a non-empty string path without NUL. Invalid arguments are rejected
  before opening/truncating a file. Argument expressions still evaluate normally before
  validation; their side effects are not rolled back. Filesystem open failures retain the
  existing `false` result. This patch does not establish atomic or durable writes.

Compatibility correction after beta.1: these calls no longer silently coerce invalid inputs,
ignore extra arguments, truncate multi-byte delimiters or return placeholder defaults when
required arguments are missing. Pass correctly typed arguments and catch the module error.
The subsequent format-integrity correction below also validates complete JSON text and CSV
records. The HTTP response parser remains separate; other native modules retain their contracts.

<!-- axon-check: run -->
```axon
main {
    caught = false
    try { csv->parse("a\nb\n", "") } catch err {
        if err.find("CsvError: csv->parse:") != 0 { raise err }
        caught = true
    }
    if caught == false { raise "delimiter validation" }
    if json->parse(json->stringify({"ok":true}, 2))["ok"] != true { raise "recovery" }
}
```

See [native_data_arguments.axon](../examples/validation/native_data_arguments.axon) for
full argument, file-preservation and parallel recovery acceptance.

### Write-result contract

`file->write`, `file->append`, `json->write` and `csv->write` close the output stream before
returning success. Buffered write/close failures return `false`, just like an open failure;
a subsequent operation can still succeed. Success logs are emitted only after closing succeeds.
A successful close means the stream reported success, not that data was fsynced to durable storage.
A write failure can leave partial/truncated contents, and append failures may leave a prefix;
these operations do not roll back filesystem effects or perform atomic replacement.

The pre-opening argument/serialization protections above remain unchanged. See
[file_write_status.axon](../examples/validation/file_write_status.axon) for portable success,
open failure, buffered output and recovery examples. `io.write_failure` additionally uses the
real Linux `/dev/full` device to verify deferred errors, with small and large payloads. That
specific fixture is explicitly skipped on hosts without the device, including Windows/macOS;
the portable Axon acceptance still runs there.

### JSON/CSV data integrity

JSON text must contain exactly one complete value followed only by JSON whitespace. Incomplete
objects/arrays, trailing content, malformed numbers/escapes, duplicate decoded object keys,
invalid UTF-8 and unpaired surrogates raise `JsonError:`. Escaped Unicode, including surrogate
pairs, is decoded to UTF-8. Parsing and serialization have a nesting limit of 128. JSON null,
bools, strings, lists and dictionaries retain their existing types; dict/list parse passthrough
is preserved. Bytes and non-finite numbers cannot be serialized as JSON.

Numbers remain IEEE-754 doubles. Locale-independent serialization emits enough decimal digits
to round-trip the stored double without an unsafe integer cast; this can change textual output
and checksums. It does not provide arbitrary-precision decimal or integer arithmetic. Quote
identifiers/integers needing exact precision beyond the double range. Overflow and nonzero
underflow-to-zero JSON tokens are errors; representable subnormal values are accepted.

CSV parses quoted records across line endings, preserves CR/LF inside quotes and handles doubled
quotes. Duplicate header names, inconsistent row widths, unterminated quotes and content after
a closing quote raise `CsvError:`. Physically empty lines are still skipped. Dictionary output
uses the sorted union of all row keys, including keys first seen after row one; absent fields
become empty fields. Header names and both dictionary/list cells are quoted when needed.

CSV has no universal typed-value schema. Axon's explicit convention is:

- Quoted fields are strings. Unquoted finite decimal tokens and true/false (also uppercase)
  are inferred as numbers/bools. Other tokens, including out-of-range numbers, remain strings.
- String cells that would be inferred as numbers/bools are quoted when written, preserving
  identifiers such as `"000123"` and text such as `"true"`. This changes the previous behavior
  that inferred numbers even inside quoted fields.
- Cells support strings, finite numbers, bools and null. Null/missing fields serialize as empty
  fields and parse back as empty strings; CSV does not preserve a distinct null type. Nested
  containers/bytes and zero-column rows are errors rather than silently discarded data.

`file->read` auto-detection surfaces these errors as catchable module errors; `raw=true` still
returns uninterpreted bytes as text. JSON Lines is not implemented as a multi-record format.
`json->write` / `csv->write` serialize before opening the destination, so serialization errors
preserve existing contents. They write binary-mode bytes, avoiding Windows newline translation
inside quoted fields. This is not an atomic/durable-write guarantee for subsequent I/O failures.

Compatibility: callers relying on partial/malformed JSON, duplicate keys/headers, ragged CSV,
quoted numeric inference or silently omitted cells must correct their inputs or explicitly read
raw content. Well-formed calls and argument-validation rules remain. No global locale is changed.

<!-- axon-check: run -->
```axon
main {
    text = json->parse("\"\\u00f1\\ud83d\\ude80\"")
    if text != "ñ🚀" { raise "Unicode" }
    rows = [{"text":"one\ntwo", "id":"000123"}]
    restored = csv->parse(csv->stringify(rows))
    if restored.length() != 1 { raise "CSV records" }
    if restored[0]["text"] != "one\ntwo" { raise "CSV multiline" }
    if typeof(restored[0]["id"]) != "string" { raise "CSV identifier" }
}
```

See [data_format_integrity.axon](../examples/validation/data_format_integrity.axon) for full
format, file-preservation, read/write and parallel recovery acceptance. These are focused
regressions, not exhaustive certification or streaming/large-file resource guarantees.

File paths are relative to the process working directory; this differs from import resolution.
Document readers are native code in `document_io.cpp`, `office_reader.cpp`, `pdf_reader.cpp`. They are not a MuPDF integration and are not a promise to handle arbitrary
PDF/Office files. `pdf->text(path)` and `pdf->parse(path, mode="t")` exist; mode `"i"` selects image
extraction. Document/image extraction needs a broader fixture corpus and cross-platform integration tests.

## Hashes and codecs

<!-- axon-check: run -->
```axon
main {
    if hash->sha256("abc") != "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" { raise "SHA256" }
    if hash->md5("abc") != "900150983cd24fb0d6963f7d28e17f72" { raise "MD5" }
    if codec->b64_decode(codec->b64_encode("Axon")) != "Axon" { raise "Base64" }
    if codec->hex_decode(codec->hex_encode("Axon")) != "Axon" { raise "hex" }
    if codec->url_decode(codec->url_encode("a b&c")) != "a b&c" { raise "URL codec" }
}
```

Only SHA-256 and MD5 are implemented. SHA-1 and SHA-512 raise explicit unsupported errors.
MD5 is provided for compatibility, not as a recommended integrity/security primitive.

## Key-value and semantic memory

Values in key-value memory are converted to strings; this is not typed object storage.
Supported scopes are `runtime` (default), `session`, `shared`, `persistent`.
Persistent scope does not automatically write to disk: use `persist`/`load` explicitly.
Reading a missing key or a stored empty string currently yields null; `has` distinguishes presence.

<!-- axon-check: run -->
```axon
main {
    memory->store("answer", 42)
    if memory->get("answer") != "42" { raise "memory converts to string" }
    if memory->has("answer") != true { raise "memory has" }
    memory->remove("answer")
    if memory->has("answer") != false { raise "memory remove" }
}
```

Implemented key-value calls: `store(key, value, scope="runtime", ttl=0)`, `get(key, scope)`,
`has(key, scope)`, `remove(key, scope)`, `clear(scope)` (also `"all"`), `keys(scope)`, `size(scope)`,
`persist(path)` and `load(path)`. TTL is in seconds. Persistence and expiry need broader integration
coverage than the small example above.

Semantic memory uses Ollama embeddings and an HNSW L2 index. Implemented calls include
`embed(text)`, `index(text, metadata)`, `search(query, top_k)`, `sem_size()`, `sem_persist(path)` and
`sem_load(path)`. It is not an automatic RAG pipeline, and named memory policies do not imply
shared-memory IPC or automatic conversation persistence.

This configuration receives syntax checking only; install the embedding model separately.
A real acceptance test must verify retrieved content and persistence with the running service.

<!-- axon-check: check -->
```axon
embedding DocMemory {
    provider = "ollama"
    model = "nomic-embed-text"
    endpoint = "http://localhost:11434"
    dim = 768
}
main {
    memory->index("Axon orchestrates agents.", "overview")
    print(memory->search("What does Axon do?", 3))
}
```

## Dates

<!-- axon-check: run -->
```axon
main {
    if date->format("2026-07-05", "DD/MM/YYYY") != "05/07/2026" { raise "date format" }
    if date->before("2026-01-01", "2026-07-05") != true { raise "date order" }
    if date->after("2026-07-05", "2026-01-01") != true { raise "date order" }
}
```

`now()` and `timestamp()` use the process's local timezone; `unix()` returns epoch seconds.
`parse(text)`, `add(text, count, unit)`, `sub(text, count, unit)` and `diff(a, b, unit)` are
implemented. This is not a timezone-aware calendar library; DST, invalid dates and all calendar
boundaries are not certified by the example. Inspect the implementation before relying on those edge cases.

## External tools, images and interoperability

| Area | Implemented entry points | Validation boundary |
| --- | --- | --- |
| Images (stb) | `image->info(source)`, `save(path, base64, format)`, `resize(source, width, height)`, `convert(source, format)` | Image inputs may be paths/base64 depending on operation. Codec/format/error coverage remains incomplete |
| OCR (Tesseract) | `ocr->installed()`, `languages()`, `read(path, language="eng")` | Tesseract and language data are external. Local Linux success/failure checks passed; no complete CI OCR integration matrix |
| Shell | `shell { ... }`, `shell->exec(command)`, `shell.stdout`, `shell.exitcode` | Independent cancellable process; structured __result__ with stdout/stderr/exit_code; host shell dialect |
| Python | `python { ... }` | Explicit [name=value] inputs, return, typed __result__; fresh external Python process; see PYTHON_INTEROP.md |
| Databases / SQL | `db->connect/query/execute/script/capabilities`, compatible `sql->` aliases | Embedded SQLite, optional external DuckDB/PostgreSQL adapters; MongoDB document operations have their own contract in MONGODB.md; see DATABASES.md and INTEROP.md |
| Storage alias | `storage->query(db, statement, params, options)` | SQL query alias; no implicit connection or additional drivers |
| Whisper | `whisper->transcribe(...)` | Stub returning an empty string; no working transcription integration |
| HTTP/HTTPS | `http->get/post/json` | Public module in the working tree; verified TLS, structured responses and limits; see HTTP_STATUS.md |
| MCP, gRPC, WebSockets, mesh | Design/interface work | No supported public module contract in this alpha |

OCR uses unique temporary directories. Native calls are serialized across sibling interpreters;
this does not make arbitrary external processes preemptible.
Failures are returned as `[ocr] ...` strings (or null for missing arguments), not structured exceptions.
General TLS/HTTPS support cannot be inferred from the specialized Ollama HTTP clients.
See [HTTP_STATUS.md](HTTP_STATUS.md), [SECURITY.md](../SECURITY.md) and [ROADMAP.md](ROADMAP.md).

## Non-relational documents

MongoDB uses the same db-> lifecycle with document-specific CRUD, aggregation and index
operations through an independently installed adapter. It does not translate SQL. See
[MONGODB.md](MONGODB.md) for exact native/canonical BSON types, limits, errors and external
service/client prerequisites. Replica-set transactions use the existing begin/commit/rollback
facade with adapter >=0.2.0; see [MONGODB_TRANSACTIONS.md](MONGODB_TRANSACTIONS.md).
Collection-level bulk writes are implemented in adapter >=0.3.0; see [MONGODB_BULK.md](MONGODB_BULK.md).
Change streams remain pending.
The following is pure validation; it does not contact or install MongoDB.

<!-- axon-check: run -->
```axon
main {
    config = {"driver":"mongodb", "database":"axon_demo", "connection_string_env":"AXON_MONGODB_URI"}
    if db->validate(config) != true { raise "MongoDB config" }
    if dict->has(config, "connection_string_env") != true { raise "Explicit environment reference" }
}
```

## Public HTTP/HTTPS

`http->get(url, options)` and `http->post(url, body, options)` return status, ok, body, final URL
and lowercase header lists. `http->json(url, options)` performs GET and strictly decodes a successful
response; `http->json(response)` decodes an existing response body, including non-2xx responses.
See [HTTP_STATUS.md](HTTP_STATUS.md) for argument types, defaults, TLS, redirect and size limits.

<!-- axon-check: run -->
```axon
main {
    response={"status":200,"body":"{\"value\":42}"}
    data=http->json(response)
    if data["value"] != 42 { raise "HTTP JSON decoding" }
    caught=false
    try { http->json({"body":"not JSON"}) } catch err {
        if err.find("HttpError:") != 0 { raise "unexpected HTTP error" }
        caught=true
    }
    if caught == false { raise "invalid HTTP JSON was accepted" }
}
```

## Native SQL / SQLite

Connections can be configured in flow dictionaries, opened in main/functions, passed to agents/tasks,
and looked up by name in the same interpreter family. See [INTEROP.md](INTEROP.md) for SQL types,
transaction ownership, parameters, limits, cancellation, build provenance and pending drivers.

<!-- axon-check: run -->
```axon
flow Data { debug=false database={"primary":{"driver":"sqlite","database":":memory:"}} }
func open_database(config) { return sql->connect(config) }
main {
    db=open_database(Data.database["primary"])
    sql->execute(db,"CREATE TABLE numbers(value INTEGER)")
    sql->begin(db)
    sql->execute(db,"INSERT INTO numbers VALUES (?)",[42])
    sql->commit(db)
    rows=sql->query(db,"SELECT value FROM numbers")
    if rows[0]["value"] != 42 { raise "SQLite result" }
    sql->close(db)
}
```


## Common database API (unreleased source)

`db->` and `sql->` share connection handles and names. Configuration selects the driver;
`db->capabilities(connection)["execution"]` reports `embedded` for SQLite or `external_process`
for DuckDB. The following example runs with the base runtime alone. For DuckDB, change the
configuration to `driver="duckdb"` and install the separate adapter as described in
[DATABASES.md](DATABASES.md); the standard DuckDB CLI is not a protocol adapter.

<!-- axon-check: run -->
```axon
flow Analytics {
    debug=false
    database={"local":{"driver":"sqlite","database":":memory:"}}
}
main {
    connection=db->connect(Analytics.database["local"])
    rows=db->query(connection,"SELECT $value AS answer",{"value":42})
    if rows[0]["answer"]!=42 { raise "Database result" }
    if sql->is_open(connection)!=true { raise "Alias compatibility" }
    db->close(connection)
}
```


## External PostgreSQL service configuration (unreleased source)

The operator provisions the server, database/account, network and TLS. pgAdmin is a client;
no service is installed or started by a declaration. The optional adapter and its libpq client
runtime stay outside the core. See [POSTGRESQL.md](POSTGRESQL.md) and
[EXTERNAL_SERVICES.md](EXTERNAL_SERVICES.md). This pure example runs without those dependencies.

<!-- axon-check: run -->
```axon
flow Service {
    debug=false
    database={"primary":{"driver":"postgresql","database":"application","host":"127.0.0.1","port":5432,"sslmode":"verify-full","password_env":"AXON_POSTGRES_PASSWORD"}}
}
main {
    if db->validate(Service.database["primary"])!=true { raise "Invalid configuration" }
    print("Configuration validated; connect explicitly after provisioning the service")
}
```


## Named embedding clients

Immutable top-level `embedding Name { ... }` profiles support explicit `embedding->open` and
`embedding->encode` with operator-managed Ollama, strict batch validation and per-client budgets.
Declarations and opening perform no service I/O. Flow references select profiles. Explicit `collection`/`context` RAG is described in
[RAG.md](RAG.md). See [EMBEDDING_CLIENTS.md](EMBEDDING_CLIENTS.md) for the complete contract, examples and legacy compatibility.


## Explicit RAG

Named `collection`/`context` profiles support bounded local document preparation, persistent SQLite
collections, exact cosine retrieval and evidence assembly with source markers. Execution and agent
generation remain explicit. See [RAG.md](RAG.md) for operations, limits, provenance, concurrency and complete live/protocol Axon examples.
