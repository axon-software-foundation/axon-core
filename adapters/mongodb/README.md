# Axon MongoDB adapter

Independent executable, version 0.3.0, for the axon.db/1 protocol. It uses separately installed
OpenSSL-backed MongoDB C driver >=2.5,<3 (libmongoc/libbson). Schannel is rejected to avoid
CA-file settings modifying operating-system trust. Windows uses a separately built SDK with
distinct library basenames; the complete instructions are in the linked contract. The base Axon project does not find, compile, link or
package that SDK, executable or database server. See https://github.com/axon-software-foundation/axon-core/blob/main/docs/MONGODB.md for the supported
surface, deployment responsibilities, configuration, limits and acceptance commands.

The operator must install and manage the MongoDB service. The adapter is not mongod or mongosh.
It is started by Axon as a supervised private child process, not installed as a service.
The client SDK and its runtime dependencies are external build/runtime prerequisites.

This component supports explicit multi-document transactions on replica sets. It never replays
application statements; libmongoc can retry a transaction commit/abort command once as specified.
Collection-level bulk writes support six models with indexed partial results and checked budgets.
Change streams, GridFS and server-side code execution remain unsupported. A transaction belongs to its opening branch; failed operations require rollback and uncertain
commit outcomes require close/reconciliation. A client session serializes calls;
independent connections can overlap. Cancellation is cooperative between native client calls;
a blocked call may cause Axon to terminate the worker after its existing cancellation grace,
invalidating all connections that worker owns. Write outcomes can be unknown; do not replay.

Build this directory separately, with an installed client SDK on CMAKE_PREFIX_PATH:

    cmake -S adapters/mongodb -B build-mongodb-adapter -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DAXON_WARNINGS_AS_ERRORS=ON
    cmake --build build-mongodb-adapter --config Release --parallel 4
    ctest --test-dir build-mongodb-adapter -C Release --output-on-failure
    cmake --build build-mongodb-adapter --config Release --target adapter_portable

Native package extraction is validated on the build host. Windows package runtime dependencies
must come from the installed UCRT64 client/toolchain and keep their license notices; never copy
server binaries into the adapter or the core archive. Linux requires the matching external SDK
shared libraries at runtime. See docs/MONGODB.md for the complete platform-specific instructions.

See [complete SDK/adapter/core builds and transaction acceptance](../../docs/MONGODB_TRANSACTIONS.md).

See [bulk results, recovery and complete builds](../../docs/MONGODB_BULK.md).
