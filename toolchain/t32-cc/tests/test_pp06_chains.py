#!/usr/bin/env python3
"""PP-06 expansion matrix: expected successes and documented known failure."""
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
cc = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "t32-cc.exe"
tests = root / "tests"
build = root / "build"
build.mkdir(exist_ok=True)

cases = {
    "alias": ("((41)+1)", True),
    "arg": ("((41)+1)", True),
    "function": ("((41)+1)", True),
    "nested": ("((21)+(21))", True),
    "paste": ("((41)+1)", True),
    "quote": ('"ID(FN)(41)"', False),
    "self": ("SELF(42)", False),
    "mutual": ("A(42)", False),
}
for name, (expected, should_compile) in cases.items():
    source = tests / ("pp06-chain-" + name + ".c")
    output = build / ("pp06-chain-" + name + ".i")
    p = subprocess.run([str(cc), "-E", str(source), "-o", str(output)],
                       capture_output=True, text=True)
    assert p.returncode == 0, (name, p.stderr)
    text = output.read_text()
    assert expected in text, (name, expected, text)
    print("PASS PP06", name, "preprocessing")
    if should_compile:
        asm = build / ("pp06-chain-" + name + ".s")
        p = subprocess.run([str(cc), "-S", str(source), "-o", str(asm)],
                           capture_output=True, text=True)
        assert p.returncode == 0, (name, p.stderr)
        print("PASS PP06", name, "compilation")
for name, expected in (("growing", "return GROW + 1;"),
                       ("recursive-tail", "return F(2) + 1;")):
    source = tests / ("pp06-chain-" + name + ".c")
    output = build / ("pp06-chain-" + name + ".i")
    p = subprocess.run([str(cc), "-E", str(source), "-o", str(output)],
                       capture_output=True, text=True)
    assert p.returncode == 0, (name, p.stderr)
    assert expected in output.read_text(), (name, output.read_text())
    print("PASS PP06 recursion boundary", name)
print("PP06 chain audit completed")
