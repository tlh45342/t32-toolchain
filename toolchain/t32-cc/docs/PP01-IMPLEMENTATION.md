# PP-01 implementation checkpoint — 2026-11-13

## Implemented

- Added `src/preprocess.h` and `src/preprocess.c` as separate host-side C preprocessor module.
- `t32-cc` driver invokes preprocessing before the lexer and supports `-E` (default `.i` output, or `-o FILE`).
- Quoted, relative `#include`, nested include recursion (depth bound 16), object-like `#define`, and `#undef` implemented.
- `Makefile` links `build/preprocess.o` and provides `make test-preprocess`.
- Added `tests/pp01-main.c`, `tests/pp01-values.h`, `tests/pp01-negative.c`, and `tests/test_preprocess.py`.

## Verified

- `make` built `t32-cc.exe` successfully (compiler warnings remain in preprocess.c).
- `make test-preprocess`: 3/3 PASS (quoted include/object macro, normal assembly compilation, missing-header failure).
- `t32-cc -E tests/pp01-main.c -o build/pp01-main.i` produced `int main(void) { return 42; }`.
- Original compiler baseline before changes: `1316/1316` checks passed.
- Post-change full regression initiated; see `build/pp01-regression.log` for current/completed status. Do not claim full pass until final summary appears.

## Not yet complete

- `#if`, `#ifdef`, `#ifndef`, `#else`, `#endif` (including include guards) are not yet implemented; currently rejected.
- Function-like macros, angle includes, `-I`, `-D`, `#line`, backslash continuation, comment-aware directive parsing, source file/line maps, and robust token rescanning remain future work.
- Current expansion is a deliberately limited first slice, not ISO C preprocessing conformance. The x86 compiler remains unchanged.
- Full executable execution of the 42 probe was not independently verified; `-S` compilation was verified.
- No install or BLACKJACK image rebuild performed.
