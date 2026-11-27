"""Regression: independently compiled T32 C objects link and execute."""
from pathlib import Path
import subprocess
import tempfile

def run(*args):
    return subprocess.run(args, check=True, text=True, capture_output=True)

with tempfile.TemporaryDirectory(prefix="t32-tu-") as tmp:
    p = Path(tmp)
    (p / "helper.c").write_text("int helper(void) { return 42; }\n")
    (p / "main.c").write_text("extern int helper(void);\nint main(void) { return helper(); }\n")
    (p / "start.s").write_text(
        ".section .text\n.global _start\n.extern main\n"
        "_start:\n    call main\n    halt\n")
    run("t32-cc", "-c", str(p / "helper.c"), "-o", str(p / "helper.o"))
    run("t32-cc", "-c", str(p / "main.c"), "-o", str(p / "main.o"))
    run("t32-as", "-f", "obj", str(p / "start.s"), "-o", str(p / "start.o"))
    run("t32-ld", "-Ttext", "0x1000", str(p / "start.o"),
        str(p / "main.o"), str(p / "helper.o"), "-o", str(p / "test.bin"))
    script = "reset\nload " + str(p / "test.bin").replace("\\", "/") + " 0x1000\nset pc 0x1000\nset r15 0xF000\nrun steps 10000\nregs\nquit\n"
    result = subprocess.run(["t32-run"], input=script, text=True,
                            capture_output=True, check=True)
    output = result.stdout + result.stderr
    import re
    if not re.search(r"\br0\s*=\s*0x0000002a\b", output, re.I):
        raise AssertionError("expected r0=42; got:\n" + output)
    print("PASS separate TU compile, cross-object link, execution (r0=42)")
