# T32 C compiler — PP-02 and PP-04 checkpoint
Date: 2026-11-13

## Implemented and verified

- PP-02: #if, #ifdef, #ifndef, #elif, #else, #endif.
- Nested conditional state, including suppression of inactive #include and #define.
- Conventional include guards, including repeated inclusion of the same header.
- #if: defined(X), defined X, integer constants, numeric object macros,
  !, unary +/- , *, /, %, +, -, comparisons, ==, !=, &&, || and parentheses.
- Diagnostics for unterminated and misplaced conditional directives.
- PP-04: -I DIR / -IDIR, -D NAME[=VALUE] / -DNAME[=VALUE],
  -U NAME / -UNAME, quoted and angle-bracket includes.
- Quoted includes search the including file's directory first, then -I dirs.
  Angle includes search -I dirs. No host-system headers are injected.
- PP-01's -E output, object macros and -S compilation remain operational.
- The preprocessor is a separate host-side C module, not a start.s shim.
- Build: gcc -std=c11 -Wall -Wextra -Wpedantic -O2; no warnings on final build.

## Regression evidence

- After the initial PP-02/PP-04 implementation, full make test:
  t32-cc: PASS (1316/1316 cases), plus focused preprocessor checks.
  Log: build/pp02-pp04-regression.log.
- Following the final #if arithmetic extension and removal of unused reader:
  make and make test-preprocess succeeded.
  Log: build/pp02-build-final.log; focused test results in terminal.
- New test fixtures: tests/pp02-config.h, pp02-main.c, pp02-bad.c,
  pp02-arithmetic.c, pp04-values.h, pp04-main.c.
- Automated tests: tests/test_preprocess.py, integrated with make test.

## Deliberate limitations / next sprint PP-03

This is NOT a fully ISO C conforming preprocessor. Function-like macros,
macro argument parsing, # stringification, ## token pasting, backslash line
continuation, full comment removal, #line, complete integer constant-expression
operators, macro expansion inside include operands, and source line maps
remain unimplemented. Numeric #if macro evaluation currently recognizes
single integer replacement tokens; compound macro replacement expressions
need expansion before evaluation. -U is applied after all command-line -D
options, rather than preserving interleaved option ordering.

We should address these before calling the preprocessing subsystem complete.

## No changes to other repositories

No x86-cc modifications, toolchain installation, or BLACKJACK image rebuild.
