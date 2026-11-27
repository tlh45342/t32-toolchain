# C-01D bridge 1 — Canonical function-signature validation

The existing `t32-cc.c` front end now invokes the C-01D declarator
parser on **real source tokens** for supported legacy function signatures.

## Design

At the beginning of `parse_function`, a lookahead copy of the existing
lexer collects a bounded sequence of tokens through the matching function
parameter closing parenthesis. Identifiers are copied into owned temporary
spelling buffers. Tokens are mapped to `decl_token` and passed to
`decl_parse`, using fresh canonical type and symbol tables. The
result must be a function type. This does not advance the real parser.

The existing parser continues to construct the AST, manage locals and
generate assembly. Struct parameters are deliberately left to the legacy
path because scoped tag-to-type mapping has not yet been migrated. Other
unsupported signature shapes also remain on the legacy path.

This is **a live lexer-to-declarator integration and validation bridge**,
not full adoption of the new type model. In particular it does not yet
enable typedefs, enum/union declarations, complex declarators in actual
source files, or new code-generation capabilities.

## Regression

`tests/test_c01d_bridge.py` compiles actual C sources to assembly,
covering `main(void)`, two int parameters, empty parameter lists, and
a legacy struct-pointer parameter. It runs under `make test`.
The C-01 characterization suite must retain its expected failures.

## Remaining migration

1. Create a translation-unit-owned canonical type table and symbol table.
2. Map scoped tags and compatible redeclarations to canonical types.
3. Replace the legacy local/parameter declaration paths, with tests that
   check generated code and runtime behavior rather than parsing alone.
4. Expand source-level acceptance of typedefs, enums, unions, nested
   declarators and forward tags in separately tested steps.
