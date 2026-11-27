# C-01B — Canonical Type Representation

Status: implemented and unit-tested. This is a representation layer, **not**
the completion of C-01 language parsing or semantic integration.

## Implementation

- `src/types.h` defines stable, nonzero `type_id` handles and a private
  dynamically allocated type table implemented in `src/types.c`.
- Types represent void, char, int, enum, struct, union, pointer, array and
  function. The table owns allocated tags, member names and parameter arrays.
- ABI assumptions are 32-bit int and pointers, 8-bit char; alignments 4/4/1.
- Pointer types can refer to incomplete types; incomplete arrays can be
  represented. Objects requiring layout reject incomplete elements.
- Named struct/union/enum tags can be declared incomplete. Struct/union
  definitions compute member offsets and final aligned sizes. A union's
  members all start at offset zero.
- Invalid, incomplete, duplicate, overflow and direct recursive by-value
  definitions are rejected. A pointer-to-self member is accepted.
- Repeated pointer, array and function construction returns the same type ID
  within one table. Distinct declarator shapes produce distinct IDs.

## Architectural boundary

The type table is linked into `t32-cc` but the legacy parser and code
generator have **not yet been migrated** to use it. This deliberate boundary
keeps existing assembly generation unchanged while the representation is
validated. Stage C-01C introduces lexical scope and separate ordinary/tag
namespaces. Tag lookup here is currently global to one table and is not a
replacement for scoped C tag resolution.

Enum values, typedef bindings, qualifiers, declaration parsing, array-bound
completion, full type compatibility, and recursive indirect aggregates remain
future work. Function types are represented but not callable through this
API. Existing parser limits (including four parameters) are unchanged.

## Tests

`make test-types` runs `tests/test_types.c`: builtins, layout,
canonicalization, arrays, function signatures, incomplete objects,
self-referential pointers, aggregate offsets, union layout, duplicate
members, tag conflicts and by-value recursion.

`make test` now includes this unit test ahead of the established compiler
and preprocessor suites. `make test-c01` continues to record expected
language-feature failures until later C-01 stages make them executable.
