"""Pack the x64 file edition. Setup builds require NSIS and 7-Zip."""
import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

root = Path(__file__).resolve().parents[1]
version = re.search(r'SR_VER_STR\s+"(\d+\.\d+\.\d+)"', (root / 'src/version.h').read_text())[1]


def manifest(files):
    return ''.join(f'{sha256(data).hexdigest()}  {path}\n'
                   for path, data in sorted(files.items())).encode('ascii')


def payload(build, notices, label):
    files = {f: (build / f).read_bytes() for f in ('StringRipper.exe', 'stringripper-cli.exe')}
    for path, data in files.items():
        pe = int.from_bytes(data[60:64], 'little')
        if data[:2] != b'MZ' or data[pe:pe+6] != b'PE\0\0\x64\x86':
            raise ValueError(f'expected x64 application: {path}')
    for f in ('LICENSE', 'regex-user-presets.ini', 'docs/file-cli.md', 'docs/file-gui.md',
              'docs/containers.md', 'docs/MACOS.md', 'docs/windows-setup.md', f'docs/RELEASE-{version}.md'):
        files[f] = (root / f).read_bytes()
    guide = 'amiga/StringRipper.guide'
    files[guide] = (root / guide).read_bytes().replace(b'%VERSION%', version.encode())
    for f in ('Ancient-bzip2.txt', 'Ancient.txt', 'libarchive.txt', 'zlib.txt'):
        files['notices/' + f] = (notices / f).read_bytes()
    files['notices/PCRE2.md'] = (root / 'third_party/pcre2/LICENCE.md').read_bytes() + b'\n' + (root / 'third_party/pcre2/deps/sljit/LICENSE').read_bytes()
    files['notices/psl_data.hpp'] = (root / 'src/psl_data.hpp').read_bytes()
    files['README.txt'] = (
        f'stringripper {label} for windows x64, file edition\r\n\r\n'
        'run stringripper.exe for the window. see docs/file-gui.md.\r\n'
        'use stringripper-cli.exe --help in a terminal. see docs/file-cli.md.\r\n'
        f'local files, zip, lha, adf and dms. see docs/RELEASE-{version}.md.\r\n'
        'keep exported files and workspaces outside the program folder.\r\n'
        'see docs/windows-setup.md for upgrades, backups and manual removal.\r\n'
    ).encode()
    if any(not data for data in files.values()):
        raise ValueError('empty package input')
    files['SHA256SUMS'] = manifest(files)
    return files


def make_zip(files, name):
    buf = BytesIO()
    with ZipFile(buf, 'w') as out:
        for path, data in sorted(files.items()):
            entry = ZipInfo(f'{name}/{path}')
            entry.create_system = 0
            entry.external_attr = 32
            out.writestr(entry, data, compress_type=ZIP_DEFLATED)
    with ZipFile(buf) as check:
        if len(check.infolist()) != len(files) or any(
                check.read(f'{name}/{path}') != data for path, data in files.items()):
            raise RuntimeError('ZIP payload mismatch')
    return buf.getvalue()


def setup_input(files):
    commands = []
    for path in sorted(files):
        if not re.fullmatch(r'[\w.-]+(/[\w.-]+)*', path, re.ASCII) or '..' in path.split('/'):
            raise ValueError(f'invalid payload path: {path}')
        rel = PureWindowsPath(path)
        folder = '' if len(rel.parts) == 1 else '\\' + str(rel.parent)
        commands.extend([f'SetOutPath "$INSTDIR{folder}"', 'IfErrors install_failed',
                         f'File "payload\\{rel}"', 'IfErrors install_failed'])
    return '\n'.join(commands) + '\n'


def make_setup(files, tag, output, work):
    for path, data in files.items():
        dst = work / 'payload' / path
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
    (work / 'payload.nsh').write_text(setup_input(files), encoding='ascii')
    shutil.copyfile(root / 'tools/windows_files.nsi', work / 'windows_files.nsi')
    subprocess.run(['makensis', '-V3', '-NOCD', f'-DVERSION={version}', f'-DBUILD={tag}',
                    f'-DOUTPUT={output}', 'windows_files.nsi'], cwd=work, check=True)
    subprocess.run(['7z', 'x', '-tNsis', '-oextracted', output], cwd=work, check=True, stdout=subprocess.DEVNULL)
    extracted = work / 'extracted'
    plugins = {'$PLUGINSDIR/System.dll', '$PLUGINSDIR/nsDialogs.dll'}
    actual = {f.relative_to(extracted).as_posix(): f.read_bytes()
              for f in extracted.rglob('*') if f.is_file() and f.relative_to(extracted).as_posix() not in plugins}
    if actual != files:
        raise RuntimeError(f'Setup payload mismatch, differing paths: {sorted(actual.keys() ^ files.keys())}')
    print(f'{len(files)} identical ZIP and setup files including SHA256SUMS')
    return (work / output).read_bytes()


def package(build, notices, destination, setup=None):
    if setup is not None and not re.fullmatch('[a-z0-9]{1,16}', setup):
        raise ValueError('use 1 to 16 lowercase ASCII letters or digits for the build label')
    suffix = f'-{setup}' if setup and setup != 'files' else ''
    name = f'StringRipper-{version}-windows-x64-files{suffix}'
    zip_name, exe_name, sums = name + '.zip', name + '-setup.exe', name + '.sha256'
    outputs = [zip_name, sums] + ([exe_name] if setup else [])
    if any((destination / path).exists() or (destination / path).is_symlink() for path in outputs):
        raise FileExistsError('Choose a new destination.')
    if setup:
        config = (build / 'CMakeCache.txt').read_text(encoding='utf-8').splitlines()
        for option in ('SR_FILES_ONLY:BOOL=ON', 'CMAKE_BUILD_TYPE:STRING=Release'):
            if option not in config:
                raise ValueError(f'expected file-only Release build with {option}')
    files = payload(build, notices, version + suffix)
    result = {zip_name: make_zip(files, name)}
    destination.mkdir(parents=True, exist_ok=True)
    if setup:
        work = Path(tempfile.mkdtemp(prefix='sr-setup-', dir=destination.parent)).resolve()
        print(f'Setup staging: {work}', flush=True)
        result[exe_name] = make_setup(files, setup, exe_name, work)
    result[sums] = manifest(result)
    for path, data in result.items():
        with (destination / path).open('xb') as out:
            out.write(data)
        if (destination / path).read_bytes() != data:
            raise RuntimeError(f'package write failed: {path}')
    print(result[sums].decode().strip())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('release_dir', type=Path)
    parser.add_argument('notices_dir', type=Path)
    parser.add_argument('destination', type=Path)
    parser.add_argument('--setup', metavar='BUILD', help='use files for the release name, or a test label. also compile and extract-check an offline installer')
    args = parser.parse_args()
    package(args.release_dir, args.notices_dir, args.destination, args.setup)
