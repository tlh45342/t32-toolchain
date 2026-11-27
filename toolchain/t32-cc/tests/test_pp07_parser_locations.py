#!/usr/bin/env python3
"""PP-07: parser diagnostics retain original source filename and line."""
import pathlib
import subprocess
import sys

root = pathlib.Path(__file__).resolve().parent.parent
cc = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "t32-cc.exe"
build = root / "build"
build.mkdir(exist_ok=True)
for filename, marker in (
    ("pp07-parser-include.c", "pp07-parser-bad.h:2:27: error:"),
    ("pp07-parser-splice.c", "pp07-parser-splice.c:3:25: error:"),
):
    source = root / "tests" / filename
    output = build / (filename + ".s")
    proc = subprocess.run([str(cc), "-S", str(source), "-o", str(output)],
                          capture_output=True, text=True)
    assert proc.returncode != 0, (filename, "unexpected compile success")
    assert marker in proc.stderr.replace("\\", "/"), (
        filename, marker, proc.stderr)
    print("PASS PP07 parser source mapping", filename)
