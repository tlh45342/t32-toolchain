#!/usr/bin/env python3
"""PP-01, PP-02 and PP-04 compiler regressions."""
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
cc = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "t32-cc.exe"
tests = root / "tests"
build = root / "build"


def invoke(name, args, expected=True):
    p = subprocess.run([str(cc), *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == expected, f"{name}: {p.stderr}"
    print("PASS", name)
    return p


def preprocess(name, source, flags=(), expected=True):
    output = build / (name.replace(" ", "_").replace("/", "_") + ".i")
    invoke(name, ["-E", *flags, tests / source, "-o", output], expected)
    return output.read_text() if expected else ""


text = preprocess("PP01 quoted include/object macro", "pp01-main.c")
assert "return 42;" in text
invoke("PP01 normal compile", ["-S", tests / "pp01-main.c",
                                "-o", build / "pp01-main.s"])
p = subprocess.run([str(cc), "-E", str(tests / "pp01-negative.c"),
                    "-o", str(build / "pp01-negative.i")],
                   capture_output=True, text=True)
assert p.returncode != 0 and "cannot find include" in p.stderr
print("PASS PP01 missing include diagnostic")

text = preprocess("PP02 nested conditionals and include guards", "pp02-main.c")
assert "return 256;" in text and "PP02_BAD" not in text
invoke("PP02 normal compile", ["-S", tests / "pp02-main.c",
                                "-o", build / "pp02-main.s"])
preprocess("PP02 unmatched conditional rejected", "pp02-bad.c",
           expected=False)
text = preprocess("PP02 arithmetic in conditional", "pp02-arithmetic.c")
assert "return 42;" in text

text = preprocess("PP04 angle include and -I -D", "pp04-main.c",
                  ["-I", tests, "-DPP04_SWITCH=2"])
assert "return 40 + 2;" in text
invoke("PP04 normal compile", ["-S", "-I", tests, "-DPP04_SWITCH=2",
                                tests / "pp04-main.c", "-o", build / "pp04-main.s"])
text = preprocess("PP04 undefine macro", "pp04-main.c",
                  ["-Itests", "-DPP04_SWITCH=2", "-UPP04_SWITCH"])
assert "return 0;" in text
print("PASS PP04 -U removes command-line definition")

text = preprocess("PP03 nested function macros", "pp03-main.c")
assert "return ((21)+(21));" in text
invoke("PP03 normal compile", ["-S", tests / "pp03-main.c",
                                "-o", build / "pp03-main.s"])
text = preprocess("PP03 token paste", "pp03-paste.c")
assert "return 42;" in text
invoke("PP03 paste normal compile", ["-S", tests / "pp03-paste.c",
                                      "-o", build / "pp03-paste.s"])
text = preprocess("PP03 stringify", "pp03-string.c")
assert '"WORD"' in text and '"hello"' not in text
text = preprocess("PP03 zero-argument macro", "pp03-empty.c")
assert "return 42;" in text
invoke("PP03 zero-argument compile", ["-S", tests / "pp03-empty.c",
                                       "-o", build / "pp03-empty.s"])
preprocess("PP03 wrong arity rejected", "pp03-invalid.c", expected=False)

text = preprocess("PP05 multiline macros and comments", "pp05-main.c")
assert "return ((20) +  ( 22));" in text
assert "VALUE should not" not in text
invoke("PP05 multiline compile", ["-S", tests / "pp05-main.c",
                                   "-o", build / "pp05-main.s"])
text = preprocess("PP05 literal preservation", "pp05-literals.c")
assert '"NAME /* not comment */ // not comment"' in text
assert "return 42;" in text
text = preprocess("PP05 inline block comment", "pp05-comment-macro.c")
assert "return 42;" in text
preprocess("PP05 unterminated comment rejected", "pp05-bad-comment.c",
           expected=False)

for kind in ("cross", "object-cross"):
    filename = "pp06-audit-" + kind + ".c"
    result = preprocess("PP06 " + kind + " macro rescanning", filename)
    assert "return ((41)+1);" in result, result
    invoke("PP06 " + kind + " normal compile",
           ["-S", tests / filename, "-o", build / ("pp06-" + kind + ".s")])
