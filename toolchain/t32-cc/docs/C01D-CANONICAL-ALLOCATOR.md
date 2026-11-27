# C-01D — Canonical stack allocation transition

The compiler's existing local declaration path now obtains each local
or parameter's stack storage size from `type_layout` of its canonical
`type_id`. The 32-bit stack-slot rounding remains the established T32
calling convention. This is an incremental authority transfer, not
removal of the old front end.

## Safety and current limitations

The legacy parser still recognizes declarations, populates legacy flags,
and calculates offsets. Struct member layout is still initially computed
by the legacy parser and checked against canonical member offsets.
The canonical declarator parser is not yet authoritative for source-level
syntax. Legacy flags still drive expression code generation. Removing
them now would break supported C programs.

The C-01D bridge tests and C-01 characterization must pass, followed
by the full compiler regression suite, before this stage is committed.

## Completion criteria for retiring the legacy model

- Parse declarations with the canonical declarator parser, including
  typedefs, nested declarators, and scoped tags.
- Replace legacy struct and local type flags in expression typing and
  code generation with canonical `type_id` queries.
- Use canonical type layout for aggregate member offsets and frame layout.
- Exercise actual assembly and execution for supported declarations,
  including arrays, struct pointers, and function calls.
- Remove duplicate representations only when those tests pass.
