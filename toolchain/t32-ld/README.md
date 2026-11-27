# t32-ld 0.0.2

Static linker for T32OBJ v1 object files and T32AR v1 static archives.

## Direct object linking

```text
t32-ld main.o strlen.o -o program.bin
t32-ld -Ttext 0x1000 main.o strlen.o -Map program.map -o program.bin
```

## Archive linking

```text
t32-ld main.o libt32.a -o program.bin
t32-ld main.o libt32.a -Map program.map -o program.bin
```

Inputs are processed from left to right.

Direct object files are always included. Archive members are extracted only
when they define a currently unresolved global symbol. Newly extracted members
may introduce additional unresolved symbols, causing more members from the
same archive to be selected.

This means:

```text
main.o needs strlen
        ↓
extract strlen.o from libt32.a
        ↓
do not extract unrelated members
```

## Options

```text
-o FILE
-Ttext ADDRESS
-Tdata ADDRESS
-Map FILE
-e SYMBOL
--version
--help
```

## Supported behavior

- places `.text`, `.data`, and `.bss`;
- resolves local and global symbols;
- rejects duplicate and undefined globals;
- applies `R_T32_ABS32`, `R_T32_TARGET32`, and `R_T32_ADDR32`;
- reads T32AR v1 symbol indexes;
- selectively extracts archive members;
- follows dependency chains within one archive;
- emits a flat binary;
- optionally emits a human-readable map file;
- records extracted archive members in the map input list.

## Current boundary

Version 0.0.2 accepts archive paths directly:

```text
t32-ld main.o libt32.a -o program.bin
```

`-L` and `-l` search options, linker scripts, weak symbols, section garbage
collection, and dynamic linking remain deferred.
