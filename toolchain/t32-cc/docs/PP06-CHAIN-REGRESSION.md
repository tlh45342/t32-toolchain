# PP-06 complex macro expansion matrix
Date: 2026-11-13

Run: python tests/test_pp06_chains.py ./t32-cc.exe

Eight fixture files: tests/pp06-chain-{alias,arg,function,nested,paste,quote,self,mutual}.c

Results:
- PASS alias: three-level object-like macro alias -> function call, -E/-S.
- PASS arg: function macro passed through another macro, -E/-S.
- XFAIL function: WRAP(ID(FN))(41) remains FN(41), not ((41)+1).
  This is a known macro-rescanning defect, NOT a passing test.
- PASS nested: DOUBLE(ID(21)) -> ((21)+(21)), -E/-S.
- PASS paste: token pasting and invocation, -E/-S.
- PASS quote: macro-looking text in quoted literal unchanged, -E.
  -S is not asserted: this compiler currently rejects 'const' in the fixture.
- PASS self: direct recursive macro terminates without unbounded expansion, -E.
- PASS mutual: indirect recursive macro terminates without unbounded expansion, -E.
  Self and mutual recursion are intentionally left as unexpanded identifiers.

The matrix checks preprocessor output separately from compilation.
No full runtime execution is asserted. The expected failure is recorded as
XFAIL to prevent misleading green claims; after fixing, convert it to PASS.

The PP-06 function expansion fix is a targeted boundary repair. A complete
preprocessing-token rescanning/hideset implementation remains future work.
