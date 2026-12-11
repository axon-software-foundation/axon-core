# Contributing to Axon

English is the canonical documentation language; reports in English or Spanish are welcome.
Read the [community guide](docs/COMMUNITY.md), [roadmap](docs/ROADMAP.md) and [RFC process](rfcs/README.md)
before investing in new syntax, dependencies or architectural changes. Questions and early ideas
belong in Discussions; reproducible bugs and agreed implementation tasks belong in Issues.

## Build and validation

Use CMake 3.20+, a C++17 compiler, Bash and Make/Ninja. Windows uses MSYS2 UCRT64 GCC with Ninja.
Python 3.9+ is required for the complete automated suite. Ollama and Tesseract are optional external integrations.
Unix builds require libcurl development files; TLS fixture tests require OpenSSL development files.
From the source root in Windows Git Bash (adjust the compiler paths if needed):

```bash
export PATH="/c/msys64/ucrt64/bin:$PATH"
export AXON_PYTHON="$(python -c 'import sys; print(sys.executable)' | tr -d '\r')"
cmake -S . -B build-community -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=C:/msys64/ucrt64/bin/g++.exe \
  -DOPENSSL_ROOT_DIR=C:/msys64/ucrt64 \
  -DPython3_EXECUTABLE="$AXON_PYTHON" -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-community --config Debug --parallel 4
ctest --test-dir build-community -C Debug --output-on-failure
```

On Linux (install the C++ toolchain, CMake/Ninja, libcurl/OpenSSL development files and Python first):

```bash
cmake -S . -B build-community -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DPython3_EXECUTABLE=/usr/bin/python3 -DAXON_WARNINGS_AS_ERRORS=ON
cmake --build build-community --config Debug --parallel 4
ctest --test-dir build-community -C Debug --output-on-failure
```

For experimental macOS prerequisites and platform boundaries, see docs/CI.md.

Repeat with Release for execution, synchronization or packaging changes. See
[VALIDATION.md](docs/VALIDATION.md) for evidence and test boundaries. Model integration is a
separate manual check: [ollama_tasks.axon](examples/validation/ollama_tasks.axon).

## Pull requests

1. Use a branch focused on one problem; fork the repository if you do not have write access.
2. Explain the trigger and resulting behavior, with a minimal example where useful.
3. Add relevant regression coverage for runtime bugs and new language behavior. Do not change
   expectations to hide a failure. Test doubles belong in tests, not production implementations.
4. Record commands, results, OS and compiler. Identify services/platforms you could not test.
5. Update public documentation and the changelog when behavior changes.

Preserve full-agent, specific-task and pipeline invocation contracts. Changes to inputs, outputs,
imports and errors need coverage of existing behavior. Passing a mocked-provider test does not
validate live LLM generation.

## Documentation

The README is an introduction; [LANGUAGE.md](docs/LANGUAGE.md) and [MODULES.md](docs/MODULES.md)
are the current reference. Keep claims aligned with code and executable evidence. Clearly label
implemented, experimental, stub and pending behavior. Parser acceptance alone is not implementation.
Every `axon` fence in these three documents must be a complete program preceded by
`<!-- axon-check: run -->` or `<!-- axon-check: check -->`. CTest executes the actual Markdown;
`check` is syntax-only and must state its external requirements. Use assertions for expected results.

## Quality, dependencies and licensing

Keep `AXON_WARNINGS_AS_ERRORS=ON`; fix enabled warnings in Axon code. Do not globally suppress
warnings to hide problems. HNSWlib/stb are external headers; see [BUILD_WARNINGS.md](docs/BUILD_WARNINGS.md).
Explain new dependencies and preserve their licenses, notices and recorded provenance.
Do not commit builds, archives, model weights, secrets, personal data or private test documents.
Use small synthetic fixtures and review the diff.

A maintainer reviews contributions before merging. CI success is necessary but does not prove
all advertised features or platforms. Axon's code is MIT licensed; dependencies retain their own
terms. Disclose any licensing restrictions in your contribution. Follow [SECURITY.md](SECURITY.md)
and [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).



External connectors must follow [the external-service documentation contract](docs/EXTERNAL_SERVICES.md):
identify owner-managed service/client/adapter prerequisites, supported endpoints/connection strings,
authentication/TLS, lifecycle/error semantics and reproducible real acceptance. Never silently bundle
an external service or claim a planned connector is implemented.
