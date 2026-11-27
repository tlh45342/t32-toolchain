# PP-06 — baseline evaluation
Date: 2026-11-13

No production source code was modified during this audit.

## Existing behavior confirmed

- Comments containing reserved words and macro names do not expand or generate code.
- Inactive #if 0 branches are ignored.
- JOIN(X,Y) with XY defined expands to the XY replacement value.
- X/**/Y remains two separate preprocessing tokens, not XY.
- These examples were checked using t32-cc -E; comment, inactive-branch and paste cases also compiled using -S.

## Reproducible gaps

1. Function macro invocation across expansion boundaries:
   ID(FN)(41) produces FN(41) rather than invoking FN(41).
   The -S compile reports an undefined function.
2. Stringification whitespace:
   STR(  hello   world  ) produces a literal retaining leading,
   trailing, and repeated spaces instead of the standard "hello world".
3. The X/**/Y example preprocesses to 1 2 and is correctly rejected
   as an invalid C expression by -S. This is not a preprocessor defect.

## Fixtures

tests/pp06-audit-comment.c
tests/pp06-audit-cross.c
tests/pp06-audit-inactive.c
tests/pp06-audit-paste.c
tests/pp06-audit-separator.c
tests/pp06-audit-string.c

## Proposed PP-06 implementation

1. Correct macro rescanning across replacement/outer token boundaries.
2. Normalize stringification whitespace and escaping.
3. Add token-paste validation, including malformed-token negative tests.
4. Expand PP-06 regression matrix to assert both -E and -S outcomes.
5. Preserve the full 1316-case compiler regression baseline.

Previous PP-05 full regression: 1316/1316 plus 24 preprocessing checks passed.
