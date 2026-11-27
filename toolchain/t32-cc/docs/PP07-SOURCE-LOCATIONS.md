# PP-07 — physical source-location diagnostics (first increment)

## Implemented
The source normalizer in src/preprocess.c now builds a logical-to-physical
line map. Backslash-newline splicing advances the physical line counter
without creating a new logical line. Normal newlines create map entries.
Comment normalization retains newlines. The preprocessor uses the map
when reporting unsupported #if expressions, missing includes, unsupported
directives, and generic preprocessing failures.

Included files maintain their own mapping: diagnostics for a malformed
header refer to the header's path and physical line. The including source
may also report its include-site line as the propagation context.

## Regression
Run: python tests/test_pp07_locations.py ./t32-cc.exe

- pp07-splice-error.c: invalid #if on physical line 3
- pp07-comment-error.c: invalid #if on physical line 4
- pp07-include-error.c + pp07-include-bad.h: invalid #if on header line 2

All three PP-07 checks and 28 existing preprocessing checks passed.

## Not yet implemented
- Parser/lexer diagnostics after preprocessing still refer to the flattened
  output and the top-level source path; a per-output-span source map and
  parser integration are required.
- Macro expansion origin/definition tracing.
- #line directive and logical filename remapping.
- Column-accurate diagnostics across expansions.
- Precise physical locations for unterminated literals/comments detected
  during normalization.

This is the first PP-07 increment, not a claim of complete source-location
tracking. A full compiler regression is also required before completion.
