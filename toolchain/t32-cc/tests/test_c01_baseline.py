#!/usr/bin/env python3
"""C-01 characterization: accepted features, known gaps and expected rejects.

Run with: python tests/test_c01_baseline.py ./t32-cc.exe
Only -S compilation is claimed; runtime execution needs separate tests.
"""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parent.parent
cc = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "t32-cc.exe"
out = root / "build" / "c01-probe.s"
out.parent.mkdir(exist_ok=True)
# Accepted subset: should continue compiling.
accepted = ["struct-basic", "struct-pointer"]
# Known missing features: XFAIL until implemented, then XPASS signals progress.
missing = ["typedef-basic", "typedef-struct", "enum-basic", "union-basic",
           "struct-pointer-member", "struct-nested", "typedef-scope",
           "struct-tag-forward", "typedef-pointer"]
# Invalid source must always be rejected. This does NOT establish that
# duplicate-enumerator diagnostics exist: enum syntax itself is unsupported.
rejected = ["enum-duplicate", "struct-duplicate"]
errors = 0
for category, names in (("PASS", accepted), ("XFAIL", missing), ("REJECT", rejected)):
    for name in names:
        source = root / "tests" / ("c01-" + name + ".c")
        result = subprocess.run([str(cc), "-S", str(source), "-o", str(out)],
                                capture_output=True, text=True)
        success = result.returncode == 0
        if category == "PASS":
            state = "PASS" if success else "FAIL"
            errors += not success
        elif category == "XFAIL":
            state = "XPASS" if success else "XFAIL"
        else:
            state = "FAIL" if success else "PASS (rejected)"
            errors += success
        print(f"{state}: C01 {name}")
        if state == "FAIL":
            print(result.stderr.strip())
print(f"C01 baseline complete; unexpected failures: {errors}")
sys.exit(1 if errors else 0)
