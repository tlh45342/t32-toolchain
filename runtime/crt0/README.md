# T32 crt0 0.0.2

`crt0.o` is the default startup object for normal T32 C applications.

The current flat-application ABI is intentionally small:

```text
Stage3 CALL 0x00040000
        -> _start (crt0.o)
        -> main()
        -> r0 contains main result
        -> RET
        -> Stage3 loader
```

`t32-cc` links `crt0.o` first at the fixed application origin `0x00040000`
unless `-nostartfiles` or `-nostdlib` is supplied.

## Build and install

```text
make
make test
make install
```

The repository-local object is `build/crt0.o`. Installation places it under
`$HOME/.local/lib/t32/crt0.o` (or `%USERPROFILE%\.local\lib\t32\crt0.o` on
Windows).

## Current scope

crt0 deliberately does not initialize `.bss`, copy `.data`, construct
`argc`/`argv`, or invoke an SVC exit service yet. The Stage3 loader provides
the active stack and calls the application. A future SVC application-exit ABI
can replace the current return-to-loader contract without changing `main()`.
