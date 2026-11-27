#!/usr/bin/env python3
"""PP-07 physical line and include diagnostics."""
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
cc = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "t32-cc.exe"
tests = root / "tests"
build = root / "build"
build.mkdir(exist_ok=True)

for name, expected in (
    ("splice", "pp07-splice-error.c:3: unsupported #if expression"),
    ("comment", "pp07-comment-error.c:4: unsupported #if expression"),
    ("include", "pp07-include-bad.h:2: unsupported #if expression"),
):
    source = tests / ("pp07-" + name + "-error.c")
    output = build / ("pp07-" + name + ".i")
    result = subprocess.run([str(cc), "-E", str(source), "-o", str(output)],
                            capture_output=True, text=True)
    assert result.returncode != 0, (name, "expected rejection")
    assert expected in result.stderr.replace("\\", "/"), (
        name, expected, result.stderr)
    print("PASS PP07", name, "physical source location")
