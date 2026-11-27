# PP-06 nested macro rescanning — implementation and tests

## Defect
WRAP(ID(FN))(41) previously yielded FN(41), not ((41)+1).
The macro expansion engine processed nested replacement fragments independently
and missed function-like invocations exposed only after substitution.

## Change
src/preprocess.c expand_line now conditionally rescans a complete logical line
when an expansion exposes a function-like macro invocation. A 16-pass limit
guards against nonconverging expansion. It records function-like macro names
already invoked in the original line and does not use them to trigger a
new rescan. This protects common self-referential function macros.

Blind fixed-point expansion was tested and rejected: it repeatedly expanded
#define GROW GROW + 1, which is not correct C preprocessing behavior.

## Tests
python tests/test_pp06_chains.py ./t32-cc.exe

Original eight fixtures:
- alias, arg, function, nested, paste: -E and -S
- quote: -E (the C compiler currently rejects 'const' in this fixture)
- self and mutual: -E; expansion must terminate
Additional recursion boundaries:
- growing: GROW -> GROW + 1, without unbounded expansion
- recursive-tail: F(2) -> F(2) + 1, without unbounded expansion

Also run make test-preprocess and make test.

## Limitation
This is not yet a general token-hideset implementation. The conditional
rescan and original-invocation guard are deliberately conservative; more
complex mixed recursive/nested macro patterns may need a token-aware engine.
