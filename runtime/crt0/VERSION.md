# crt0 Version History

## 0.0.2

- Changed the default startup contract to the Stage3 flat-application ABI.
- `_start` now preserves the loader-provided stack, calls `main`, and returns to the loader.
- Normal application origin is `0x00040000`, selected by the compiler driver.
- Added a Stage3-style CALL/RET integration trampoline test.

## 0.0.1

- Added ABI 0.1 `_start`.
- Established an initial stack at `0x0000F000`.
- Called external `main` and halted after it returned.
- Added separate-compilation, link-map, and VM execution validation.
- Added user-local installation under `lib/t32/crt0.o`.
