# T32 C preprocessor roadmap

Status: scoped engineering plan, not an implementation claim.

## Verified baseline

The compiler currently lexes raw C source. Driver supports -S, -c, -o and --blackjack, but not -E, -I, -D or -std. t32-as fails at its first #include. darkhttpd fails on a separate declaration, which may reveal further parser gaps.

## Engineering gates (rough effort points)

| Gate | Points | Acceptance |
| --- | ---: | --- |
| PP-01: Preprocessor module and -E | 3 | Preprocessed source output; ordinary C regression unchanged |
| PP-02: Quoted includes and nesting | 3 | Relative include search, nested files, depth limit, clear missing-file errors |
| PP-03: -I, angle includes and target sysroot | 3 | User/system search paths, no accidental host-header leakage |
| PP-04: Object macros, -D, #undef | 5 | Token-aware substitution, recursion safeguards |
| PP-05: Conditionals | 5 | ifdef/ifndef/if/elif/else/endif, defined, inactive nested branches |
| PP-06: Function macros | 8 | Parameter expansion and documented C99 behavior |
| PP-07: Source diagnostics | 3 | File and line retained across include expansion |
| PP-08: Target C headers | 5 | Core C99 headers audited independently from libc implementations |

## Rules

1. Preserve existing regression suite and independent translation units.
2. Preprocess before parsing; never silently discard unknown directives.
3. Keep host and target headers distinct.
4. Do not depend on host GCC/CPP for normal compilation, preserving self-hosting path.
5. Every gate needs positive and negative tests.

## Next implementation slice

PP-01 and PP-02: implement -E, quoted includes, bounded nesting, and diagnostics. Run existing tests, then retry t32-as and darkhttpd as compatibility probes. Do not combine with libc overhaul.
