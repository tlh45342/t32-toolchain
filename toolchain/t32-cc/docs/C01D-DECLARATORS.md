# C-01D — Declaration Specifier and Declarator Parser

Status: **parser module implemented and tested; compiler-front-end migration pending**.

## Implementation

`src/declarators.h` and `src/declarators.c` implement a token-independent
declaration parser consuming a token sequence supplied by a caller. It
resolves builtin int/char/void specifiers, scoped typedef names and
struct/union/enum tags through the C-01B/C-01C interfaces.

It supports pointer declarators, parentheses, fixed and incomplete arrays,
function parameter type lists, and optional parameter names. The
declarator constructor order distinguishes `int *a[3]` (array of pointers)
from `int (*a)[3]` (pointer to array), and function pointers from
ordinary function declarations.

The module returns a canonical `type_id`, declarator name, and consumed
token count. Unsupported syntax returns a status rather than emitting code.

## Verification

`make test-declarators` validates primitive types, pointer/array
precedence, function types, function pointers, typedef lookup and shadowing,
struct tag lookup, incomplete arrays, and zero-length array rejection.
`make test` includes this suite along with the existing compiler tests.

## Integration boundary

The existing `src/t32-cc.c` parser still handles its original restricted
function, parameter, local, and struct declaration paths. Its lexer has
not yet been adapted to supply `decl_token` sequences, and its local
variable representation has not yet been migrated to canonical `type_id`.
Consequently **new declaration syntax is not yet accepted by t32-cc on
source files**. The C-01 baseline XFAILs are expected to remain.

Next work is a controlled front-end integration: lexer adapter, migration
of existing declarations, scoped tag identity, compatible redeclarations,
and execution-level regression tests. Initializer handling remains C-04.
Qualifiers/storage classes remain C-03. Full C declarator grammar and
semantic compatibility are not yet claimed.
