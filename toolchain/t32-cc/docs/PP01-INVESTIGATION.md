# PP-01 investigation — 2026-11-13

## Baseline

`make test` in `O:/t32/toolchain/t32-cc` completed: `t32-cc: PASS (1316/1316 cases)`. Log: `build/preprocessor-make-test.log`. No T32 compiler source changed.

`x86-cc -E tests/preproc_defined.c -o tests/build/t32-reuse-probe.i` completed and produced `int main() { return 42; }`.

## Source findings

- T32 `src/t32-cc.c` is 3623 lines; `main` reads raw source then calls `parse_translation_unit`. It has no preprocessor boundary yet.
- T32 `Makefile` builds only `src/t32-cc.c` into `build/t32-cc.o`; a reusable module requires explicit object/build dependency additions.
- x86 `x86-cc.c` has `expand_includes_text` (~650), `preprocess_object_macros` (~858), macro rescan logic (~409), `-I` driver handling (~5590), `-E` (~5671).
- x86 include search order: current header directory for quoted includes, then `-I` paths, then configured default include dir. Recursive expansion has a depth limit of 16.
- x86 macro engine has fixed table capacities (1024 object macros, 256 function macros), with separate include-time macro bookkeeping.
- x86 preprocessing is interwoven with x86-specific typedef/declaration handling; extraction needs careful boundaries.

## Recommended implementation sequence

1. Build `src/preprocess.h` and `src/preprocess.c` with an explicit context, owned source buffer, error return and include path configuration. Avoid global mutable state where practical.
2. Move only the reusable token/macro/include algorithms; leave x86 typedef and declaration normalization in x86 compiler.
3. Add `-E` to T32 driver, preprocess source before `parse_translation_unit`, and support `-o` for `-E` output.
4. Add quoted includes and object macros; test missing headers, recursive include, comments/strings, nested relative paths, and include guards.
5. Run T32 1316-check suite and a curated x86 preprocessing corpus; retry `t32-as` as a probe, not an acceptance criterion.

## Open design decisions

- Decide whether to extract from x86 source into T32 first and later migrate x86, or create a shared `O:/local` library now. Recommendation: extract into T32 first; avoid risking the working x86 compiler until interface stabilizes.
- Decide how source file/line information survives expansion. Recommendation: record source mappings as preprocessing metadata, not by rewriting user code with fake directives.
- Keep target header sysroot resolution separate from the initial quoted-include milestone.

No implementation or installation performed in this investigation.
