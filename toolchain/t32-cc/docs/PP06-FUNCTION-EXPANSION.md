# PP-06 — macro function expansion across token boundaries

The preprocessor previously expanded replacement text in isolation from the
remaining input stream. This caused valid expressions such as ID(FN)(41) and
ALIAS(41) to leave FN(41) unexpanded.

## Fix

In src/preprocess.c, when a function-like or object-like macro's replacement
ends in an identifier and the remaining input begins with a parenthesized
invocation (allowing whitespace), the replacement and invocation are combined
for a recursive expansion pass. The originating macro remains marked active
during the pass to avoid immediate recursive self-expansion.

## Regression fixtures

- tests/pp06-audit-cross.c: ID(FN)(41) -> ((41)+1)
- tests/pp06-audit-object-cross.c: ALIAS(41) -> ((41)+1)
- tests/test_preprocess.py: both fixtures checked with -E and -S.

## Boundaries

This is a targeted fix for a demonstrated token-boundary issue, not a complete
ISO C preprocessing-token/hideset engine. More complicated chained aliases,
token pasting, and rescanning must be audited separately.

The PP-06 full compiler regression is logged at build/pp06-regression.log.
Verify its final result before claiming all tests pass.
