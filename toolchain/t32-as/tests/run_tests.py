from __future__ import annotations

import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ASSEMBLER = ROOT / ("t32-as.exe" if sys.platform == "win32" else "t32-as")


def run_assembler(source_text: str):
    with tempfile.TemporaryDirectory() as temporary_directory:
        directory = Path(temporary_directory)
        source = directory / "case.s"
        output = directory / "case.bin"
        source.write_text(source_text, encoding="utf-8")

        result = subprocess.run(
            [str(ASSEMBLER), "-f", "bin", str(source), "-o", str(output)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            check=False,
        )
        data = output.read_bytes() if output.exists() else None
        return result, data



def run_object(source_text: str):
    with tempfile.TemporaryDirectory() as temporary_directory:
        directory = Path(temporary_directory)
        source = directory / "case.s"
        output = directory / "case.o"
        source.write_text(source_text, encoding="utf-8")
        result = subprocess.run(
            [str(ASSEMBLER), "-f", "obj", str(source), "-o", str(output)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            check=False,
        )
        return result, output.read_bytes() if output.exists() else None


def parse_object(data: bytes):
    header = struct.unpack_from("<8sHH9I", data, 0)
    magic, major, minor, flags, section_count, symbol_count, relocation_count, section_off, symbol_off, relocation_off, string_off, string_size = header
    strings = data[string_off:string_off + string_size]
    def string_at(offset: int) -> str:
        if offset == 0:
            return ""
        end = strings.index(0, offset)
        return strings[offset:end].decode("utf-8")
    sections = []
    for index in range(section_count):
        entry = struct.unpack_from("<8I", data, section_off + index * 32)
        sections.append((string_at(entry[0]), entry))
    symbols = []
    for index in range(symbol_count):
        entry = struct.unpack_from("<4IBBHI", data, symbol_off + index * 24)
        symbols.append((string_at(entry[0]), entry))
    relocations = [
        struct.unpack_from("<4Ii", data, relocation_off + index * 20)
        for index in range(relocation_count)
    ]
    return {
        "magic": magic,
        "major": major,
        "minor": minor,
        "flags": flags,
        "sections": sections,
        "symbols": symbols,
        "relocations": relocations,
    }


def object_success_case() -> bool:
    source = """.global _start
.extern strlen
.section .text
_start:
    movi r15, 0xF000
    movi r0, message
    call strlen
    halt
.section .data
message:
    .byte 'H', 'i', 0
"""
    result, data = run_object(source)
    if result.returncode != 0 or data is None:
        return check("T32OBJ basic module", False, result.stdout.strip())
    obj = parse_object(data)
    names = {name for name, _ in obj["symbols"]}
    section_names = [name for name, _ in obj["sections"]]
    relocation_types = [entry[3] for entry in obj["relocations"]]
    condition = (
        obj["magic"] == b"T32OBJ\0\0"
        and obj["major"] == 1
        and section_names == ["", ".text", ".data", ".bss"]
        and {"_start", "strlen", "message"}.issubset(names)
        and relocation_types == [3, 2]
    )
    return check("T32OBJ basic module", condition, repr(obj))


def object_failure_case(label: str, source: str, message: str) -> bool:
    result, data = run_object(source)
    return check(
        label,
        result.returncode != 0 and data in (None, b"") and message.lower() in result.stdout.lower(),
        result.stdout.strip(),
    )

def check(label: str, condition: bool, detail: str = "") -> bool:
    if condition:
        print(f"  PASS {label}")
        return True
    print(f"  FAIL {label}" + (f": {detail}" if detail else ""))
    return False


def success_case(label: str, source: str, expected: bytes) -> bool:
    result, data = run_assembler(source)
    return check(
        label,
        result.returncode == 0 and data == expected,
        f"returncode={result.returncode}, data={data!r}, output={result.stdout.strip()!r}",
    )


def failure_case(label: str, source: str, expected_message: str) -> bool:
    result, data = run_assembler(source)
    return check(
        label,
        result.returncode != 0
        and data in (None, b"")
        and expected_message.lower() in result.stdout.lower(),
        f"returncode={result.returncode}, data={data!r}, output={result.stdout.strip()!r}",
    )


def main() -> int:
    print("Running t32-as directive validation...")

    results = [
        success_case("single .byte remains supported", ".byte 0x7e\n", bytes([0x7E])),
        success_case(
            "numeric .byte list",
            ".byte 0x11, 0x22, 0x33, 0x44\n",
            bytes([0x11, 0x22, 0x33, 0x44]),
        ),
        success_case(
            "character .byte list",
            ".byte 'T', '3', '2', 0\n",
            bytes([0x54, 0x33, 0x32, 0x00]),
        ),
        success_case(
            "mixed whitespace",
            ".byte 1,2, 3 ,    4\n",
            bytes([1, 2, 3, 4]),
        ),
        success_case(
            "comma character literal",
            ".byte 'A', ',', 'B', 0\n",
            bytes([0x41, 0x2C, 0x42, 0x00]),
        ),
        success_case(
            "pass-one label sizing",
            ".org 0x1000\n.byte 1, 2, 3, 4\nnext:\nmovi r0, next\n",
            bytes([1, 2, 3, 4, 0, 0, 0, 9, 4, 0x10, 0, 0]),
        ),
        success_case(
            "MRS status encoding",
            "mrs r3, status\n",
            bytes([0x00, 0x00, 0x30, 0x05]),
        ),
        success_case(
            "MSR control encoding",
            "msr control, r7\n",
            bytes([0x00, 0x00, 0x17, 0x06]),
        ),
        success_case(
            "MRS VBR encoding",
            "mrs r4, vbr\n",
            bytes([0x00, 0x00, 0x42, 0x05]),
        ),
        success_case(
            "MSR VBR encoding",
            "msr vbr, r3\n",
            bytes([0x00, 0x00, 0x23, 0x06]),
        ),
        success_case(
            "SVC encoding",
            "svc\n",
            bytes([0x00, 0x00, 0x00, 0x07]),
        ),
        failure_case(
            "unknown MRS special register rejected",
            "mrs r0, mystery\n",
            "expected special register",
        ),
        failure_case("missing value rejected", ".byte\n", "usage: .byte"),
        failure_case("256 rejected", ".byte 256\n", "between 0 and 255"),
        failure_case("negative value rejected", ".byte -1\n", "between 0 and 255"),
        failure_case("oversized hexadecimal rejected", ".byte 0x100\n", "between 0 and 255"),
        object_success_case(),
        object_failure_case("object .org rejected", ".org 0x1000\nhalt\n", ".org is not valid"),
        object_failure_case("undeclared object symbol rejected", ".section .text\ncall missing\n", "use .extern"),
        object_failure_case("invalid alignment rejected", ".align 3\n", "positive power of two"),
    ]

    passed = sum(results)
    total = len(results)
    if all(results):
        print(f"t32-as: PASS ({passed}/{total} cases)")
        return 0

    print(f"t32-as: FAIL ({passed}/{total} cases)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
