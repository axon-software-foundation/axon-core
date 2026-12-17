# Linux builds with Docker

Requires Docker using Linux containers; Compose commands require Compose v2. Windows may use
Docker Desktop's Linux/WSL2 backend. This path does not build Windows or macOS binaries.
No registry image is published by the workflow.

## Build and test mounted source

From the repository root:

```bash
docker compose run --build --rm build
docker compose run --rm test
```

Builds use the `axon-linux-build` Docker volume rather than Windows build-alpha. Do not mix CMake
caches across platforms or run build/test simultaneously on the same volume. Compiler/test failures
return nonzero. Open a development shell with `docker compose run --build --rm shell`.

## Build the tested runtime image

```bash
docker build --target runtime -t axon:dev .
docker run --rm axon:dev version
docker run --rm axon:dev test
docker run --rm axon:dev run /opt/axon/share/axon/examples/validation/tasks.axon
```

The build stage runs version consistency, CTest and native archive/extracted-package checks.
Runtime includes the CLI, both suites, system libraries, examples, documents and notices. It runs as
a non-root user without compiler/source, Ollama, models or Tesseract. Provider examples need an accessible
service supported by the current adapter; container localhost is not host localhost.

Mount only the necessary directory, preferably read-only. PowerShell:

```powershell
docker run --rm --mount "type=bind,source=$($PWD.Path),target=/work,readonly" axon:dev run /work/examples/validation/tasks.axon
```

Git Bash, avoiding automatic conversion of container paths:

```bash
MSYS_NO_PATHCONV=1 docker run --rm --mount "type=bind,source=$(pwd -W),target=/work,readonly" axon:dev run /work/examples/validation/tasks.axon
```

Linux:

```bash
docker run --rm --mount "type=bind,source=$PWD,target=/work,readonly" axon:dev run /work/examples/validation/tasks.axon
```

Read-only mounts do not make hostile scripts safe. See [SECURITY.md](SECURITY.md).

## Export the native archive

With BuildKit/buildx local output:

```bash
docker build --target artifacts --output type=local,dest=dist-docker .
```

The `.tar.gz` and `.sha256` target the build's Linux architecture/system libraries. They do not
establish cross-distribution compatibility or a multi-architecture image.

The Linux Docker CI job passed at baseline `7a1537f`, including runtime version/suites/task execution.
That job does not exercise all Compose bind-mount examples; those remain environment-specific commands.
Both Ubuntu 24.04 stages use the Docker Official Image from Amazon ECR Public, pinned to the
multi-platform index digest recorded in Dockerfile. The default build does not contact Docker Hub
for this base image and needs neither a Docker Hub nor an AWS account. OS package repositories and
fetched build dependencies still have their own update policies; bit-for-bit reproducibility is not claimed.

The build stage installs libcurl/OpenSSL development packages for public HTTP and controlled TLS
fixtures. The runtime stage installs system libcurl and CA certificates; test keys and fixture
executables are not copied into the image.

## External Python

The build/test stage installs Python 3 for interop acceptance. The final runtime image keeps Python
optional and does not include it or ML packages. Extend that image with an interpreter/environment
when Python blocks are needed, then set AXON_PYTHON to its executable. Native Axon/SQLite execution
remains independent. Python processes retain the container's permissions; interop is not a sandbox.

## Public base-image access and CI

The Linux Docker job uses a job-local empty Docker configuration under runner.temp. This avoids
inheriting registry credentials or credential helpers from the runner. It does not alter the
operator's Docker configuration. Both build and runtime stages use the same AXON_UBUNTU_IMAGE
argument; runtime remains non-root and all original tests still run.

A 401 while resolving a base image is a registry authentication failure before Axon compilation,
not a C++ test failure. No authentication bypass, TLS relaxation, skipped test or publish permission
is added. The ECR image reference is a public distribution of the Docker Official Ubuntu image:
https://gallery.ecr.aws/docker/library/ubuntu

For a trusted internal mirror, select the base explicitly for all Ubuntu stages:

```bash
docker build --build-arg AXON_UBUNTU_IMAGE=your-trusted-registry/ubuntu:24.04 --target runtime -t axon:dev .
```

An override changes the base identity and needs its own compatibility/security validation. The
base digest can be refreshed deliberately by reviewing the registry's Ubuntu 24.04 index and
supported platforms, updating Dockerfile and running the complete Docker build and non-root smoke
commands above. Do not add private credentials to build arguments or the source tree.

## Windows source copied into Linux containers

Python raw blocks may retain CRLF bytes when Docker copies a Windows checkout. Axon normalizes
Python physical newlines before dedent; escaped string characters remain unchanged. The
`python.line_endings` CTest exercises LF/CRLF copies with real Python, including the four original
Docker failures. Do not disable Python tests or change every local file manually as a workaround.
See [PYTHON_INTEROP.md](docs/PYTHON_INTEROP.md).

Run smoke commands only after the image build succeeds. A subsequent pull-access-denied error for
axon-ci:local after a failed build means the local image was never created, not that registry login
would repair the compilation/tests. From Git Bash:

```bash
docker build --target runtime --tag axon-ci:local . \
&& docker run --rm axon-ci:local version \
&& docker run --rm axon-ci:local test \
&& MSYS_NO_PATHCONV=1 docker run --rm axon-ci:local run /opt/axon/share/axon/examples/validation/tasks.axon
```
