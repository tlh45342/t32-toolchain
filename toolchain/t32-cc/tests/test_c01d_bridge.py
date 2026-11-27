"""C-01D bridge: exercise the canonical function-declarator adapter on real C input."""
from pathlib import Path
import subprocess
import sys
import tempfile

compiler = Path(sys.argv[1]).resolve()
cases = {
    "void-parameter": "int main(void) { return 0; }\n",
    "two-parameters": "int add(int a, int b) { return a + b; }\n",
    "empty-parameter-list": "int main() { return 0; }\n",
    "legacy-struct-parameter": (
        "struct Pair { int x; };\n"
        "int get(struct Pair *p) { return p->x; }\n"
    ),
    "char-and-int-locals": "int main(void) { char c; int x; return 0; }\n",
    "canonical-array-storage": "int main(void) { char bytes[7]; int words[3]; return 0; }\n",
    "canonical-struct-layout": (
        "struct Layout { char a; int b; char c; };\n"
        "int main(void) { struct Layout value; return 0; }\n"
    ),
    "canonical-int-array-expression": (
        "int main(void) { int words[3]; words[0] = 7; return words[0]; }\n"
    ),
    "canonical-char-array-expression": (
        "int main(void) { char bytes[7]; bytes[0] = 65; return bytes[0]; }\n"
    ),
    "canonical-address-and-deref": (
        "int main(void) { int x; int *p; x = 7; p = &x; return *p; }\n"
    ),
    "canonical-dot-member-read-write": (
        "struct Pair { char c; int x; };\n"
        "int main(void) { struct Pair p; p.x = 19; return p.x; }\n"
    ),
    "canonical-arrow-member-read-write": (
        "struct Pair { char c; int x; };\n"
        "int get(struct Pair *p) { p->x = 19; return p->x; }\n"
    ),
}

with tempfile.TemporaryDirectory(prefix="t32-c01d-") as directory:
    root = Path(directory)
    for name, source in cases.items():
        input_path = root / (name + ".c")
        output_path = root / (name + ".s")
        input_path.write_text(source, encoding="utf-8")
        run = subprocess.run(
            [str(compiler), "-S", str(input_path), "-o", str(output_path)],
            capture_output=True, text=True
        )
        if run.returncode or not output_path.is_file():
            print(f"FAIL C-01D bridge {name}: {run.stderr.strip()}")
            sys.exit(1)
        print(f"PASS C-01D bridge {name}")
print("PASS C-01D real-source lexer/declarator bridge")
