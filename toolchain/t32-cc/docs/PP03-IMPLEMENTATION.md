# T32 C compiler — PP-03 implementation
Date: 2026-11-13

## Implemented

- Function-like macro definitions and invocations: #define NAME(x,y) ...
- Up to 32 named parameters; duplicate parameters rejected.
- Zero-argument macros and a single empty argument for one-parameter macros.
- Nested parentheses and quoted commas in macro argument parsing.
- Ordinary argument prescan and subsequent expansion of substituted results.
- Nested function-like macro expansion, including object macro arguments.
- Stringification (#): uses raw argument text and escapes backslash/quote.
- Token pasting (##): strips whitespace at join, uses raw adjacent arguments,
  then expands the resulting token text.
- Arity diagnostics; #undef frees macro parameters; redefinition resets metadata.
- Macro expansion recursion is bounded and protected by active macro flags.
- No assembly startup shim; C host-side preprocessing module only.

## Verification

- Build using -std=c11 -Wall -Wextra -Wpedantic -O2 succeeded with no warnings.
- make test-preprocess: all PP-01/02/03/04 focused checks passed.
- PP-03 cases:
  - pp03-main.c: TWICE(ANSWER) -> ((21)+(21)), compiled with -S.
  - pp03-paste.c: JOIN(BA,SE) -> BASE -> 42, compiled with -S.
  - pp03-string.c: TEXT(WORD) -> "WORD", not "hello".
  - pp03-empty.c: EMPTY() -> 42, compiled with -S.
  - pp03-invalid.c: wrong argument count rejected.
- Complete 1316-case regression is launched separately:
  build/pp03-regression.log (verify completion before claiming PASS).

## Known limits: not ISO C preprocessor complete

- Multiline #define via backslash-newline is not yet supported.
- No variadic macros, __VA_ARGS__, __VA_OPT__.
- Stringification does not yet normalize internal whitespace per ISO C rules.
- Token pasting does not validate that the result is a single preprocessing token.
- Comment handling is line-local, not full translation-phase tokenization.
- Invocation formed across macro expansion boundaries is not fully rescanned.
- #if evaluation does not expand general macro replacement expressions.
- #line, source location mapping, and complete preprocessing-number rules pending.
- Preprocessor macro handling is bounded by 1024 macros and 32 parameters.

## Files

src/preprocess.c; tests/test_preprocess.py; tests/pp03-main.c;
tests/pp03-paste.c; tests/pp03-string.c; tests/pp03-empty.c;
tests/pp03-invalid.c; docs/PP03-IMPLEMENTATION.md.

No changes to x86-cc, installed compiler, or BLACKJACK disk images.
