# C-01D — Canonical layout ownership

The C-01D migration now uses the canonical type engine to assign
struct member offsets, struct sizes, and stack storage sizes for
parameters and locals. The legacy parser no longer independently
calculates struct member offsets or array byte sizes.

The remaining legacy `struct_def_t` and `local_t` fields carry
layout values produced by canonical types for existing expression
code generation. They are compatibility projections, not a second
layout algorithm.

The existing T32 stack convention still rounds local storage to
4-byte slots. The canonical type engine calculates the unrounded
object size. Frame offsets continue to be assigned in the legacy
function parser, using canonical storage sizes.

## Still outstanding

This is not a complete removal of the legacy declaration engine:
the parser still handles restricted declaration syntax, legacy flags
still drive expression code generation, and scoped typedefs, forward
tags, unions and enums are not yet accepted in source code. A safe
full deletion requires replacing these consumers with canonical
type queries and testing actual code generation.

## Regression

`make test-c01`, `tests/test_c01d_bridge.py`, and `make test`
verify existing supported declarations and reject known unsupported
constructs. The C-01 expected failures remain tracked, not silently
marked supported.
