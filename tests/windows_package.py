"""Verify the Windows ZIP and NSIS setup without running the installer."""
from hashlib import sha256
from pathlib import Path, PureWindowsPath
import posixpath
import re
import subprocess
import sys
from zipfile import ZipFile

version = re.search(r'SR_VER_STR\s+"([\d.]+)"', (Path(__file__).resolve().parents[1] / 'src/version.h').read_text())[1]
payload = {
    'LICENSE', 'README.txt', 'StringRipper.exe', 'stringripper-cli.exe', 'regex-user-presets.ini',
    f'docs/RELEASE-{version}.md', 'docs/file-cli.md', 'docs/file-gui.md', 'docs/containers.md', 'docs/MACOS.md', 'docs/windows-setup.md',
    'amiga/StringRipper.guide', 'notices/psl_data.hpp', 'notices/PCRE2.md', 'notices/zlib.txt',
    'notices/Ancient.txt', 'notices/Ancient-bzip2.txt', 'notices/libarchive.txt',
}
plugins = {'$PLUGINSDIR/nsDialogs.dll', '$PLUGINSDIR/System.dll'}


def verify(sums, paths, folder):
    lines = sums.read_text(encoding='ascii').splitlines()
    if len(lines) != len(paths):
        raise ValueError(f'wrong manifest length in {sums}')
    expected = set(paths)
    for line in lines:
        digest, name = line.split('  ', 1)
        if name not in expected or sha256((folder / name).read_bytes()).hexdigest() != digest:
            raise ValueError(f'unexpected or changed file: {name}')
        expected.remove(name)


def check_links(folder):
    for name in sorted(payload):
        if not name.startswith('docs/') or not name.endswith('.md'):
            continue
        text = (folder / name).read_text(encoding='utf-8')
        for link in re.findall(r'\]\(([^)]+)\)', text):
            path = link.split('#', 1)[0]
            if not path or re.match(r'[a-zA-Z][\w+.-]*:', path):
                continue
            target = posixpath.normpath(posixpath.join(posixpath.dirname(name), path))
            if target not in payload or not (folder / target).is_file():
                raise ValueError(f'broken package link in {name}: {link}')


def inventory(folder):
    return {f.relative_to(folder).as_posix() for f in folder.rglob('*') if f.is_file()}


def check(archive, scratch):
    name = archive.stem
    if not re.fullmatch(r'StringRipper-\d+\.\d+\.\d+-windows-x64-files(?:-[a-z0-9]{1,16})?', name):
        raise ValueError('expected a Windows file package')
    setup = archive.with_name(name + '-setup.exe')
    verify(archive.with_suffix('.sha256'), {archive.name, setup.name}, archive.parent)
    print('both external SHA-256 values match')
    members = payload | {'SHA256SUMS'}
    if len({s.casefold() for s in members}) != len(members) or any(
            len(str(PureWindowsPath(path))) + 221 >= 260 for path in members):
        raise ValueError('ambiguous or long Windows destination')
    scratch.mkdir()
    folder = scratch / name
    with ZipFile(archive) as z:
        if sorted(z.namelist()) != sorted(f'{name}/{f}' for f in members):
            raise ValueError('unexpected ZIP layout')
        z.extractall(scratch)
    other = scratch / 'Setup files'
    subprocess.run(['7z', 'x', '-tNsis', '-o' + str(other), str(setup)], check=True,
                   stdout=subprocess.DEVNULL)
    if inventory(folder) != members or inventory(other) - plugins != members:
        raise ValueError('unexpected extracted files')
    for base in (folder, other):
        verify(base / 'SHA256SUMS', payload, base)
        check_links(base)
        if name.split('-')[1] != version:
            raise ValueError('package version differs from source')
        source = Path(__file__).resolve().parents[1] / 'amiga/StringRipper.guide'
        expected = source.read_bytes().replace(b'%VERSION%', version.encode('ascii'))
        if (base / 'amiga/StringRipper.guide').read_bytes() != expected:
            raise ValueError('stale or unresolved AmigaGuide')
    for path in members:
        if (folder / path).read_bytes() != (other / path).read_bytes():
            raise ValueError(f'setup differs from ZIP: {path}')
    print(f'{len(payload)} hashes in each extracted directory, {len(members)} identical files')


if __name__ == '__main__':
    if len(sys.argv) != 3:
        sys.exit('usage: windows_package.py ZIP NEW_SCRATCH_DIRECTORY')
    check(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
