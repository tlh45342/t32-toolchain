from __future__ import annotations
import os, re, struct, subprocess, sys, tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parent.parent
LD=ROOT/("t32-ld.exe" if sys.platform=="win32" else "t32-ld")
AS=os.environ.get("T32_AS", "t32-as")
AR=os.environ.get("T32_AR", "t32-ar")

def run(cmd,cwd): return subprocess.run(cmd,cwd=cwd,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=False)
def check(label,ok,detail=""):
    print(f"  {'PASS' if ok else 'FAIL'} {label}" + (f": {detail}" if detail and not ok else "")); return ok

def assemble(d,name,text):
    s=d/f"{name}.s";o=d/f"{name}.o";s.write_text(text,encoding="utf-8")
    r=run([AS,"-f","obj",str(s),"-o",str(o)],d)
    if r.returncode: raise RuntimeError(r.stdout)
    return o

def main():
    print("Running t32-ld validation...")
    results=[]
    r=run([str(LD),"--version"],ROOT);results.append(check("version",r.returncode==0 and "0.0.2" in r.stdout,r.stdout))
    with tempfile.TemporaryDirectory() as td:
        d=Path(td)
        maino=assemble(d,"main",""".global _start\n.extern strlen\n.section .text\n_start:\n movi r15, 0xF000\n movi r0, message\n call strlen\n halt\n.section .data\nmessage:\n .byte 'H','e','l','l','o',0\n""")
        stro=assemble(d,"strlen",""".global strlen\n.section .text\nstrlen:\n movi r1,0\nloop:\n ldb r2,[r0]\n jz r2,done\n addi r0,r0,1\n addi r1,r1,1\n jmp loop\ndone:\n ret\n""")
        out=d/"program.bin";mp=d/"program.map"
        r=run([str(LD),str(maino),str(stro),"-Map",str(mp),"-o",str(out)],d)
        results.append(check("main plus strlen link",r.returncode==0 and out.exists(),r.stdout))
        data=out.read_bytes() if out.exists() else b""
        results.append(check("flat binary emitted",len(data)>40,f"size={len(data)}"))
        # main: first movi 8 bytes, second movi address field at offset 12, call target at offset 20.
        msg=struct.unpack_from("<I",data,12)[0] if len(data)>=24 else 0
        target=struct.unpack_from("<I",data,20)[0] if len(data)>=24 else 0
        results.append(check("address relocation applied",msg>=0x1000 and msg<0x2000,hex(msg)))
        results.append(check("target relocation applied",target>=0x1000 and target<msg,hex(target)))
        m=mp.read_text(encoding="utf-8") if mp.exists() else ""
        results.append(check("map file", "_start" in m and "strlen" in m and "message" not in m,m))
        # Undefined symbol.
        bad=assemble(d,"bad",".global _start\n.extern missing\n_start:\n call missing\n halt\n")
        r=run([str(LD),str(bad),"-o",str(d/"bad.bin")],d)
        results.append(check("undefined symbol rejected",r.returncode!=0 and "undefined symbol" in r.stdout.lower(),r.stdout))
        # Duplicate global.
        a=assemble(d,"a",".global same\nsame:\n halt\n")
        b=assemble(d,"b",".global same\nsame:\n halt\n")
        r=run([str(LD),str(a),str(b),"-o",str(d/"dup.bin")],d)
        results.append(check("duplicate symbol rejected",r.returncode!=0 and "multiple definition" in r.stdout.lower(),r.stdout))
        # Explicit data address.
        r=run([str(LD),"-Ttext","0x2000","-Tdata","0x3000",str(maino),str(stro),"-o",str(d/"placed.bin")],d)
        pdata=(d/"placed.bin").read_bytes() if (d/"placed.bin").exists() else b""
        pmsg=struct.unpack_from("<I",pdata,12)[0] if len(pdata)>=16 else 0
        results.append(check("explicit section placement",r.returncode==0 and pmsg==0x3000,hex(pmsg)))
        # Archive link and selective extraction.  unused.o deliberately
        # defines _start; extracting every archive member would fail.
        unused=assemble(d,"unused",".global _start\n_start:\n halt\n")
        lib=d/"libtiny.a"
        r=run([AR,"rcs",str(lib),str(stro),str(unused)],d)
        results.append(check("archive created for linker test",r.returncode==0 and lib.exists(),r.stdout))
        aout=d/"archive-program.bin"; amap=d/"archive-program.map"
        r=run([str(LD),str(maino),str(lib),"-Map",str(amap),"-o",str(aout)],d)
        results.append(check("archive member selected",r.returncode==0 and aout.exists(),r.stdout))
        amap_text=amap.read_text(encoding="utf-8") if amap.exists() else ""
        results.append(check("unused archive member not extracted","strlen.o" in amap_text and "unused.o" not in amap_text,amap_text))

        # One extracted member may introduce a dependency on another member
        # in the same archive.
        chain_main=assemble(d,"chain_main",".global _start\n.extern first\n_start:\n call first\n halt\n")
        first=assemble(d,"first",".global first\n.extern second\nfirst:\n call second\n ret\n")
        second=assemble(d,"second",".global second\nsecond:\n ret\n")
        chainlib=d/"libchain.a"
        r=run([AR,"rcs",str(chainlib),str(first),str(second)],d)
        chainmap=d/"chain.map"
        r=run([str(LD),str(chain_main),str(chainlib),"-Map",str(chainmap),"-o",str(d/"chain.bin")],d)
        chain_text=chainmap.read_text(encoding="utf-8") if chainmap.exists() else ""
        results.append(check("archive dependency chain",r.returncode==0 and "first.o" in chain_text and "second.o" in chain_text,r.stdout+chain_text))

        # An archive that cannot satisfy the unresolved symbol must not hide
        # the normal undefined-symbol diagnostic.
        unrelated=d/"libunrelated.a"
        r=run([AR,"rcs",str(unrelated),str(stro)],d)
        r=run([str(LD),str(bad),str(unrelated),"-o",str(d/"archive-bad.bin")],d)
        results.append(check("undefined symbol after archive rejected",r.returncode!=0 and "undefined symbol" in r.stdout.lower(),r.stdout))

        # Corrupt archive.
        corrupt=d/"corrupt.a";corrupt.write_bytes(b"T32AR\0\0\0bad")
        r=run([str(LD),str(maino),str(corrupt),"-o",str(d/"corrupt.bin")],d)
        results.append(check("invalid archive rejected",r.returncode!=0 and ("truncated" in r.stdout.lower() or "archive" in r.stdout.lower()),r.stdout))

        # Invalid generic input.
        fake=d/"fake.o";fake.write_bytes(b"not an object")
        r=run([str(LD),str(fake),"-o",str(d/"fake.bin")],d)
        results.append(check("invalid input rejected",r.returncode!=0 and "neither t32obj nor t32ar" in r.stdout.lower(),r.stdout))
    p=sum(results);t=len(results)
    print(f"t32-ld: {'PASS' if all(results) else 'FAIL'} ({p}/{t} cases)")
    return 0 if all(results) else 1
if __name__=="__main__":sys.exit(main())
