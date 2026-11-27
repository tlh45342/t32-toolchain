# C-01D — Translation-unit type and symbol migration (first stage)

Status: implemented for the compiler's existing supported declarations;
legacy code generation remains authoritative.

## Ownership and lifetime

`translation_unit_t` now owns a `type_table` and `symbol_table`.
They are created at translation-unit parsing and destroyed in
`free_translation_unit`. Existing global legacy struct records remain
until their consumers have migrated.

Each successfully parsed legacy struct definition is also registered
as a canonical tag and completed with canonical member types.
Each legacy parameter and local receives a `canonical_type` ID,
and is registered as an ordinary object in a function scope. Function
definitions are registered at translation-unit scope with canonical
function types constructed from the parameter types. Scope entry and
exit occur at function boundaries.

## Compatibility boundary

The original `local_t` flags, frame offsets, struct definitions and
assembly emitter are unchanged. Canonical types are currently a parallel
semantic representation, not yet the sole authority for storage layout
or expression typing. This is an intentional, reviewable migration step.

In particular, the legacy compiler's struct ABI/layout remains
authoritative, but any discrepancy with canonical layout now causes an error.
Nested block scopes, forward tags, typedef declarations, compatible
extern redeclarations, enum/union parsing and complex source-level
declarators are **not** enabled by this step. A future stage must
reconcile ABI/layout before deleting legacy fields.

## Canonical ABI layout checks

The compiler now verifies that each legacy struct's size and every member
offset agree with the canonical type layout. Every parameter and local
declaration is checked against the canonical type's size, rounded to
the current 32-bit stack-slot convention. Incomplete or oversized
canonical types are rejected instead of entering code generation.
These checks do not yet replace legacy frame allocation; they prevent
silent disagreement while the remaining migration is underway.

The source-level bridge regression now includes char/int locals, fixed
char/int arrays, and padded structs, in addition to function signatures.

## Verification

`make test-c01` preserves the established C-01 characterization.
`tests/test_c01d_bridge.py` compiles actual function sources through
the lexer bridge; `make test` exercises the full compiler suite.
This stage should not be described as completing C-01D migration.
