"""Run with python tests/local_paths.py path/to/StringRipper.exe."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def run(*args, expected=0):
    result = subprocess.run([sys.argv[1], *args], capture_output=True, timeout=20,
                            creationflags=subprocess.DETACHED_PROCESS if os.name == 'nt' else 0)
    assert result.returncode == expected, (result.returncode, result.stderr)
    return result


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as temp:
        base = Path(temp) / 'Ärger 音楽'
        folder = base / '曲'
        folder.mkdir(parents=True)
        source = folder / 'Ö 音.txt'
        source.write_bytes(b'TulipOrchid')
        output = base / 'Grüße 曲.json'
        options = ['--regex', 'TulipOrchid', '--format', 'json']
        for flag, path in [('--file', source), ('--folder', folder)]:
            result = run(flag, path, *options, '--out', output)
            rows = json.loads(output.read_bytes())
            listed, = folder.iterdir()
            expected = source if flag == '--file' else listed
            assert len(rows) == 1 and rows[0]['source'] == str(expected) and rows[0]['value'] == 'TulipOrchid'
            output.unlink()
            assert str(output).encode() in result.stdout
        marks = base / 'combining'
        marks.mkdir()
        for name in ('雪.txt', 'x\u0301.txt'):
            (marks / name).write_bytes(b'TulipOrchid')
        for pattern, name in [('?.txt', '雪.txt'), ('??.txt', 'x\u0301.txt')]:
            rows = json.loads(run('--folder', marks, '--include', pattern, *options).stdout)
            assert [r['source'] for r in rows] == [str(marks / name)]
        missing = base / 'fehlt 歌.txt'
        assert str(missing).encode() in run('--file', missing, *options, expected=2).stderr
        assert str(missing).encode() in run('--file', source, *options, '--out', missing / 'ü.json', expected=2).stderr
