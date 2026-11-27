# t32-ld Versions

## 0.0.2

- Added T32AR v1 archive input support.
- Added selective archive-member extraction through the archive symbol index.
- Added repeated extraction for dependency chains within one archive.
- Preserved left-to-right input processing.
- Added archive-member names to link-map input reporting.
- Added archive validation and corrupt-archive diagnostics.
- Expanded validation from 10 to 16 cases.

## 0.0.1

- Initial T32OBJ v1 static linker.
- Direct object linking.
- Section placement, symbols, relocations, flat binary, and map output.
