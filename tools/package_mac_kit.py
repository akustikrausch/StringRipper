"""Make a local Mac file build kit from known source archives. No network access."""
from hashlib import sha256
from pathlib import Path, PurePosixPath
import re
import sys
import tarfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo

root = Path(__file__).resolve().parents[1]
version = re.search(r'SR_VER_STR\s+"(\d+\.\d+\.\d+)"', (root/'src/version.h').read_text())[1]
folder = f'StringRipper-{version}-macos-offline'
archive_hash = '744346f6bca195c8f894f847bb32a16e9bcae6002624a58fadc81e80f595b3cb'
project = """
CMakeLists.txt LICENSE build-macos.sh regex-user-presets.ini cmake/portable-codecs.cmake
docs/MACOS.md docs/file-cli.md docs/containers.md amiga/StringRipper.guide
docs/macos-build.md docs/README-macos.txt
src/amiga_disk.hpp src/cli_args.hpp src/cli_main.cpp src/domain_tools.hpp src/file_cli.hpp
src/file_read.hpp src/inflate.hpp src/local_container.hpp src/local_members.hpp src/path_encoding.hpp
src/path_handoff.hpp src/pe_sections.hpp src/petscii.hpp src/psl_data.hpp src/regex_presets.hpp
src/result_tools.hpp src/scan_core.hpp src/scan_driver.hpp src/scan_service.hpp
src/session_store.cpp src/session_store.hpp src/update_validation.hpp src/version.h src/workspace.hpp
tests/benchmark_scan.cpp tests/cli_features.cmake tests/container_cancel.cpp tests/file_commands.py
tests/file_qa.py tests/json_strict.cmake tests/local_containers.py tests/local_paths.py tests/petscii.cpp
tests/test_domains.cpp tests/test_features.cpp tests/test_inflate.cpp tests/test_presets.cpp tests/test_scan.cpp
tests/test_workspace.cpp
""".split() + [f'docs/RELEASE-{version}.md']


def sources(lib, ancient, notices):
    files = {path:(root/path).read_bytes() for path in project}
    for path in (root/'third_party/pcre2').rglob('*'):
        if path.is_file() and (path.suffix in ('.h', '.c') or path.name in ('LICENSE','LICENCE.md')):
            files[path.relative_to(root).as_posix()] = path.read_bytes()
    if sha256(lib.read_bytes()).hexdigest() != archive_hash:
        raise ValueError('expected the original libarchive 3.8.9 source tarball')
    with tarfile.open(lib, 'r:gz') as tar:
        for member in tar:
            if not member.isfile():
                continue
            path = PurePosixPath(member.name).relative_to('libarchive-3.8.9')
            if '..' in path.parts or '\\' in member.name:
                raise ValueError('unexpected source path')
            name = path.as_posix()
            if (path.name == 'CMakeLists.txt' or name in ('COPYING','build/version','configure.ac')
                    or name.startswith(('build/cmake/', 'build/pkgconfig/'))
                    or name.startswith('libarchive/') and len(path.parts)==2 and path.suffix in ('.h','.c')):
                files['offline/libarchive/'+name] = tar.extractfile(member).read()
    for sub in ['api/ancient', 'src', 'src/common']:
        for path in (ancient/sub).iterdir():
            if path.is_file() and path.suffix in ('.hpp', '.cpp'):
                files['offline/ancient/'+sub+'/'+path.name] = path.read_bytes()
    for src, dst in [('Ancient.txt','LICENSE'),('Ancient-bzip2.txt','LICENSE.bzip2')]:
        files['offline/ancient/'+dst] = (notices/src).read_bytes()
    files['Build StringRipper.command'] = b'''#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
[[ $(uname -s) == Darwin ]] || { echo "Run on the Mac mini."; exit 1; }
shasum -a 256 -c SHA256SUMS > /dev/null
mkdir -p dist
run=$(mktemp -d "dist/mac-$(date +%Y%m%d-%H%M%S)-XXXXXXXX")
out="$run/release"
SR_MAC_OUT="$out" bash ./build-macos.sh 2>&1 | tee "$run/build.log"
printf '\\nLocal result: %s/%s\\n' "$PWD" "$out"
'''
    files['README.txt'] = (
        f'stringripper {version} macos offline build sources\n\n'
        'unpack into a new local folder on the mac mini. see docs/macos-build.md.\n'
        'in terminal, run bash "Build StringRipper.command" in that folder.\n'
        'the universal cli zip, hashes and local build log go under dist/.\n'
        'this kit contains sources. no prebuilt mac application is included.\n'
    ).encode()
    files['SHA256SUMS'] = ''.join(sha256(data).hexdigest()+'  '+name+'\n'
                                  for name,data in sorted(files.items())).encode('ascii')
    return files


def package(lib, ancient, notices, target):
    files = sources(lib, ancient, notices)
    if len(set(p.casefold() for p in files)) != len(files):
        raise ValueError('case-insensitive path collision')
    target.mkdir(exist_ok=True,parents=True)
    kit = target/(folder+'.zip')
    if kit.with_suffix('.sha256').exists():
        raise FileExistsError('choose a new destination')
    with ZipFile(kit, 'x') as out:
        for name,data in sorted(files.items()):
            item = ZipInfo(folder+'/'+name)
            item.create_system = 3
            mode = 0o100755 if name.endswith(('.command','.sh')) else 0o100644
            item.external_attr = mode << 16
            out.writestr(item,data,compress_type=ZIP_DEFLATED)
    with ZipFile(kit) as check:
        if len(check.infolist()) != len(files) or any(check.read(folder+'/'+n)!=v for n,v in files.items()):
            raise RuntimeError('source verification failed')
    line = sha256(kit.read_bytes()).hexdigest()+'  '+kit.name+'\n'
    with kit.with_suffix('.sha256').open('x') as sums:
        sums.write(line)
    print(line.strip(), len(files), 'files')


if __name__ == '__main__':
    if len(sys.argv)!=5:
        sys.exit('usage: package_mac_kit.py LIBARCHIVE_TAR_GZ ANCIENT_SOURCES NOTICES NEW_DEST')
    package(*map(Path,sys.argv[1:]))
