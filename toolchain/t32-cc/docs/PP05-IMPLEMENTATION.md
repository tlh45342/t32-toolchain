# PP-05 preprocessing correctness — checkpoint
Date: 2026-11-13

## Audit

PP-01/02/03/04 already handled:
- Single-line quoted strings and character literals during macro expansion.
- Single-line comments in expansion.
- Include recursion and per-file preprocessing error diagnostics.
- Nested macro calls and basic stringification/token pasting.

The missing piece was an input normalization phase. Previously, directives
were processed one physical line at a time and comments were not removed
before directive interpretation.

## Changes

src/preprocess.c:
- Added normalize_source() before directive processing.
- Backslash-LF and backslash-CRLF splice logical lines, including multiline
  function-like macro definitions.
- CRLF is normalized to LF.
- Block comments across lines and line comments are replaced by whitespace
  or removed while preserving intervening newlines.
- Comment-looking sequences in quoted strings and characters are retained.
- Unterminated block comments and unterminated literals fail preprocessing.
- Existing PP-01 through PP-04 handling remains in place.

tests/test_preprocess.py:
- Multiline function macro expansion and -S compile.
- Multi-line block comments, inline block comments, line comments.
- String literals containing comment delimiters.
- Unterminated block comment negative test.
- Existing PP-01 through PP-04 tests rerun successfully.

## Known limitations / remaining PP-05 work

- The splice phase removes physical newlines. Diagnostic line numbers after
  spliced lines are logical, not physical; source-location maps are needed.
- Compiler parser diagnostics do not yet carry original include-file location.
- #line and source-file markers are not implemented.
- Macro stringification whitespace normalization and full rescanning remain
  limited as documented in PP03-IMPLEMENTATION.md.
- Block-comment newlines are retained as separate logical lines; comments
  inside preprocessor directive lines spanning newlines need further work.
- No full preprocessing-token validation or variadic macros.

## Validation

- Host compiler: gcc -std=c11 -Wall -Wextra -Wpedantic -O2.
- make test-preprocess passed all 24 PP-01..PP-05 checks.
- Full make test log: build/pp05-regression.log. Verify the final result
  before claiming 1316/1316 passed on this revision.

No BLACKJACK image or other compiler installation was changed.
