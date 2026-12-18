# Axon external data services

Axon connects to external DuckDB, PostgreSQL and MongoDB through independent adapters.
The user installs and operates each service and its matching adapter. The Axon core does not bundle
a database server or those adapter executables. SQLite is the embedded local SQL engine.

Production PostgreSQL connections should verify the server identity using a trusted CA and the
appropriate TLS configuration. Keep passwords in explicit environment references rather than
hardcoding secrets into source files. The adapter and the server have separate lifecycles.
