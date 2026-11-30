# Axon 0.4.0-beta.1

This prerelease freezes the documented beta scope for local computation and model orchestration.
It builds on alpha.2 without changing runtime syntax or module implementations. Read
[BETA_SCOPE.md](BETA_SCOPE.md) for the supported surface and acceptance boundaries.

## Highlights

- Native parallel HTTP ingestion, typed SQLite storage/aggregation and explicit Python processing
  can be composed before sending a compact context to a model.
- A cross-module acceptance program verifies concurrent HTTP requests, parameterized SQL,
  rollback after a tentative insert, Python isolation/error recovery and structured shell results.
- The integrated acceptance also runs against the extracted portable package with a host Python.
- A metadata regression check compares VERSION, the CLI, changelog, notes and CI tag. Inconsistent
  version identities fail validation instead of producing mislabeled release assets.
- Complete source and portable acceptance instructions accompany the fixed beta scope.

## Compatibility

No additional migration from alpha.2 is required. Existing functions/imports, task chaining,
cooperative deadlines, native parallel branches, HTTP/HTTPS, SQLite, Python and shell contracts
remain in place. See LANGUAGE.md, MODULES.md, EXECUTION_CONTROL.md, PARALLEL.md, INTEROP.md and
PYTHON_INTEROP.md. Incompatible changes during beta require explicit migration notes and review.

Native Axon and SQLite do not require Python or a database server. Python blocks require an
external Python 3.9+ interpreter; use AXON_PYTHON to select it and install packages there.
Ollama/model weights and Tesseract are optional external dependencies. None of these tools,
model weights or Python packages is bundled. Fresh Python processes do not share session variables.

## Downloads and platform boundaries

Use only assets attached to this official release and verify the matching .sha256 file.
Extract Actions container ZIPs before selecting the actual portable archives for publication.
Windows x64 uses a MinGW/UCRT64 portable archive, without an installer, signing or automatic updates.
Linux x86_64 uses native system libraries; no cross-distribution ABI guarantee is made.
macOS has experimental, non-blocking native CI and no downloadable package. Docker validation
covers a Linux runtime image; no registry publication is implied.

Before publication, accept the exact-tag artifacts and keep this platform list consistent with
what is attached. CI fixtures do not establish model quality, universal compatibility or signing.

## Scope boundaries

- DuckDB, PostgreSQL, MongoDB adapters, MCP, gRPC, scraping, additional model providers,
  automatic RAG, training and distributed mesh remain roadmap work.
- Shell argv/env/stdin configuration and C++ interop are not included. Existing shell blocks
  and shell->exec retain their documented behavior.
- Python returns compatible primitive/list/dictionary values; DataFrames, models and connections
  need explicit conversion/export. No embedded interpreter, persistent session or automatic pip.
- Document/PDF/Office/image/OCR/semantic-memory integrations remain available with their documented
  prerequisites and experimental coverage; this release does not establish full-format conformance.
- Advanced graph policies and richer multi-flow ownership need further specification/acceptance.
- External-process output is buffered. Process isolation is not a security sandbox or RAM quota;
  cooperative cancellation does not guarantee preemption of every native operation.

Report reproducible defects through [GitHub Issues](https://github.com/axon-software-foundation/axon-core/issues).
Use [Discussions](https://github.com/axon-software-foundation/axon-core/discussions) for design and usage questions.
