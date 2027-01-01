"""Make the setup folder of the Windows package: everything that builds the game from the player's ROM.

It holds CPython, the Zig compiler, the ROM analyzer, SDL3 and the pinned authored sources, so the player installs nothing.
It never holds generated game code or a compiled game. package_companion.py --setup puts it in the release ZIP.
See docs/PLATFORMS.md for the inputs.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parent))
from package_linux import PLATFORMS, PRIVATE, REPO, export_recipe, first_run_foundation_ini, phone, run, zig_files  # noqa: E402

TARGET = 'x86_64-windows-gnu'
MSVC = 'x86_64-pc-windows-msvc'
ZIG_INCLUDES = {'any-windows-any'}
ZIG_UNUSED = {'lib/libc/glibc', 'lib/libc/musl', 'lib/libc/wasi', 'lib/libc/darwin', 'lib/libc/freebsd', 'lib/libc/netbsd',
              'lib/libc/mingw/libarm32', 'lib/libtsan', 'doc'}
PYTHON_UNUSED = {'site-packages', 'test', 'tests', 'ensurepip', 'idlelib', 'tkinter', 'turtledemo', '__pycache__', 'venv', 'pydoc_data'}
PYTHON_LIBRARIES = ('_bz2.pyd', '_ctypes.pyd', '_decimal.pyd', '_elementtree.pyd', '_hashlib.pyd', '_lzma.pyd', '_multiprocessing.pyd',
                    '_queue.pyd', '_socket.pyd', 'pyexpat.pyd', 'select.pyd', 'unicodedata.pyd', 'libcrypto-3.dll', 'libffi-8.dll', 'zlib1.dll')


def check_private(setup):
    """Programs and libraries may only be the listed tools; nothing may come from a ROM or a player."""
    tools = {'bin/python.exe', 'bin/python314.dll', 'bin/vcruntime140.dll', 'bin/analyzer.exe', 'bin/zig/zig.exe',
             *('pyhome/DLLs/' + name for name in PYTHON_LIBRARIES)}
    for path in setup.rglob('*'):
        name = path.relative_to(setup).as_posix()
        if path.is_file() and name not in tools and (
                path.suffix.lower() in PRIVATE or path.name in {'config.ini', 'setup.json', 'native_regions_v2.c'}
                or 'recomp-ui' in name or name.endswith('.generated.c') or 'SecretOfTheStarsSNESRecomp' in path.name):
            raise ValueError('Private or unexpected file in the setup folder: ' + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--setup', type=Path, required=True, help='New setup folder')
    parser.add_argument('--source-build', type=Path, required=True, help='Private public-helper build, for the recipe only')
    parser.add_argument('--runtime', type=Path, required=True, help='Its patched runtime')
    parser.add_argument('--windows-build', type=Path, required=True, help='Build folder configured by platforms/prepare.py for Windows')
    parser.add_argument('--sdl-source', type=Path, required=True)
    parser.add_argument('--zig', type=Path, required=True, help='Unpacked Zig for x86_64-windows')
    parser.add_argument('--python', type=Path, required=True, help='Installed CPython 3.14 for 64-bit Windows')
    parser.add_argument('--rust-toolchain', help='For example +1.97.1')
    parser.add_argument('--jobs', type=int, default=4)
    args = parser.parse_args()

    setup, python, zig = args.setup.absolute(), args.python.resolve(strict=True), args.zig.resolve(strict=True)
    build, tools = args.windows_build.resolve(strict=True), setup / 'bin'
    phone.stage(SimpleNamespace(source_build=args.source_build, runtime=args.runtime, capsule=setup, python_prefix=args.python))
    for name in ('tools/embed_pe_icon.py', 'assets/icons/sots-game.ico'):
        phone.checked_copy(REPO, setup / 'repository', name)
    for path in sorted((python / 'Lib').rglob('*')):
        name = path.relative_to(python / 'Lib')
        if path.is_file() and not PYTHON_UNUSED.intersection(name.parts):
            phone.checked_copy(python / 'Lib', setup / 'pyhome/Lib', name.as_posix())
    for name in PYTHON_LIBRARIES:
        phone.checked_copy(python / 'DLLs', setup / 'pyhome/DLLs', name)

    sdl_build = build / '_deps/sdl3-build'
    run(['cmake', '--build', build, '--target', 'SDL3-static', '--parallel', args.jobs])
    export_recipe(args, setup, sdl_build, TARGET, build)
    (setup / 'lib').mkdir()
    shutil.copyfile(sdl_build / 'libSDL3.a', setup / 'lib/libSDL3.a')
    for path, name in zig_files(zig, ZIG_INCLUDES, ZIG_UNUSED):
        target = tools / 'zig' / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, target)
    for name in ('python314.dll', 'vcruntime140.dll'):
        shutil.copyfile(python / name, tools / name)
    run([zig / 'zig.exe', 'cc', '-target', TARGET, '-municode', '-O2', '-s', '-I', python / 'include', PLATFORMS / 'windows/python_launcher.c',
         PLATFORMS / 'android/digest_snapshot.c', python / 'libs/python314.lib', '-o', tools / 'python.exe'])
    rust = args.runtime.resolve() / 'recompiler-rs'
    target = build.parent / 'analyzer'
    run(['cargo', *([args.rust_toolchain] if args.rust_toolchain else []), 'build', '--release', '--locked', '--target', MSVC,
         '--manifest-path', rust / 'Cargo.toml', '--target-dir', target],
        env=dict(os.environ, CARGO_ENCODED_RUSTFLAGS='\x1f'.join(['-Ctarget-feature=+crt-static', '-Cstrip=symbols',
                 f'--remap-path-prefix={rust}=analyzer', f'--remap-path-prefix={Path.home()}=home'])))
    built = list((target / MSVC / 'release').glob('*.exe'))
    if len(built) != 1:
        raise ValueError('Expected one analyzer program: ' + str(built))
    shutil.copyfile(built[0], tools / 'analyzer.exe')
    shutil.copyfile(PLATFORMS / 'build_game.py', setup / 'build_game.py')
    shutil.copyfile(PLATFORMS / 'android/phone_compile.py', setup / 'phone_compile.py')
    (setup / 'notices').mkdir()
    for source, name in ((zig / 'LICENSE', 'ZIG-LICENSE.txt'), (args.sdl_source / 'LICENSE.txt', 'SDL3-LICENSE.txt'), (python / 'LICENSE.txt', 'PYTHON-LICENSE.txt')):
        shutil.copyfile(source, setup / 'notices' / name)

    check_private(setup)
    record = json.loads((setup / 'setup-inputs.json').read_bytes())
    record['first_run_foundation_ini'] = first_run_foundation_ini()
    files = sorted(path for path in setup.rglob('*') if path.is_file())
    record['files'] = {path.relative_to(setup).as_posix(): phone.sha(path) for path in files if not path.is_relative_to(tools)}
    record['native_tools'] = {path.relative_to(tools).as_posix(): phone.sha(path) for path in files if path.is_relative_to(tools)}
    (setup / 'bundle.json').write_text(json.dumps(record, indent=2) + '\n', encoding='utf-8')
    longest = max((path.relative_to(setup).as_posix() for path in files), key=len)
    print(json.dumps({'setup': str(setup), 'files': len(files), 'bytes': sum(path.stat().st_size for path in files), 'longest_path': [len(longest), longest]}, indent=2))


if __name__ == '__main__':
    main()
