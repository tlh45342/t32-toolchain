# t32-as 0.0.10

- Raised source-line and object-relocation ceilings to 32768 for larger generated C translation units.
- Added `-f obj` and the T32OBJ v1 relocatable-object writer.
- Added `.section .text`, `.section .data`, and `.section .bss`.
- Added `.global`, `.extern`, and `.align` in object mode.
- Added symbol and relocation tables.
- Added `R_T32_ABS32`, `R_T32_TARGET32`, and `R_T32_ADDR32` records.
- Preserved the existing `-f bin` path and all `.byte` list behavior.
- Added object-format regression tests.
