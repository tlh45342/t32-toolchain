# Preprocessor reuse audit — 2026-11-13

## Source inspected

- `O:/t32/toolchain/t32-cc/src/t32-cc.c`: driver currently lexes raw source directly; no -E/-I/-D options. The compiler's own host-side #includes are not target preprocessing.
- `O:/x86-toolchain/x86-cc/x86-cc.c`: existing preprocessor implementation, including `expand_includes_text` (~line 650), `preprocess_object_macros` (~line 858), preprocessing-token macro expansion/rescan (~line 409), and `-E` (~line 5671).
- `O:/x86-toolchain/x86-cc/tests/preproc_*.c`: dozens of targeted tests for conditionals, include guards, nested macros, token pasting, stringify, variadics, and rescanning.

## Evidence

`x86-cc -E tests/preproc_defined.c -o tests/build/t32-reuse-probe.i` succeeded and emitted `int main() { return 42; }`.

The direct `python tests/run_tests.py` invocation in t32-cc fails at the executable-name prerequisite because it expects an extensionless `t32-cc` path on Windows; use the project's Makefile test target to establish a valid baseline. This is a test-harness invocation issue, not a compiler regression.

## Reuse decisions

| Capability | Evidence | Decision |
| --- | --- | --- |
| Include expansion | x86 `expand_includes_text` | Adapt, not copy blindly |
| Macro definitions and rescanning | x86 `preprocess_object_macros`, token expansion | Extract/adapt |
| Conditionals | x86 preprocessing pass | Adapt and regression-test |
| `-E` | x86 driver | Reuse behavior, integrate in T32 driver |
| Existing tests | x86 preproc test corpus | Port with target-independent expected outputs |
| T32 target header/sysroot | No corresponding driver support verified | Design separately |

## Risks uncovered

1. The x86 include pass maintains its own conditional/macro tracking before the main preprocessor pass. Extracting it unchanged risks duplicating state and diverging on nested conditions.
2. Existing x86 preprocessing uses fixed limits (include depth 16; object macro count 1024; function macro count 256), and source-buffer limits. Make these explicit and test failures.
3. The x86 source also performs typedef and declaration normalization in preprocessing. Keep language-parser work out of the reusable preprocessor interface.
4. File/line mapping and target-specific include search need deliberate contracts.
5. Keep x86 and T32 behavior regression-tested before refactoring shared code.

## Proposed first engineering action

Extract a target-independent preprocessing module with an input/source callback, include search configuration, diagnostics, and output buffer. Integrate into T32 before the lexer; first enable `-E` and quoted includes, then object macros. Retain x86 tests as golden compatibility probes and do not change the x86 compiler until a shared module passes both toolchains' tests.
