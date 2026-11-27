# C-01 — type system, typedef, enum, union: engineering plan and baseline

Status: characterization completed; feature implementation NOT yet claimed.
Project: O:/t32/toolchain/t32-cc. Baseline version in Makefile: 0.26.3.

## Scope and boundary

C-01 will establish reusable C type identity, declarator parsing, and the
typedef/enum/union language features. It must preserve existing int, char,
pointer, array, struct, function-call and code-generation behavior.

C-02 owns integer promotions and usual arithmetic conversions; C-03 owns
qualifiers, storage duration and linkage; C-04 owns sizeof, casts and aggregate
initializers; C-05 owns function-pointer declarators and indirect calls.
C-01 must *represent* types these stages need without prematurely claiming
their complete semantics.

## Verified source architecture

- src/t32-cc.c has a lexer with generic identifier tokens; keywords are
  recognized contextually by token_is_identifier.
- local_t stores is_pointer/is_char/is_array/is_struct, struct_index,
  array_length, offset and storage_size as independent flags.
- struct_def_t stores named struct layouts in a fixed MAX_STRUCTS=16 table;
  struct_member_t currently represents int/char members with size and offset.
- parse_struct_definition accepts a named, fully defined struct followed
  by ';'; it requires int/char members, rejects empty structs, and aligns
  int to four bytes. This is not general struct declaration syntax.
- parse_function requires int return type and up to four parameters;
  locals begin with int/char/struct and must precede statements.
- parse_external_declaration accepts only a limited extern int function
  prototype. parse_translation_unit dispatches only struct definitions,
  extern declarations, and function definitions.
- There is no general C type graph, typedef symbol table, tag namespace,
  declarator parser, or file-scope object table in these paths.

## Recorded compiler probes

Run: python tests/test_c01_baseline.py ./t32-cc.exe

PASS - struct-basic, struct-pointer (compile-only).
XFAIL - typedef-basic, typedef-struct, enum-basic, union-basic,
struct-pointer-member, struct-nested, typedef-scope, struct-tag-forward,
typedef-pointer.
REJECT - enum-duplicate, struct-duplicate. Note: rejection alone does not
prove semantic duplicate detection, because enum syntax is not supported.
The fixture suite checks compilation (-S), not generated runtime behavior.

## Proposed representation (design, not yet implemented)

Use a stable type_id referencing a compiler-owned type table. Each type
records kind (void, char, int, enum, struct, union, pointer, array,
function), qualifiers, completion state, size and alignment where known.
Pointer has a referent type; array has an element type and bound;
function has return and parameter types; aggregate has member records
with type_id and offset. Named tags reference aggregate/enum definitions.
Do not embed a recursive type structure by value.

Maintain distinct namespaces: ordinary identifiers (variables, functions,
typedef names, enum constants), tags (struct/union/enum), and members
(per-aggregate). Typedef aliases name existing types, not new runtime
storage. Shadowing and scope must be represented explicitly.

The declaration parser should separate:
  declaration-specifiers -> base type and storage/qualifier metadata
  declarator -> identifier and type constructor sequence
  initializer -> separate expression/aggregate path (C-04)
Do not conflate *p[3] with (*p)[3], or typedef names with tags.

A transition layer may retain legacy local_t flags during migration,
but one canonical type_id must ultimately determine storage and
expression typing; avoid maintaining two conflicting sources of truth.

## C-01 implementation increments

1. Add a type table and type_id, with unit tests for size/alignment,
   pointer/array construction, identity, and incomplete types.
2. Add ordinary/tag symbol tables with scope and typedef lookup;
   test shadowing, duplicate declarations and tag coexistence.
3. Parse declaration specifiers and basic declarators; migrate existing
   int/char/struct declarations while preserving emitted assembly.
4. Implement typedef declarations and typedef-name use in locals,
   parameters, return types, and member declarations.
5. Implement enum tags, explicit/implicit enumerator values, constant
   expression evaluation and ordinary-namespace enumerator bindings.
6. Implement union layout (all members at offset zero, size/alignment
   of largest aligned member) and member access; test aliasing carefully.
7. Extend structs to nested aggregates, pointers to incomplete tags,
   forward declarations and self-referential pointer members.
8. Add positive, negative and execution tests, and re-run the full
   compiler suite and darkhttpd probe.

## Required acceptance examples

- typedef int count_t; count_t x; (compile and execute)
- typedef struct Node Node; struct Node { int v; Node *next; };
- enum E { A, B=4, C }; verify 0,4,5 and enum tag lookup
- union U { int i; char c; }; verify offset 0 and alignment/size
- struct Outer { struct Inner inner; }; nested member access
- distinguish int *a[3] from int (*a)[3] (declarator semantics)
- reject duplicate member names, invalid enumerator redeclarations,
  invalid incomplete-object definitions, and invalid typedef uses
- verify cross-function and nested-block scope; verify legal shadowing
- compile, link and execute representative programs in T32 VM
- preserve the existing full regression and PP-07 source diagnostics

## Darkhttpd

First known error is at downstream/darkhttpd/darkhttpd.c:20:
static const char pkgname[] = ...;
This is a C-03 storage/qualifier + C-04 file-scope array/string
initializer issue. C-01 type/declarator infrastructure should enable
that work, but C-01 completion alone need not clear this blocker.

## Risks / design decisions

- ABI: char storage and alignment, 32-bit int and pointer widths must
  remain consistent with T32 runtime and existing struct layout.
- Incomplete struct/union tags must not be allocated as objects.
- Enum underlying representation and overflow rules must be documented.
- Declarator precedence, scope, type compatibility and redeclaration
  are more complex than adding lexer keywords.
- Current 4-argument function limit and restricted return types are
  separate existing constraints; do not silently erase them.
- The compiler's -S acceptance is not proof of correct execution.
- Full ISO C conformance remains C-06 and requires external evidence.

## Completion rule

Do not mark C-01 complete until the relevant XFAIL fixtures become
positive tests with execution evidence and negative tests assert
the *reason* for rejection, not merely a nonzero compiler exit.
