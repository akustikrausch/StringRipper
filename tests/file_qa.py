"""Run file-only acceptance in a fresh directory on the selected build drive."""
import csv
import io
import json
import os
from pathlib import Path
import signal
import sqlite3
import subprocess as sub
import sys
import tempfile
import time
from zipfile import ZipFile, ZIP_DEFLATED

exe = Path(sys.argv[1]).resolve()
windows = os.name == 'nt'
flags = sub.CREATE_NO_WINDOW if windows else 0
checks = 0


def run(*args, rc=0):
    global checks
    p = sub.run([exe, '--cli', *args], capture_output=True, timeout=30, creationflags=flags)
    assert p.returncode == rc, (args[:6], p.returncode, p.stderr)
    if rc == 2:
        assert not p.stdout and p.stderr, (args[:6], p.stdout[:120], p.stderr)
    checks += 1
    return p


def check():
    assert b'--live' in run('--help').stdout
    assert b'StringRipper ' in run('--version').stdout
    folder = Path('Schnee 雪')
    folder.mkdir()
    text = 'https://a.example.org/rose\nhttps://b.example.org/tulip\n'
    doc = folder / '音.txt'
    doc.write_bytes(text.encode())
    (folder / 'é.txt').write_bytes(text.encode())
    (folder / '🌷.txt').write_bytes(text.encode())
    (folder / 'aa.txt').write_bytes(text.encode())
    single = ['--file', doc]
    many = ['--folder', folder]
    js = ['--format', 'json']
    for args in (['--file', folder], ['--folder', doc], ['--file', 'fehlt 曲.txt'],
                 [*single, '--max-size', '0'], [*single, '--modified-before', '0'],
                 [*single, '--inspect', '9999'], [*single, '--length', '12'],
                 [*single, '--range-start', '4', '--range-end', '2'],
                 [*single, '--out', 'a', '--out', 'b'], [*single, '--ignore-file', 'missing']):
        run(*args, rc=2)
    # Compare the exact directory spellings, including decomposed names.
    def glob_rows(flag, pattern, width):
        rows = json.loads(run(*many, flag, pattern, *js).stdout)
        actual = sorted(Path(row['source']).name for row in rows)
        wanted = sorted(p.name for p in folder.iterdir() if len(p.stem) == width)
        assert wanted and actual == sorted(wanted * 2), (actual, wanted)

    glob_rows('--include', '?.txt', 1)
    glob_rows('--include', '??.txt', 2)
    glob_rows('--exclude', '?.txt', 2)
    rules = Path('Règles.txt')
    rules.write_bytes('a.example.org\r\n'.encode('utf-8-sig'))
    filtered = json.loads(run(*single, '--ignore-file', rules, '--by-site', *js).stdout)
    assert len(filtered) == 1 and filtered[0]['group'] == 'example.org' and 'tulip' in filtered[0]['value']
    assert json.loads(run(*single, '--by-site', '--ignore', 'a.example.org', *js).stdout) == filtered
    assert json.loads(run(*single, '--filter', 'absent', *js, rc=1).stdout) == []
    dash = Path('--garden')
    dash.write_bytes(text.encode())
    assert len(json.loads(run(*js, '--', dash).stdout)) == 2
    for fmt in ['txt', 'json', 'csv', 'list', 'values', 'stats']:
        dest = Path('Sortie 雪.' + fmt)
        args = [*single, '--format', fmt]
        expected = run(*args).stdout
        run(*args, '--out', dest)
        run(*args, '--out', dest, rc=2)
        assert expected and dest.read_bytes() == expected
        if fmt == 'csv':
            assert {r['source'] for r in csv.DictReader(io.StringIO(expected.decode()))} == {str(doc)}
    run(*single, '--out', doc, rc=2)
    run(*single, '--out', folder, rc=2)
    assert doc.read_bytes() == text.encode()
    race = [sub.Popen([exe, '--cli', *single, *js, '--out', 'race.json'],
                      stdout=sub.PIPE, stderr=sub.PIPE, creationflags=flags) for _ in range(2)]
    for p in race:
        p.communicate(timeout=30)
    assert sorted(p.returncode for p in race) == [0, 2]
    assert len(json.loads(Path('race.json').read_bytes())) == 2
    print('selection, Unicode, filtering, six text exports and writer collision passed', flush=True)

    note = Path('Beet 🌷.txt')
    note.write_text('ABC TulipOrchid Tulip TKT-123456\n', encoding='utf-8')
    ini = Path(__file__).resolve().parents[1] / 'regex-user-presets.ini'
    matches = run(note, '--presets-file', ini, '--user-preset', 'Support ticket IDs', *js)
    assert [r['value'] for r in json.loads(matches.stdout)] == ['TKT-123456']
    assert run(note, '--regex', 'tulip', '--icase', '--whole-word', '--format', 'values').stdout == b'Tulip\n'
    run(note, '--regex', '(', '--out', 'invalid.txt', rc=2)
    assert not Path('invalid.txt').exists()
    preview = run(note, '--inspect', '0x0', '--length', '3', '--petscii', 'mixed').stdout.decode()
    assert '41 42 43' in preview and preview.endswith('ABC  abc\n'), preview
    ranged = run(*single, '--range-start', str(text.index('https:', 1)), *js)
    assert [row['offset'] for row in json.loads(ranged.stdout)] == [text.index('https:', 1)]
    assert run(*single, '--scheme', 'http', rc=1).stderr == b''
    assert len(json.loads(run(*many, '--min-size', str(len(text)), '--max-size', str(len(text)), *js).stdout)) == 8
    live = run(*single, '--live', '1', '--new-only', '--passes', '2')
    first, second = map(json.loads, live.stdout.splitlines())
    assert len(first['rows']) == 2 and second['unchanged'] == 2 and not second['rows']
    assert not run('--file', 'kein Winter.txt', rc=2).stdout
    empty = Path('keep.txt')
    empty.touch()
    assert json.loads(run('--file', empty, *js, rc=1).stdout) == []
    run(*single, '--db', empty, '--save-session', 'bad', rc=2)
    assert empty.read_bytes() == b''
    fail = ['--db', 'absent.db', '--save-session', 'bad', '--save-job', 'bad']
    run(*single, *fail, '--out', 'missing/result.csv', rc=2)
    assert not Path('absent.db').exists()
    run(*single, '--format', 'sqlite', '--out', 'standalone.db', '--save-job', 'bad', rc=2)
    assert not Path('standalone.db').exists() and not Path('stringripper-sessions.sqlite').exists()
    Path('x').write_bytes(text.encode())
    run(*(['x'] * 1025), '--save-job', 'long', '--db', 'large.db', rc=2)
    assert not Path('large.db').exists()
    db = Path('Fleurs 音.db')
    opts = ['--db', db]
    run(*single, *opts, '--save-session', 'by site', '--by-site', '--save-job', 'both')
    run(*opts, '--run-job', 'both', '--save-session', 'by host')
    run(*single, *opts, '--save-session', 'duplicate', '--save-job', 'both', '--out', 'dup.txt', rc=2)
    assert not Path('dup.txt').exists()
    assert len(run(*opts, '--list-sessions').stdout.splitlines()) == 2
    assert json.loads(run(*opts, '--open-session', '1', '--ignore', 'a.example.org', *js).stdout) == filtered
    assert json.loads(run(*single, *opts, '--by-site', '--new-since', '1', *js, rc=1).stdout) == []
    delta = run(*opts, '--compare-sessions', '1', '2', '--by-site', *js)
    assert json.loads(delta.stdout) == {'added': [], 'removed': []}
    run(*single, '--format', 'sqlite', '--out', 'standalone.db')
    run(*single, '--format', 'sqlite', '--out', 'standalone.db', rc=2)
    assert len(json.loads(run('--db', 'standalone.db', '--open-session', '1', *js).stdout)) == 2
    print('workspace validation, grouped comparisons and standalone SQLite passed', flush=True)

    for order, mark in [('le', b'\xff\xfe'), ('be', b'\xfe\xff')]:
        path = Path('Block ' + order + '.txt')
        line = 'hi TulipOrchid x\n'
        at = (1 << 20) - 12
        block = ' ' * ((at - 2) // 2) + line + (' ' * 36000) + line
        path.write_bytes(mark + block.encode('utf-16-' + order))
        result = json.loads(run('--file', path, '--regex', 'TulipOrchid', *js).stdout)
        assert [x['offset'] for x in result] == [at + 6, at + 6 + 2 * (len(line) + 36000)], result
    print('UTF-16LE/BE windows passed', flush=True)

    if '--archives' in sys.argv[3:]:
        archive = Path('Bäume 雪.zip')
        files = {}
        for order, mark in [('le', b'\xff\xfe'), ('be', b'\xfe\xff')]:
            path = Path('Winter ' + order + '.txt')
            path.write_bytes(mark + 'hi TulipOrchid x\n'.encode('utf-16-' + order))
            files[order + '/猫.txt'] = path
        regex = ['--regex', 'TulipOrchid', *js]
        with ZipFile(archive, 'x', ZIP_DEFLATED) as z:
            for name, path in files.items():
                z.writestr(name, path.read_bytes())
            z.writestr('other/texte.txt', b'---TulipOrchid')
        result = run('--file', archive, *regex)
        assert not result.stderr, result.stderr
        hits = json.loads(result.stdout)
        assert len(hits) == 3, hits
        for name, path in files.items():
            direct = json.loads(run('--file', path, *regex).stdout)
            member = [x for x in hits if x['source'] == f'{archive} :: {name}']
            assert len(member) == len(direct) == 1, (member, direct)
            assert member[0]['offset'] == 8, member
            assert dict(member[0], source=str(path)) == direct[0]
        from local_containers import lha
        packed = Path('Fleurs 春.lha')
        packed.write_bytes(lha(b'flower.txt', files['le/猫.txt'].read_bytes()))
        rows = json.loads(run('--file', packed, *regex).stdout)
        assert len(rows) == 1 and rows[0]['offset'] == 8 and rows[0]['source'].endswith(' :: flower.txt')
        truncated = Path('incomplete.zip')
        truncated.write_bytes(archive.read_bytes()[:-4])
        assert b'damaged' in run('--file', truncated, *regex, rc=1).stderr
        partial = Path('partial.zip')
        with ZipFile(partial, 'x') as z:
            z.writestr('NUL.txt', b'xxx\0TulipOrchid')
            z.writestr('good.txt', b'xxx TulipOrchid')
        p = run('--file', partial, *regex)
        assert b'skipped' in p.stderr and len(json.loads(p.stdout)) == 1
        assert b'skipped' in run('--file', archive, *regex, '--range-start', '2', rc=1).stderr
        print('LhA and ZIP Unicode names, UTF-16LE/BE offsets, truncation and partial warning passed', flush=True)

    if not windows or exe.name.lower() == 'stringripper-cli.exe':
        child = sub.run([sys.executable, '-B', Path(__file__).resolve(), exe, Path.cwd(),
                         '--interrupt', *sys.argv[3:]], capture_output=True, creationflags=flags, timeout=35)
        assert child.returncode == 0, child.stderr
        print(child.stdout.decode('ascii').strip(), flush=True)
    assert not list(Path.cwd().rglob('*.part-*'))
    print(exe.name, checks, 'CLI commands passed', flush=True)


def interrupt():
    db = Path('Fleurs 音.db')
    sig = signal.CTRL_BREAK_EVENT if windows else signal.SIGINT
    group = sub.CREATE_NEW_PROCESS_GROUP if windows else 0
    args = [exe, '--cli', '--file', Path('Schnee 雪') / '音.txt']
    with sub.Popen([*args, '--live', '10'], creationflags=group, stdout=sub.PIPE, stderr=sub.PIPE) as p:
        assert json.loads(p.stdout.readline())['pass'] == 1
        p.send_signal(sig)
        assert p.communicate(timeout=4)[0] == b'' and p.returncode == 130
    if '--archives' in sys.argv[3:]:
        archive = Path('live-garden.zip')
        with ZipFile(archive, 'x', ZIP_DEFLATED) as z:
            for i in range(5):
                z.writestr(f'{i}.txt', b'The garden flowers. Spring rain.\n' * 125000)
        folder = Path('live-gardens')
        folder.mkdir()
        packed = archive.read_bytes()
        for i in range(8):
            (folder / f'{i}.zip').write_bytes(packed)
        scan = [exe, '--cli', '--threads', '1', '--folder', folder, '--out', 'stop.json', '--format', 'json']
        with sub.Popen(scan, creationflags=group, stdout=sub.PIPE, stderr=sub.PIPE) as p:
            time.sleep(.10)
            assert p.poll() is None, 'archive search finished before interruption'
            p.send_signal(sig)
            out, err = p.communicate(timeout=10)
            assert p.returncode == 130 and not out and not Path('stop.json').exists(), (p.returncode, err)
        print('archive scan interrupted before publication')
    for with_session in [True, False]:
        interrupt_save(db, args, sig, group, with_session)
    print('live and both contended saves interrupted, no extra session, job or export', flush=True)


def interrupt_save(db, args, sig, group, with_session):
    conn = sqlite3.connect(db)
    try:
        conn.execute('BEGIN IMMEDIATE')
        save = ['--db', db, '--save-job', 'cancel', '--out', 'cancel.txt']
        if with_session:
            save.extend(['--save-session', 'cancel'])
        with sub.Popen([*args, *save], creationflags=group, stdout=sub.PIPE, stderr=sub.PIPE) as p:
            deadline = time.monotonic() + 4
            while not list(Path.cwd().glob('cancel.txt.part-*')) and p.poll() is None and time.monotonic() < deadline:
                time.sleep(.01)
            assert list(Path.cwd().glob('cancel.txt.part-*'))
            time.sleep(.1)
            p.send_signal(sig)
            time.sleep(.1)
            conn.rollback()
            out, err = p.communicate(timeout=7)
            assert p.returncode == 130 and not out, (p.returncode, out, err)
        assert conn.execute('SELECT count(*) FROM sessions').fetchone()[0] == 2
        assert conn.execute('SELECT count(*) FROM jobs').fetchone()[0] == 1
        assert not Path('cancel.txt').exists()
    finally:
        conn.close()


if __name__ == '__main__':
    if not __debug__:
        sys.exit('file acceptance requires assertions enabled')
    parent = Path(sys.argv[2]).resolve()
    if '--interrupt' in sys.argv[3:]:
        os.chdir(parent)
        interrupt()
    else:
        os.chdir(tempfile.mkdtemp(prefix='sr-file-qa-', dir=parent))
        check()
