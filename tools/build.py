"""Build a standalone T32 toolchain without modifying the original tree."""
import os
import platform
from pathlib import Path
import shutil
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
build = root / 'build'
stage = build / 'stage'
windows = os.name == 'nt'
ext = '.exe' if windows else ''
names = ('t32-as', 't32-ld', 't32-nm', 't32-ar', 't32-cc')
env = os.environ.copy()
env['PATH'] = str(stage / 'bin') + os.pathsep + env['PATH']

def run(args, cwd=root):
    args = [str(x) for x in args]
    if args[0] in names:
        args[0] = str(stage / "bin" / (args[0] + ext))
    print("RUN:", subprocess.list2cmdline(args), flush=True)
    subprocess.run(args, cwd=cwd, env=env, check=True)

def compile_all():
    (stage / 'bin').mkdir(parents=True, exist_ok=True)
    lib = stage / 'lib/t32'
    lib.mkdir(parents=True, exist_ok=True)
    for name in names:
        directory = root / 'toolchain' / name
        sources = sorted((directory / 'src').glob('*.c'))
        args = [os.environ.get('CC', 'gcc'), '-std=c11', '-O2', '-Wall',
                '-I', directory / 'src/include']
        if name == 't32-cc':
            args += ['-DT32CC_VERSION="0.26.3"']
        run(args + sources + ['-o', stage / 'bin' / (name + ext)])
    for component, action in [('crt0', 'build'), ('libt32', 'archive')]:
        directory = root / 'runtime' / component
        run([sys.executable, 'tools/build.py', action], directory)
    for component, name in [('crt0','crt0.o'), ('crt0','crt0-user.o'), ('crt0','crt0-blackjack.o'),
                            ('libt32','libt32.a')]:
        shutil.copy2(root / 'runtime' / component / 'build' / name, lib / name)
    shutil.copytree(root / 'runtime/libt32/include', stage / 'include',
                    dirs_exist_ok=True)

def smoke():
    source = build / 'smoke.c'
    source.write_text('int main(void) { return 42; }\n')
    run(['t32-cc', '-S', source, '-o', build / 'smoke.s'])
    run(['t32-as', '-f', 'obj', build / 'smoke.s', '-o', build / 'smoke.o'])
    run(['t32-ld', '-Ttext', '0x00068000', stage / 'lib/t32/crt0-user.o',
         build / 'smoke.o', stage / 'lib/t32/libt32.a', '-o', build / 'smoke.bin'])
    run(['t32-nm', build / 'smoke.o'])
    run(['t32-ar', 't', stage / 'lib/t32/libt32.a'])
    print('PASS compile/assemble/link/archive smoke test')

action = sys.argv[1]
if action == 'clean':
    shutil.rmtree(build, ignore_errors=True)
    for component in ('crt0', 'libt32'):
        shutil.rmtree(root / 'runtime' / component / 'build', ignore_errors=True)
else:
    compile_all()
    if action in ('test', 'package'):
        smoke()
    if action == 'package':
        arch = {'amd64':'x64', 'x86_64':'x64', 'aarch64':'arm64'}.get(platform.machine().lower(), platform.machine().lower())
        host = 'windows' if windows else platform.system().lower()
        print(shutil.make_archive(str(build / ('t32-' + host + '-' + arch)),
                                  'zip' if windows else 'gztar', stage))
    if action == 'install':
        prefix = Path(os.environ.get('PREFIX', str(Path.home() / '.local')))
        shutil.copytree(stage, prefix, dirs_exist_ok=True)
