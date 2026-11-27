# T32 C compiler standards and maturity study

Date: 2026-11-13. Scope: `O:/t32/toolchain/t32-cc`, BLACKJACK/T32 target.

## Executive assessment

`t32-cc` is a functional, native-code-generating, freestanding-oriented **C subset compiler**, not a conforming C90, C99, C11, C17 or C23 implementation. It has a working assembler/object/linker path and many execution tests. Its primary constraints are language breadth, preprocessing completeness, type system and diagnostics, rather than basic ability to generate T32 machine code.

Do not report a percentage of ISO C compliance based on internal tests. ISO conformance is not a simple count of grammar features, and this project has not passed a recognized external C conformance suite.

## Applicable standards

- **ISO/IEC 9899:1990 (C90/C89)**: useful historical baseline; requires far more than `int`, control flow and functions.
- **ISO/IEC 9899:1999 (C99)**: practical medium-term language target; adds `stdint.h`, `stdbool.h`, mixed declarations/statements, designated initializers, variadic macros, etc.
- **ISO/IEC 9899:2011 (C11)**, **2018 (C17)**, **2024 (C23)**: later language editions; no current conformance claim.
- **ISO/IEC 9945 (POSIX)**: OS/API contract, separate from ISO C language and C library.
- A **freestanding** C implementation has different library and startup requirements than a **hosted** implementation; do not mistake missing POSIX facilities for a C syntax defect.

## Verified implementation evidence

- Lexer recognizes identifiers, integer and string literals, parentheses/braces/brackets, arithmetic `+ - * / %`, comparisons, assignment, address/dereference, dot and arrow.
- Parser and execution regression cases cover functions, recursion, multiple arguments, local variables, `if/else`, `for`, `while`, `break`, `continue`, arrays, pointers, basic structs and calls.
- Toolchain supports `-S`, `-c`, linking, and BLACKJACK-specific output. Host-side `make test` baseline before PP-01: 1316/1316 checks.
- PP-01 adds separate `src/preprocess.c` and `.h`, `-E`, quoted relative includes, object-like `#define` and `#undef`. Three focused smoke checks passed.
- Post-PP-01 full regression originally reached 1315/1316, with only an existing diagnostic wording expectation (`cannot open`) failing; the wording was restored and PP-01 smoke checks passed. Full 1316 rerun is still required before a clean post-change result can be claimed.

## Capability maturity matrix

| Area | Current evidence | Status |
| --- | --- | --- |
| Integer arithmetic and comparisons | Parser/codegen + execution tests | Working subset |
| Branches and loops | if/else, for, while, break, continue tests | Working subset |
| Functions and calls | Arguments, recursion, return tests | Working subset |
| Pointers and arrays | Arithmetic, indexing, loads/stores tests | Working subset |
| Structs | Named structs, dot/arrow, member access tests | Partial |
| Preprocessing | -E, quoted includes, object macros | Early partial |
| Complete C90 preprocessing | Conditionals, function macros, stringification, token pasting not yet available | Missing/partial |
| Complete scalar/type system | No evidence of full long/short/unsigned/float/double/enum/union/typedef/qualifier semantics | Unverified or missing |
| Complete declarations and initializers | Existing cases cover only a subset | Partial |
| C99/C11 language additions | No standards-mode conformance suite | Not established |
| Standard library | Separate target runtime/libc work; not audited comprehensively here | Requires separate audit |
| POSIX/UNIX APIs | BLACKJACK kernel/libc separate | Requires separate audit |
| External standards conformance | No validated ISO C conformance suite result | Not established |

## Engineering maturity scale (project-defined, NOT an ISO score)

0: parses a few examples; 1: compiles expressions/functions; 2: usable structured-programming subset; 3: broad C90 language and preprocessing; 4: credible C99 implementation with library and external tests; 5: demonstrated standards conformance.

**Current assessment: Level 2, moving toward Level 3.** This is a qualitative engineering estimate, not `40% of C99`, an ISO grade, or a certification. The preprocessor is an important Level-3 gate; full type/declaration coverage is another.

## Recommended next evidence gates

1. Re-run the complete 1316-check T32 regression after restoring missing-file diagnostic text.
2. Complete preprocessor conditionals/include guards, then function-like macros, `-I` and `-D`; import targeted x86 preprocessor regression cases.
3. Create an explicit language feature matrix, with one compile+execute or expected-reject test per entry.
4. Probe ISO C90/C99 constructs independently: `typedef`, `enum`, `union`, integer promotions, unsigned semantics, storage classes, linkage, qualifiers, `sizeof`, casts, initialization, varargs, floating point.
5. Audit target libc headers/functions and BLACKJACK POSIX syscalls as separate contracts.
6. Only after the gaps narrow, run an external C conformance suite and report results with compiler flags and target details.

## Important interpretation

1316 passing internal checks means the features the suite covers behave as expected; it is not a denominator for C standard completeness. An entire missing language feature may have zero tests. A compiler can be stable and useful without being ISO-conforming, and this is the accurate description of `t32-cc` today.
