# Dictionary key presence

Implemented in unreleased source. Published beta.1 binaries do not include this addition.

## Contract

`dict->has(document, key)` requires exactly two arguments: an Axon dictionary and a string.
It returns a bool: true only if that exact key exists. The value is never tested for truthiness.
Null, false, zero, empty strings/lists/dictionaries and bytes are ordinary present values.
An empty dictionary has no keys. Empty, Unicode and embedded-NUL string keys use their full
string length; keys are case-sensitive. Numeric/bool/null keys are not coerced to strings.

The operation does not mutate a dictionary or insert a missing key. Existing indexing is
unchanged: `record["missing"]` returns null, as does `record["present_null"]` when that field
contains null. Use has first when that distinction matters.

Keys containing dots are literal keys, not paths. To check a nested field, pass the nested
dictionary explicitly. For optional/heterogeneous input, validate its type with `typeof` before
calling has. It does not enumerate keys, perform schema validation or interpret BSON wrappers.
Native module arguments retain ordinary source-order evaluation exactly once, even if argument
validation subsequently fails; argument-expression side effects are not rolled back.

`dict` is not a new lexer keyword: variables, parameters and functions can still use that
identifier. `dict->` now selects the native dictionary module, just like `json->`.
Applications using an agent named dict with arrow calls must rename that agent to avoid the
new module namespace. Direct dictionary indexing, SQL modules and interop conversions are unchanged.
Functions currently use an internal dictionary representation; this API does not promise a
stable reflection contract for those internal fields.

## Catchable errors

| Invalid call | Diagnostic |
| --- | --- |
| Missing/extra arguments | `DictError: dict->has: expected exactly 2 arguments` |
| Non-dictionary first argument | `DictError: dict->has: first argument must be a dictionary` |
| Non-string second argument | `DictError: dict->has: key must be a string` |
| Unknown dict function | `DictError: dict->NAME: unknown function` |

Validation order: function name, argument count, first argument type, key type.
After catching an error, later valid lookups remain usable. An uncaught error follows the
existing CLI runtime-error path with exit code 1. Lookup works on each parallel branch's
existing value snapshot; it introduces no cross-branch mutation or shared mutable container.

## Executable examples and acceptance

The [MODULES.md](MODULES.md#dictionary-key-presence) example is executed by `docs.examples`.
The full [dictionary_presence.axon](../examples/validation/dictionary_presence.axon) example has
nine asserted groups: missing/null, false-like values, exact keys and nesting, nonmutation,
argument errors, evaluation order, JSON structures, parallel recovery and ordinary identifiers.
It runs directly with `axon run examples/validation/dictionary_presence.axon`, without services.
CTest executes it from a separate working directory and also checks an uncaught-error case.

This generic operation is useful for API/JSON data today and prepares the missing/null
boundary in [the non-relational proposal](proposals/NONRELATIONAL_DATA.md).
It does not add MongoDB connectivity, BSON conversion or new data types.
