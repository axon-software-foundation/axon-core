# Axon 0.4.0-beta.1 scope and release gates

Alpha.2 was published from b4a32bb40b189e422a1aa2a7e02f98187e80bc7e after the exact-tag
[CI run](https://github.com/axon-software-foundation/axon-core/actions/runs/46036394835).
This preparation fixes the beta.1 support scope below and sets VERSION to 0.4.0-beta.1.
It does not create a tag or publish beta.1; candidate acceptance is recorded separately.

## Target supported surface

| Area | Included in beta.1 scope | Explicit boundary |
| --- | --- | --- |
| Core language | Documented values/control flow, functions/closures, exact positional arity, canonical relative imports, CLI diagnostics | Default/keyword/variadic parameters and undocumented behavior are not promised. |
| Flows, agents and tasks | Documented calls/chaining, task input/output references, post-delays and catchable failures | Advanced graph policies and richer multi-flow ownership remain experimental. |
| Execution | Cooperative flow/agent/task budgets, inherited cancellation, native parallel snapshots and source-order publication | External side effects are not rolled back; other native services can remain blocking/serialized. |
| HTTP | Documented GET/POST/JSON, verified HTTPS, typed responses, limits and redirect policy | Other HTTP methods, streaming and a generic server framework are not promised. |
| Data | Native SQLite, multiple flow configuration aliases, bound parameters, typed rows, transactions and explicit lifecycle | No DuckDB/PostgreSQL/MongoDB drivers or connection sharing with Python handles. |
| Python | Explicit multiline bindings, compatible nested values, tuple conversion, return/__result__, fresh external processes, imports and tracebacks | No embedded interpreter, persistent sessions, implicit object conversion or automatic package installation. |
| Shell | Existing shell blocks and shell->exec, stdout/stderr/exit_code, inherited process deadlines/cancellation | Configurable argv/env/stdin and cross-platform shell dialect translation are later features. |
| Models | Existing Ollama adapter, real task chaining and model errors, optional model use | Additional providers and model quality/performance are not implied by fixture tests. |
| Distribution | Windows x64 portable and a native Linux x86_64 archive, versioned source/docs/checksums | Linux ABI limits remain; macOS is experimental CI without a downloadable package. |

Advanced shell channels remain on the roadmap; they are not silently represented as implemented.
Do not add new public syntax while stabilizing this scope unless a confirmed blocker requires it.
Documents/PDF/Office/OCR/image/semantic-memory integrations need individual acceptance before being
advertised as beta-supported. Keep them explicitly experimental meanwhile. MCP, gRPC, scraping,
RAG automation, training/mesh and further database drivers are not beta.1 prerequisites.

## Integrated acceptance

examples/validation/beta_acceptance.axon exercises real Axon operations:

1. Two local HTTP requests must rendezvous concurrently; serialized execution fails the fixture.
2. Parameterized SQLite inserts and aggregation produce four records, total 62 and average 15.5.
3. Python receives typed rows, selects top records, computes a compact context, returns a tuple and
   cannot mutate the original Axon list. The context is derived from data, not a model substitute.
4. A tentative insert followed by a constraint failure rolls back; the original count and total remain intact.
5. HTTP 503 is preserved as a non-success response, followed by a healthy request.
6. A real Python exception clears the result, and the next independent process succeeds.
7. Shell produces a structured result and the database is explicitly closed.

Run through tests/run_beta_acceptance.py. It creates a unique working directory with spaces,
a JSON configuration and a loopback HTTP fixture, invokes the actual Axon executable, asserts
expected fixture traffic, and shuts down/removes test resources. There is no LLM fake. CTest
beta.integration runs the standard-library-only case; total CTest entries become 55 (including release.metadata).

Use --ollama for optional real local Ollama/llama3.2 generation from that derived context. The
model receives the compact summary rather than all source records. Review factual accuracy
manually; a nonempty response alone does not establish model correctness. Automated acceptance
prints SKIP for this external-model step when the flag is absent.

## Gates before a beta tag

- [x] Alpha.2 published from its exact accepted tag and artifacts; Windows execution confirmed by the maintainer.
- [ ] Maintainer confirms the supported surface above and the experimental/deferred boundaries.
- [ ] Beta-readiness PR passes all required platform CI, including the new integration case.
- [ ] Native Windows and Linux candidate tests/examples/portable checks pass from clean checkouts.
- [ ] A second Windows machine executes native and SQLite examples without a development toolchain;
      external Python acceptance uses an explicitly installed compatible interpreter.
- [ ] Real Ollama context handoff/task chaining is accepted on the candidate, with errors/recovery
      checked separately from HTTP fixtures. Record runtime/model/OS details.
- [ ] No known release-blocking failure remains in the supported surface; other defects have clear
      issue/status/workaround and do not contradict advertised behavior.
- [ ] Advertised examples and references agree with actual candidate code. Preserve licenses/notices.
- [ ] Beta VERSION/changelog/notes and acceptance PR is merged; tag matches the reviewed clean commit.
- [ ] Exact beta-tag CI artifacts, hashes/manifests/source identity and target-OS extraction pass.

After these gates, publish 0.4.0-beta.1 as a prerelease. Do not relabel an alpha archive or count
alpha CI as evidence for a different beta revision. During beta, prioritize corrections and user
feedback in the frozen surface. An rc/stable transition requires another exact candidate acceptance.

## Evidence and pending work

The initial cross-module case passed locally on Linux against the alpha.2 preparation executable,
without external model generation. Beta.1-specific results are recorded in VALIDATION.md. The optional --ollama path requires maintainer execution with real Ollama/llama3.2.
The integration case adds no new runtime language feature. It makes composition and recovery
observable and executable before choosing the beta release commit.
