# C-01C — Scoped Symbols and C Namespaces

Status: implemented as a standalone, linked symbol subsystem with unit tests.
The legacy parser has **not** been migrated to use it.

## Interface and ownership

`src/symbols.h` and `src/symbols.c` implement a dynamically growing symbol
table. Its root scope is depth zero; `symbols_enter` and `symbols_leave`
push and pop lexical scopes. Names are copied and owned by the table, and
entries are freed when their scope is removed. A root scope cannot be popped.

C ordinary identifiers share one namespace: objects, functions, typedef
names, and enum constants. Tags (struct/union/enum) occupy a separate
namespace. Members are already per-aggregate in the C-01B type table.
The table stores `type_id` handles rather than copying type definitions.

Lookups search the innermost active scope first. Current-scope lookups
permit duplicate detection while allowing legal shadowing of outer names.
Ordinary identifiers may coexist with same-spelled tags.

The API currently rejects all same-scope ordinary and tag redeclarations.
C permits some compatible function and tag redeclarations; compatibility
and merging are deferred until declaration parsing is available. Tag
bindings accept a supplied `type_id`; the global-name `type_tag` helper
from C-01B is **not** sufficient for independent same-spelled tags in
nested scopes. Scoped tag type creation must be added before parser
integration.

## Verification

`make test-symbols` exercises namespace coexistence, duplicate
rejection, typedef shadowing by an object, enum constants, nested scopes,
restoration after popping, and repeated growth/unwind.

`make test` includes `test-symbols`, `test-types`, and the existing
compiler and preprocessor regressions. `make test-c01` continues to
characterize unimplemented source-language features.

## Next stage

C-01D: declaration specifiers and declarator parser, integrating the
canonical type table and scoped symbols into the existing front end.
Handle same-name nested tags and C-compatible redeclarations as part of
that integration. Do not claim actual typedef/enum parsing yet.
