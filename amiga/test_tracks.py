"""Small unencrypted disk images for comparing the file readers."""
from bisect import bisect_right
from itertools import groupby
from struct import pack

from local_containers import crc16


def runs(data):
    out = bytearray()
    for symbol, group in groupby(data):
        count = len(list(group))
        if count > 254:
            out.extend((144, 255, symbol, count >> 8, count & 255))
        elif count > 3:
            out.extend((144, count, symbol))
        else:
            out.extend((b"\x90\0" if symbol == 144 else bytes([symbol]))*count)
    return bytes(out)


class Deep:
    """Encode the test symbols with a sorted tree of adjacent pairs."""

    def __init__(self):
        self.nodes = list(range(314))
        self.weights = [1]*314
        self.build()

    def build(self):
        for i in range(0, 626, 2):
            weight = self.weights[i]+self.weights[i+1]
            pos = bisect_right(self.weights, weight)
            self.weights.insert(pos, weight)
            self.nodes.insert(pos, (i, i+1))

    def encode(self, symbol):
        bits = ""
        pos = self.nodes.index(symbol)
        while pos != 626:
            bits = str(pos%2) + bits
            pos = self.nodes.index((pos & ~1, pos | 1))
        if self.weights[-1] >= 32768:
            leaves = [(sym, (weight+1)//2) for sym, weight in zip(self.nodes, self.weights)
                      if isinstance(sym, int)]
            self.nodes, self.weights = map(list, zip(*leaves))
            self.build()
        pos = self.nodes.index(symbol)
        while pos != 626:
            last = bisect_right(self.weights, self.weights[pos])-1
            self.nodes[pos], self.nodes[last] = self.nodes[last], self.nodes[pos]
            self.weights[last] += 1
            pos = self.nodes.index((last & ~1, last | 1))
        self.weights[pos] += 1
        return bits


def encode(data, method, tree, fresh):
    pieces = []
    if method >= 5 and fresh:
        pieces.append(f"{257:09b}"+f"{8:05b}"*255+f"{9:05b}"*2+"0"*10)
    i = 0
    while i < len(data):
        c = data[i]
        repeat = i and data[i:i+3] == data[i-1:i]*3
        if repeat:
            if method == 2:
                code = "001"+"0"*8
            elif method == 3:
                code = "0"*15
            elif method == 4:
                code = tree.encode(256) + "0"*11
            else:
                code = "1"*9
            i += 3
        else:
            if method <= 3:
                code = "1"+f"{c:08b}"
            elif method == 4:
                code = tree.encode(c)
            else:
                code = f"{c:08b}" if c < 255 else "111111110"
            i += 1
        pieces.append(code)
    bits = "".join(pieces)
    bits += "0" * (-len(bits) % 8)
    return int(bits, 2).to_bytes(len(bits)//8, "big")


def packed_disk(raw, method, through=41, solid=True, hd=False):
    tracks = bytearray()
    size = 22528 if hd else 11264
    tree = Deep()
    for number in range(through+1):
        block = bytes(raw[number*size:(number+1)*size])
        assert len(block) == size
        # Keep a few repeated bytes for a distance-one copy, then use RLE.
        plain = block[:20] + runs(block[20:])
        assert 144 not in block[:20]
        fresh = not solid or not number
        if fresh and method == 4:
            tree = Deep()
        payload = encode(plain, method, tree, fresh)
        flags = int(solid) | (4 if method >= 5 else 0) | (2 if method >= 5 and fresh else 0)
        head = b"TR"+pack(">5HBBHH", number, 0, len(payload), len(plain), size,
                          flags, method, sum(block) & 65535, crc16(payload))
        tracks.extend(head+pack(">H", crc16(head))+payload)
    header = bytearray(54)
    header[:4] = b"DMS!"
    if hd:
        header[11] = 16
    header[16:20] = pack(">HH", 0, through)
    header[21:24] = len(tracks).to_bytes(3, "big")
    header[25:28] = ((through+1)*size).to_bytes(3, "big")
    header[52:54] = pack(">H", method)
    return header+pack(">H", crc16(header[4:]))+tracks


def high_density(raw):
    hd = bytearray(len(raw)*2)
    hd[:4] = raw[:4]
    for i in range(5):
        old = 512*(880+i)
        data = bytearray(raw[old:old+512])
        if i < 3 or not raw[3]:
            for n in list(range(5))+list(range(6, 78))+[124,125,126]:
                value = int.from_bytes(data[4*n:4*n+4], "big")
                if 880 <= value <= 884:
                    data[4*n:4*n+4] = pack(">I", value+880)
            data[20:24] = bytes(4)
            total = sum(int.from_bytes(data[k:k+4], "big") for k in range(0,512,4))
            data[20:24] = pack(">I", -total & 0xffffffff)
        at = (1760+i)*512
        hd[at:at+512] = data
    return hd
