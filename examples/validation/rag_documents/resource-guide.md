# Explicit intelligence workflows

An embedding declaration configures a service; it does not contact the service. An explicit encode
operation requests vectors. A collection upsert explicitly prepares and embeds document chunks,
then publishes their data atomically. A search explicitly requests a query vector and retrieves evidence.

Context assembly filters and deduplicates candidate evidence locally, preserving source markers and
byte provenance. Invoke a generation agent only after checking whether the evidence packet is ready.
A byte budget is not an exact token count, and supplied evidence does not guarantee a correct answer.
