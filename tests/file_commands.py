"""Exercise file commands through the installed entry point, using temporary inputs."""
import csv
import errno
import io
import json
import os
from pathlib import Path
import signal
import sqlite3
import subprocess
import sys
import tempfile
import time

cli = Path(sys.argv[1]).resolve()
flags = subprocess.DETACHED_PROCESS if os.name == 'nt' else 0


def run(*args, expected=0):
    p = subprocess.run([cli, '--cli', *args], capture_output=True, timeout=30, creationflags=flags)
    assert p.returncode == expected, (args, p.returncode, p.stderr)
    if expected == 2:
        assert p.stderr and not p.stdout, (args, p.stderr)
    return p


def break_console():
    # The child has a dedicated console group. Only it receives the signal.
    doc = Path('live.txt')
    doc.write_bytes(b'https://garden.example.org/iris')
    p = subprocess.Popen([cli, '--cli', '--file', doc, '--live', '10'],
                         creationflags=subprocess.CREATE_NEW_PROCESS_GROUP,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        assert json.loads(p.stdout.readline())['pass'] == 1
        p.send_signal(signal.CTRL_BREAK_EVENT)
        out, err = p.communicate(timeout=5)
        assert p.returncode == 130 and not out, (p.returncode, out, err)
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()


def interrupt_file(big):
    # Opening the rules pipe tells us the CLI has installed its signal handler.
    gate = Path('ready.fifo')
    os.mkfifo(gate, 0o600)
    cmd = [cli, '--threads', '1', '--file', big, '--ignore-file', gate, '--out', 'cancel.txt']
    with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as p:
        try:
            deadline = time.monotonic() + 10
            while True:
                try:
                    writer = os.open(gate, os.O_WRONLY | os.O_NONBLOCK)
                    break
                except OSError as e:
                    if e.errno != errno.ENXIO or p.poll() is not None or time.monotonic() >= deadline:
                        raise
                    time.sleep(.005)
            os.close(writer)
            p.send_signal(signal.SIGINT)
            out, err = p.communicate(timeout=30)
            assert p.returncode == 130 and not out and not Path('cancel.txt').exists(), (p.returncode, err)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()


def check():
    assert b'StringRipper ' in run('--version').stdout
    assert b'--inspect' in run('--help').stdout
    assert b'fileurl' in run('--list-presets').stdout
    root = Path('Garten 音')
    root.mkdir()
    doc = root / 'Grün.txt'
    url = 'https://a.example.org/rose'
    doc.write_text(f'{url}\n{url}\nhttps://b.example.org/tulip\n', encoding='utf8')
    args = ['--file', doc]
    data = run(*args, '--format', 'json', '--by-site', '--filter', 'ROSE')
    hits = json.loads(data.stdout)
    assert len(hits) == 2 and hits[0]['group'] == 'example.org'
    assert hits[0]['offset'] == 0 and hits[1]['offset'] > 0
    assert run(*args, '--format', 'values', '--filter', 'rose').stdout == (url + '\n').encode()
    assert run(*args, '--format', 'list', '--filter', 'rose').stdout.count(url.encode()) == 1
    assert b'3 findings' in run(*args, '--format', 'stats').stdout
    for value in ('Grün', 'a.example.org', hits[0]['encoding']):
        assert len(json.loads(run(*args, '--filter', value, '--format', 'json').stdout)) >= 2
    rules = root / 'rules'
    rules.write_bytes(b'# hidden\r\n*rose*\r\n')
    assert b'rose' not in run(*args, '--ignore-file', rules).stdout
    csv_data = run(*args, '--format', 'csv').stdout
    assert len(list(csv.DictReader(io.StringIO(csv_data.decode())))) == 3
    assert run('--folder', root, '--include', '*.unused', '--format', 'json', expected=1).stderr == b''
    dashed = Path('--user-preset')
    dashed.write_bytes(b'TulipOrchid Tulip')
    assert run('--regex', 'Tulip', '--whole-word', '--format', 'values', '--', dashed).stdout == b'Tulip\n'
    assert json.loads(run('--regex', 'Tulip', '--whole-word', '--format', 'json', '--', dashed).stdout)[0]['offset'] == 12

    dest = root / 'Ausgabe 曲.csv'
    run(*args, '--out', dest, '--format', 'csv')
    run(*args, '--out', dest, expected=2)
    assert dest.read_bytes() == csv_data
    before = doc.read_bytes()
    run(*args, '--out', doc, expected=2)
    run(*args, '--save-session', 'bad', '--db', doc, expected=2)
    assert before == doc.read_bytes()
    for bad in (['--inspect', '1', '--length', '0'], ['--range-start', '4', '--range-end', '2'],
                ['--max-size', '1', '--min-size', '2'], ['--out', 'a', '--out', 'b'],
                ['--open-session', '0'], ['--list-jobs'], ['--petscii', 'mixed'],
                ['--filter'], ['--db', 'db', '--format', 'sqlite', '--out', 'a']):
        run(*args, *bad, expected=2)
    assert not list(root.glob('*.part-*'))

    pet = root / 'bytes.bin'
    pet.write_bytes(b'zA\xc1\r')
    preview = run('--file', pet, '--inspect', '0x1', '--length', '3', '--petscii', 'mixed').stdout.decode()
    assert '000000000001' in preview and '41 C1 0D' in preview and preview.endswith('aA·\n')
    assert '♠' in run('--file', pet, '--inspect', '0', '--petscii', 'upper').stdout.decode()

    db = root / 'Grüße 曲.sqlite'
    opt = ['--db', db]
    run(*opt, '--list-sessions', expected=2)
    assert not db.exists()
    run(*args, *opt, '--save-session', 'bad', '--out', db, expected=2)
    assert not db.exists()
    unrelated = root / 'different.sqlite'
    with sqlite3.connect(unrelated) as connection:
        connection.execute("CREATE TABLE flowers(id INTEGER)")
    connection.close()
    original = unrelated.read_bytes()
    run(*args, '--db', unrelated, '--save-session', 'bad', expected=2)
    assert unrelated.read_bytes() == original
    saved = run(*args, *opt, '--save-session', 'V1', '--save-job', 'flowers', '--format', 'json')
    assert b'session 1' in saved.stderr and len(json.loads(saved.stdout)) == 3
    run(*args, *opt, '--save-job', 'flowers', '--filter', 'rose', expected=2)
    for bad in (['--live', '0'], ['--live', '3601'], ['--new-only'], ['--passes', '2'],
                ['--live', '1', '--out', 'new'], ['--live', '2', '--format', 'csv']):
        run(*args, *bad, expected=2)
    live = run(*opt, '--run-job', 'flowers', '--live', '1', '--passes', '2', '--new-only')
    first, second = map(json.loads, live.stdout.splitlines())
    assert first['pass'] == 1 and first['added'] == 3 and first['rows'] == json.loads(saved.stdout)
    assert second == {'pass': 2, 'added': 0, 'removed': 0, 'unchanged': 3, 'rows': []}
    doc.write_bytes(before + b'https://a.example.org/lily\n')
    run(*opt, '--run-job', 'flowers', '--save-session', 'V2')
    assert b'V2' in run(*opt, '--list-sessions').stdout
    assert run(*opt, '--open-session', '1', '--format', 'json').stdout == saved.stdout
    assert b'lily' in run(*opt, '--new-since', '1', '--open-session', '2').stdout
    delta = json.loads(run(*opt, '--compare-sessions', '1', '2', '--format', 'json').stdout)
    assert len(delta['added']) == 1 and not delta['removed']
    run(*opt, '--favorite', doc)
    assert str(doc).encode() in run(*opt, '--favorites').stdout
    run(*opt, '--unfavorite', doc)
    assert not run(*opt, '--favorites').stdout
    copy = root / 'fresh.db'
    run(*args, '--format', 'sqlite', '--out', copy)
    contents = copy.read_bytes()
    run(*args, '--format', 'sqlite', '--out', copy, expected=2)
    assert contents == copy.read_bytes()
    assert b'lily' in run('--db', copy, '--open-session', '1').stdout

    marker = b'https://a.example.org/edge'
    big = Path('edge.bin')
    with big.open('wb') as f:
        for i in range(1, 7):
            f.seek(i * 1048576 - 7)
            f.write(marker + b' ')
    payloads = [run('--file', big, '--threads', str(n), '--format', 'json').stdout for n in (1, 2, 4)]
    assert len(set(payloads)) == 1
    assert [r['offset'] for r in json.loads(payloads[0])] == [i * 1048576 - 7 for i in range(1, 7)]
    race = [subprocess.Popen([cli, '--file', doc, '--format', 'json', '--out', 'race.json'],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, creationflags=flags) for _ in range(2)]
    for p in race:
        p.communicate(timeout=30)
    assert sorted(p.returncode for p in race) == [0, 2]
    assert len(json.loads(Path('race.json').read_bytes())) == 4
    if os.name == 'nt' and cli.name.lower() == 'stringripper-cli.exe':
        subprocess.run([sys.executable, '-B', Path(__file__).resolve(), cli, '--break-console'],
                       creationflags=subprocess.CREATE_NO_WINDOW, timeout=15, check=True)
    if os.name == 'posix':
        (root / 'link.txt').symlink_to(doc.name)
        assert len(json.loads(run('--folder', root, '--include', '*.txt', '--format', 'json').stdout)) == 4
        if Path('/dev/full').exists():
            with open('/dev/full', 'wb') as full:
                assert subprocess.run([cli, '--file', doc], stdout=full, stderr=subprocess.PIPE).returncode == 2
        p = subprocess.Popen([cli, '--file', doc, '--live', '10'],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        assert json.loads(p.stdout.readline())['pass'] == 1
        p.send_signal(signal.SIGINT)
        out, err = p.communicate(timeout=3)
        assert p.returncode == 130 and not out
        with big.open('ab') as f:
            f.truncate(128 << 20)
        interrupt_file(big)
    assert not list(Path('.').rglob('*.part-*'))


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        previous = Path.cwd()
        try:
            os.chdir(work)
            if sys.argv[2:] == ['--break-console']:
                break_console()
            else:
                check()
        finally:
            os.chdir(previous)
    print('file commands passed')
