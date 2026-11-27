# PP-07 — parser diagnostics mapped to original source

## Implemented
The preprocessor can optionally return an output-line source map through t32_preprocess_mapped (declared in src/preprocess.h). Each entry owns its filename and records the physical source line. The original t32_preprocess interface remains available as a compatibility wrapper.

src/preprocess.c records output-line origins as it emits preprocessed source, including text emitted from nested #include files. Physical line numbering from PP-07's earlier normalization work is retained. src/t32-cc.c passes the map into the parser and resolves the parser error token's flattened output line back to the source filename/line. The map is freed on success and error paths.

## Tests
python tests/test_pp07_parser_locations.py ./t32-cc.exe
- pp07-parser-include.c includes pp07-parser-bad.h: compiler diagnostic must refer to header line 2, not the including file.
- pp07-parser-splice.c: compiler diagnostic must refer to physical line 3, even though the preceding directive uses backslash-newline splicing.

Also run python tests/test_pp07_locations.py ./t32-cc.exe, make test-preprocess, and make test.

## Limitations / follow-up
- The mapping is line-granular. Reported columns refer to the preprocessed line, and may differ from source columns after macro replacement. Do not claim source-accurate columns yet.
- A macro expansion is attributed to its invocation line, not to a nested macro definition stack. Definition/expansion traces need token-level origin tracking.
- #line logical filename/line overrides are not implemented.
- Diagnostics emitted by other compiler stages must be audited separately.
- EOF location may fall back to the top-level path when the parser's line exceeds the map; this is not yet a full EOF source-map solution.
