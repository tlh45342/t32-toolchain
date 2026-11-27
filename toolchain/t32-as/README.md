# t32-as 0.0.8

The T32 flat-binary assembler. Version 0.0.9 adds T32OBJ v1 relocatable-object output while preserving flat-binary compatibility.

Example:

```asm
.org 0x1000
start:
    movi r0, 42
    halt
```

Build and verify:

```text
make clean
make
make test
make install
```

---

# t32-as

`t32-as` is the assembler for the T32 instruction set and is part of the
Foundry project.

Clone the repository:

```bash
git clone https://github.com/tlh45342/t32-asm.git
```

## Build

```bash
make
make test
make install
```

On Linux and macOS, the default install location is:

```text
~/.local/bin/t32-as
```

Ensure that directory is on your path:

```bash
export PATH="$HOME/.local/bin:$PATH"
echo "$PATH"
```

## Usage

The original positional form remains supported:

```bash
t32-as input.s output.t32
```

The preferred test/toolchain form is:

```bash
t32-as -f bin input.s -o output.bin
```

Long options are also supported:

```bash
t32-as --format bin --output output.bin input.asm
```

Current options:

```text
-f, --format <format>   Output format
-o, --output <file>     Output file
-v, --verbose           Show selected paths and format
    --version           Show version
-h, --help              Show help
```

Current formats:

```text
bin    Flat, directly loadable T32 binary
```

The command-line parser is intentionally ready for a future relocatable object
format:

```text
-f obj
```

but `obj` is not implemented in this release.

## Compatibility

Both of these produce the same flat binary:

```bash
t32-as program.asm program.t32
t32-as -f bin program.asm -o program.t32
```


## Data directives

`.byte` accepts one or more comma-separated values:

```asm
.byte 0x11, 0x22, 0x33, 0x44
.byte 'T', '3', '2', 0
```

Each value must resolve to an integer from 0 through 255. Values outside that range are rejected rather than silently truncated.


## Relocatable objects

```text
t32-as -f obj source.s -o source.o
```

Object mode supports `.section .text`, `.section .data`, `.section .bss`, `.global`, `.extern`, and `.align`. `.org` remains a flat-binary directive and is rejected with `-f obj`.
