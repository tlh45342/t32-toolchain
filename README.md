# T32 toolchain

Standalone compiler, assembler, linker, archive manager, symbol inspector and target runtime. Migrated from T32 commit 394e5165ec08cf268ee904bbfb029f8a61ef83d2.

Requires GCC, Python 3 and GNU Make (optional for direct Python invocation).

- make: build into build/stage
- make test: compile/assemble/link smoke test (not guest execution)
- make package: build and test, then create host-specific archive
- make install: copy staged tools and runtime to ~/.local (PREFIX environment override)
- make clean: remove generated build products

GitHub Actions builds Windows and Linux artifacts. A v-prefixed tag publishes release assets after both builds pass. Guppy is a separate dependency.

The runtime includes the existing assembly include files and Blackjack CRT. Component regression suites remain in the source tree; full cross-platform regression validation is pending.

Runtime startup: crt0.o returns to its loader; crt0-user.o calls exit for kernel-managed processes. crt0-blackjack.o is a temporary compatibility copy. The existing --blackjack compiler option selects crt0-user.o.
