# T32 toolchain

Standalone compiler, assembler, linker, archive manager, symbol inspector and target runtime. Migrated from T32 commit 394e5165ec08cf268ee904bbfb029f8a61ef83d2.

## What is T32?

[T32](https://github.com/tlh45342/t32) is a small, understandable 32-bit computer architecture and software platform built from the instruction set upward. It brings together a custom instruction set, virtual machine, firmware, storage, runtime libraries and the Blackjack operating environment.

The project favors clarity over cleverness, explicit interfaces between layers and executable validation. The standalone T32 toolchain provides the development tools needed to turn assembly and C source into executable T32 programs. Its C compiler and target runtime are under active development.

## Downloads

Prebuilt Windows and Linux toolchain packages are available from the [T32 Toolchain Releases](https://github.com/tlh45342/t32-toolchain/releases) page. Select the desired release and download the archive for your host platform.

## Building from source

Requires GCC, Python 3 and GNU Make (optional for direct Python invocation).

- make: build into build/stage
- make test: compile/assemble/link smoke test (not guest execution)
- make package: build and test, then create host-specific archive
- make install: copy staged tools and runtime to ~/.local (PREFIX environment override)
- make clean: remove generated build products

GitHub Actions builds Windows and Linux artifacts. A v-prefixed tag publishes release assets after both builds pass. Guppy is a separate dependency.

The runtime includes the existing assembly include files and Blackjack CRT. Component regression suites remain in the source tree; full cross-platform regression validation is pending.

Runtime startup: crt0.o returns to its loader; crt0-user.o calls exit for kernel-managed processes. crt0-blackjack.o is a temporary compatibility copy. The existing --blackjack compiler option selects crt0-user.o.

## License

The T32 toolchain is released under the **MIT License**. The complete license is also available in the [LICENSE](LICENSE) file.

```text
MIT License

Copyright (c) 2026 Thomas Hamilton

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Author

Written by **Thomas Hamilton**.
