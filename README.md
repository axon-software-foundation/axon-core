# Axon Language

A programming language and C++17 runtime for defining agents, chaining tasks and orchestrating local and remote model calls.

**Development version: 0.4.0-beta.1.** The beta scope is defined in [BETA_SCOPE.md](docs/BETA_SCOPE.md).
[VERSION](VERSION) is the authoritative release identifier. Passing CI does not publish a release.
See [Releases](https://github.com/axon-software-foundation/axon-core/releases) for actual downloads.

Current source also supports [model-provider attributes](docs/MODEL_PROVIDERS.md):
OpenAI Responses, Anthropic Messages, Gemini generateContent and explicit Ollama endpoints,
with environment credentials, bounded requests and independent parallel calls.

Current source also supports [native database declarations](docs/DATABASE_DECLARATIONS.md):
immutable named configurations and per-flow references, alongside the existing dictionary/JSON API.

## Start without an LLM

Save this as `hello.axon`. It runs without Ollama or other external services.

<!-- axon-check: run -->
```axon
func twice(n) { return n * 2 }
main {
    result = twice(21)
    if result != 42 { raise "unexpected result" }
    print("Hello from Axon: ", result)
}
```

After building, run `./build-validation/axon run hello.axon` on Linux/macOS,
or `./build-validation/axon.exe run hello.axon` in Windows Git Bash.

## Build and validate

Requirements: CMake 3.20+ (including CTest), a C++17 compiler, Bash, Make/Ninja and Python 3.9+
for the complete test suite. Native Axon/SQLite execution does not require Python.
OpenSSL development files are required for local TLS tests; Unix builds also use system libcurl
development files. Ollama and Tesseract are optional and are not required for the automated baseline.

Windows, from Git Bash with MSYS2 UCRT64 GCC and Ninja installed:

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
bash scripts/validate.sh Debug -G Ninja -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 -DPython3_EXECUTABLE="$AXON_PYTHON" -DAXON_WARNINGS_AS_ERRORS=ON
```

Linux or experimental macOS, from the source root:

```bash
bash scripts/validate.sh Release -DAXON_WARNINGS_AS_ERRORS=ON
```

Use a new build directory when changing compilers or generators; set `AXON_BUILD_DIR` to override
`build-validation`. See [validation](docs/VALIDATION.md), [CI](docs/CI.md) and
[Docker](DOCKER_BUILD.md). For portable archives, use [releasing](docs/RELEASING.md).

HTTP build dependencies: Linux `libcurl4-openssl-dev libssl-dev`; macOS system libcurl and
OpenSSL from Homebrew; Windows MSYS2 `mingw-w64-ucrt-x86_64-openssl` for TLS fixture tests.
Windows downloads/builds the pinned minimal libcurl on first configure. See [HTTP](docs/HTTP_STATUS.md).

## Agent and task example

This example needs a running Ollama service and the `llama3.2` model (`ollama pull llama3.2`).
CI checks its syntax; it does not call the model. Missing providers and failed model requests
raise `ProviderError`; they do not substitute the input for generated output.

<!-- axon-check: check -->
```axon
flow Research { input = "Choose one fruit: banana, apple or mandarin." }
agent Processor {
    provider ollama
    model llama3.2
    task Analyze {
        input = __input__
        prompt = ["Choose exactly one fruit and name it."]
    }
    task Summarize {
        input = Analyze.output
        prompt = ["Give three characteristics of the chosen fruit."]
    }
}
main {
    result = Processor(flow.input)
    print("Analyze: ", Processor.Analyze)
    print("Summarize: ", result)
}
```

Agent invocation forms are `Processor(value)`, `Processor->Analyze(value)` and
`value >> Processor`. The [language reference](docs/LANGUAGE.md) explains their input,
output and timing contracts. The [module reference](docs/MODULES.md) documents implemented
APIs and their testing limits.

## Current scope

- Functions, closures, positional calls, control flow, lists/dictionaries and relative file imports.
- Full-agent calls, individual tasks, pipelines, cached task outputs and post-execution delays.
- Concurrent parallel blocks and pipeline groups with snapshot isolation; see [parallel execution](docs/PARALLEL.md).
- Ollama integration; native modules for files, JSON/CSV, hashes/codecs, dates, images and memory.
- Document readers and OCR integrations with narrower validation; see the module reference.

Execution budgets and host cancellation are documented in [execution control](docs/EXECUTION_CONTROL.md).

Public GET/POST/JSON and verified HTTPS are documented in [HTTP](docs/HTTP_STATUS.md).

**Pending:** MCP/gRPC/WebSockets, HTML scraping, additional LLM providers, complete multi-flow ownership
and distributed mesh.
A parser declaration or C++ interface is not evidence of a working language feature.

The CI baseline at public commit `7a1537f` passed Linux GCC Debug/Release, Windows UCRT64
Debug/Release, experimental macOS Apple Clang and the Linux Docker job. Windows portable
execution was also manually confirmed on a second Windows computer. This is not universal
platform support: macOS has no packaged download, and Linux archives have no established
cross-distribution ABI baseline. See [capability evidence](FEATURES.md) and [roadmap](docs/ROADMAP.md).

## Documentation and community

- [Language](docs/LANGUAGE.md) and [modules](docs/MODULES.md)
- [Validation and evidence](docs/VALIDATION.md)
- [Contributing](CONTRIBUTING.md), [code of conduct](CODE_OF_CONDUCT.md) and [security](SECURITY.md)
- [Changelog](CHANGELOG.md) and [release checklist](docs/GITHUB_LAUNCH.md)
- [Issues](https://github.com/axon-software-foundation/axon-core/issues) for reproducible bugs and proposals

English is the canonical documentation language. Reports in English or Spanish are welcome.
See the [example inventory](examples/README.md) before running legacy samples.
Legacy examples outside `examples/validation/` may require external files, Python or services;
they are not all release acceptance examples. Historical RFCs are design records, not current API guarantees.

## License

Axon code is MIT licensed: see [LICENSE](LICENSE). Dependencies retain their licenses in
[licenses](licenses) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

The common `db->` API supports embedded SQLite and an optional external DuckDB adapter in the
unreleased source tree; `sql->` remains compatible. See [database adapters](docs/DATABASES.md)
and [interop and SQL](docs/INTEROP.md). Published beta.1 assets retain their original scope.
Configuration can live in flow dictionaries, main or functions. The base build fetches only the
existing SQLite dependency for this layer: it does not download, compile, link or bundle DuckDB.
DuckDB users separately install `axon-db-duckdb` and configure its path or PATH. The ordinary
`duckdb.exe` CLI is not this protocol adapter. No Python runtime is required for the adapter.

Within a flow, `database` declares configurations by alias; opening is explicit. See
[the connection contract and migration](docs/INTEROP.md#contextual-flowdatabase-registry) and
`examples/validation/flow_database.axon` for executable acceptance.

External Python supports explicit multiline inputs, typed returns and an independent process per
block. See [Python interoperability](docs/PYTHON_INTEROP.md) and the runnable
[acceptance example](examples/validation/python_interop.axon). Python and its packages are supplied
by the user; native Axon/SQLite execution does not depend on Python.


PostgreSQL service connections are available in unreleased source through an optional external
adapter; see [PostgreSQL](docs/POSTGRESQL.md). Operators provision their own databases/services,
credentials, network and TLS. This applies to all connectors, including MongoDB:
see [external-service responsibilities](docs/EXTERNAL_SERVICES.md). The core does not install them.

### Non-relational data in unreleased source

An optional independent MongoDB client adapter adds replica-set transactions, document CRUD, aggregation and ordered
indexes through `db->`, including explicit canonical BSON type preservation. The service,
adapter and client runtime are external prerequisites; they are not installed or embedded
by Axon. See [MONGODB.md](docs/MONGODB.md) for exact scope and acceptance and
[MONGODB_TRANSACTIONS.md](docs/MONGODB_TRANSACTIONS.md) for replica-set requirements and full builds.
Collection-level bulk writes are implemented in adapter >=0.3.0; see [MONGODB_BULK.md](docs/MONGODB_BULK.md).
Change streams remain separate work; published beta.1 assets are unchanged.


## Named embedding clients

Immutable top-level `embedding Name { ... }` profiles support explicit `embedding->open` and
`embedding->encode` with operator-managed Ollama, strict batch validation and per-client budgets.
Declarations and opening perform no service I/O. Flow references select profiles. Explicit `collection`/`context` RAG is described in
[docs/RAG.md](docs/RAG.md). See [docs/EMBEDDING_CLIENTS.md](docs/EMBEDDING_CLIENTS.md) for the complete contract, examples and legacy compatibility.


## Explicit RAG

Named `collection`/`context` profiles support bounded local document preparation, persistent SQLite
collections, exact cosine retrieval and evidence assembly with source markers. Execution and agent
generation remain explicit. See [RAG.md](docs/RAG.md) for operations, limits, provenance, concurrency and complete live/protocol Axon examples.
