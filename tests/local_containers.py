"""Synthetic, local-only container acceptance through the real CLI."""
from local_paths import Path, run, tempfile, json
from struct import pack
from zipfile import ZipFile, ZIP_DEFLATED


def crc16(data):
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xa001 if crc & 1 else 0)
    return crc


def lha(name, data):
    header = (b'-lh0-' + pack('<IIIBBB', len(data), len(data), 0, 32, 0, len(name))
              + name + pack('<H', crc16(data)))
    return bytes([len(header), sum(header) & 255]) + header + data + b'\0'


def scan(path, note=None):
    out = path.parent / 'output.json'
    result = run('--file', path, '--regex', 'TulipOrchid', '--format', 'json', '--out', out, expected=1 if note else 0)
    if note:
        assert note in result.stderr, result.stderr
    else:
        assert not result.stderr, result.stderr
    rows = json.loads(out.read_bytes())
    out.unlink()
    return [(row['source'], row['offset']) for row in rows]


def archives(root):
    path = root / 'Grüße 音.zip'
    data = b'---TulipOrchid'
    names = ['sub/音楽.txt', 'sub/Ä.txt', 'other/A\u0308.txt', 'other/e\u0301.txt']
    labels = ['sub/音楽.txt', 'sub/Ä.txt', 'other/Ä.txt', 'other/é.txt']
    with ZipFile(path, 'w', ZIP_DEFLATED) as z:
        for name in names:
            z.writestr(name, data)
    actual = sorted(scan(path))
    assert actual == sorted((str(path) + ' :: ' + name, 3) for name in labels), ascii(actual)
    good = path.read_bytes()
    unsupported = bytearray(good)
    unsupported[unsupported.index(b'PK\x01\x02') + 10] = 99
    path.write_bytes(unsupported)
    assert not scan(path, b'unsupported')
    path.write_bytes(good[:-3])
    assert not scan(path, b'damaged')
    with ZipFile(path, 'w', ZIP_DEFLATED) as z:
        z.writestr('large.txt', b'x' * (8*1024*1024 + 1))
        z.writestr('nested.lha', lha(b'inner.txt', data))
    assert not scan(path, b'skipped')
    with ZipFile(path, 'w') as z:
        for i in range(1025):
            z.writestr(str(i), data)
    assert not scan(path, b'limit')
    with ZipFile(path, 'w', ZIP_DEFLATED) as z:
        for i in range(4):
            z.writestr(str(i), bytes(8*1024*1024))
        z.writestr('beyond.txt', data)
    assert not scan(path, b'skipped')
    folder = root / 'folder'
    folder.mkdir()
    ordinary = folder / 'a.txt'
    ordinary.write_bytes(data)
    other = folder / 'b.zip'
    other.write_bytes(good)
    out = root / 'folder.json'
    run('--folder', folder, '--regex', 'TulipOrchid', '--format', 'json', '--out', out)
    assert {row['source'] for row in json.loads(out.read_bytes())} == {
        str(ordinary), *(str(other) + ' :: ' + name for name in labels)}
    out.unlink()
    skipped = run('--file', other, '--range-start', '1', '--regex', 'TulipOrchid',
                  '--out', out, expected=1)
    assert b'skipped' in skipped.stderr
    path = root / 'Blüten.lha'
    path.write_bytes(lha(b'flower.txt', data))
    assert scan(path) == [(str(path) + ' :: flower.txt', 3)]
    path.write_bytes(path.read_bytes()[:-6])
    assert not scan(path, b'damaged')


def image(fast):
    disk = bytearray(901120)
    disk[:4] = b'DOS' + bytes([fast])

    def block(number, words, name=b'', payload=b''):
        b = bytearray(512)
        for index, value in words.items():
            b[4*index:4*index+4] = pack('>I', value & 0xffffffff)
        if name:
            b[432:433+len(name)] = bytes([len(name)]) + name
        b[24:24+len(payload)] = payload
        total = sum(int.from_bytes(b[i:i+4], 'big') for i in range(0, 512, 4))
        b[20:24] = pack('>I', -total & 0xffffffff)
        disk[number*512:number*512+512] = b

    def slot(name):
        h = len(name)
        for c in name.upper():
            h = (h * 13 + c) & 2047
        return 6 + h % 72

    folder, filename = b'Garden', b'Bl\xfcte.txt'
    data = b'-' * 520 + b'TulipOrchid'
    block(880, {0: 2, 3: 72, slot(folder): 881, 127: 1}, b'Test')
    block(881, {0: 2, 1: 881, slot(filename): 882, 125: 880, 127: 2}, folder)
    block(882, {0: 2, 1: 882, 2: 2, 4: 883, 77: 883, 76: 884,
                81: len(data), 125: 881, 127: -3}, filename)
    for i in range(2):
        if fast:
            chunk = data[i*512:(i+1)*512]
            at = (883+i)*512
            disk[at:at+len(chunk)] = chunk
        else:
            chunk = data[i*488:(i+1)*488]
            block(883+i, {0: 8, 1: 882, 2: i+1, 3: len(chunk), 4: 0 if i else 884}, payload=chunk)
    return disk


def dms(disk, first, compress=False):
    # Stored or RLE tracks, with independent data, track-header and file-header CRCs.
    header = bytearray(54)
    header[:4] = b'DMS!'
    header[16:20] = pack('>HH', first, 41)
    output = header + pack('>H', crc16(header[4:]))
    for number in range(first, 42):
        data = disk[11264*number:11264*(number+1)]
        packed = data
        if compress:
            packed = bytearray()
            i = 0
            while i < len(data):
                count = 1
                while count < 254 and i+count < len(data) and data[i+count] == data[i]:
                    count += 1
                packed.extend([144, count, data[i]])
                i += count
        record = b'TR' + pack('>8H', number, 0, len(packed), len(data), len(data),
                              int(compress), sum(data) & 65535, crc16(packed))
        output += record + pack('>H', crc16(record)) + packed
    return output


def disks(root):
    for fast in [False, True]:
        raw = image(fast)
        for ext, payload in [('adf', raw), ('dms', dms(raw, 0))]:
            path = root / ('Ärger 音.' + ext)
            path.write_bytes(payload)
            assert scan(path) == [(str(path) + ' :: Garden/Blüte.txt', 520)]
            path.write_bytes(payload[:-31])
            assert not scan(path, b'damaged')
    path = root / 'ffs-no-boot.dms'
    path.write_bytes(dms(image(True), 40, compress=True))
    assert not scan(path, b'unsupported')
    path = root / 'partial.dms'
    path.write_bytes(dms(image(False), 40, compress=True))
    assert scan(path) == [(str(path) + ' :: Garden/Blüte.txt', 520)]
    bad = bytearray(path.read_bytes())
    bad[-1] ^= 1
    path.write_bytes(bad)
    assert not scan(path, b'damaged')
    path = root / 'invalid.adf'
    raw = image(False)
    raw[880*512+20] ^= 1
    path.write_bytes(raw)
    assert not scan(path, b'damaged')
    # Checksum-correct directory cycle must stop before revisiting a header.
    raw = image(True)
    pos = 881*512
    raw[pos+496:pos+500] = pack('>I', 881)
    check = int.from_bytes(raw[pos+20:pos+24], 'big')
    raw[pos+20:pos+24] = pack('>I', (check-881) & 0xffffffff)
    path.write_bytes(raw)
    result = run('--file', path, '--regex', 'TulipOrchid', '--out', root / 'cycle.txt')
    assert b'damaged' in result.stderr
    path.write_bytes(bytes(901120))
    assert not scan(path, b'unsupported')

if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as temp:
        archives(Path(temp))
        disks(Path(temp))
