#!/usr/bin/env python3
"""Make local 68k test files, run the portable core, or check a returned Amiga drawer."""
import argparse
import hashlib
import io
import json
from pathlib import Path
from struct import pack
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_STORED, ZIP_DEFLATED

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here.parent / "tests"))
from local_containers import crc16, dms, image, lha
from test_tracks import high_density, packed_disk


def stream_zip(files, stream=False):
    class Output(io.BytesIO):
        def seek(self, *args):
            raise io.UnsupportedOperation()

    data = Output() if stream else io.BytesIO()
    with ZipFile(data, "w") as archive:
        for name, body, method in files:
            meta = ZipInfo(name)
            meta.create_system = 0
            archive.writestr(meta, body, method)
        if stream:
            archive.comment = b"Local flowers " * 120
    return data.getvalue()


def level_one(name, data):
    extra = b"\x02Garden\xff\0\0"
    header = (b"-lh0-" + pack("<IIIBBB", len(data) + len(extra), len(data), 0, 32, 1, len(name))
              + name + pack("<HBH", crc16(data), 65, len(extra)))
    return bytes([len(header), sum(header) & 255]) + header + extra + data + b"\0"


def compressed_lha(method, wrap=False):
    width = 4 if method <= 5 else 5

    def block(count, symbol, distance=1):
        pos = (distance-1).bit_length()
        suffix = bin(distance-1)[3:] if pos else ""
        return (f"{count:016b}" + "0"*19 + f"{symbol:09b}" + "0"*width
                + f"{pos:0{width}b}" + suffix)

    if wrap:
        # After the 64 KiB wrap copy four bytes from each half of the history.
        plain, bits = b"", ""
        for word in (b"Iris", b"Rose"):
            plain += word + b"H"*32764
            bits += "".join(block(1, c) for c in word) + block(32764, ord("H"))
        plain += b"IrisRose"
        bits += block(1, 257, 65536) + block(1, 257, 32772)
    else:
        plain = b"H" * 300
        bits = block(len(plain), plain[0])
    bits += "0" * (-len(bits) % 8)
    payload = int(bits, 2).to_bytes(len(bits)//8, "big")
    header = (f"-lh{method}-".encode() + pack("<IIIBBB", len(payload), len(plain), 0, 32, 0, 4)
              + b"Leaf" + pack("<H", crc16(plain)))
    return bytes([len(header), sum(header) & 255]) + header + payload + b"\0"


def fixtures(short):
    inputs, checks = {}, []

    def case(name, args, lines, code=0, export=None):
        def text(value):
            return value.decode("latin1") if isinstance(value, bytes) else value

        case_id = str(len(checks)+1).zfill(2)
        args = list(args)
        expected = [text(s) for s in lines]
        if export is not None:
            args.append("EXPORT rows" + case_id)
            expected.append("Saved")
        checks.append(dict(id=case_id, name=name, args=args, lines=expected,
                           code=code, export=text(export)))

    inputs["Many"] = b"Herb " * 513
    case("more than one page", ["FIND Herb", "SCAN Many", "GET 129", "GET 513"],
         ["Literal", "DONE 513/513 rows 2565 bytes", "640\tHerb", "2560\tHerb"],
         export=b"".join(str(5*i).encode()+b"\tHerb\n" for i in range(513)))
    link = b"https://trees.test/" + b"bark/" * 1775 + b"end"
    inputs["Long"] = b" " * 4091 + link
    case("long link", ["SCAN Long", "GET 1", "FILTER end"],
         [f"DONE 1/1 rows {len(inputs['Long'])} bytes", b"4091\t"+link,
          f"DONE 1/1 rows {len(inputs['Long'])} bytes"], export=b"4091\t"+link+b"\n")
    inputs["Wide"] = (" " * 2047 + "Rain381\nRain5").encode("utf-16-be")
    case("aligned wide regex", ["MODE UTF16BE", "REGEX rai[nN][0-9]{2,3}", "SCAN Wide", "GET 1"],
         ["UTF16BE", "Regex", f"DONE 1/1 rows {len(inputs['Wide'])} bytes", "4094\tRain381"])
    inputs["Letters"] = b"ABC12\nabc34"
    case("shifted case", ["MODE SHIFTED", "CASE ON", "REGEX ^abc[0-9]+$", "SCAN Letters", "GET 1"],
         ["SHIFTED", "ON", "Regex", "DONE 1/1 rows 11 bytes", "0\tabc12"])
    case("PETSCII", ["MODE PETSCII", "REGEX ABC[0-9]+", "SCAN Letters", "GET 1"],
         ["PETSCII", "Regex", "DONE 1/1 rows 11 bytes", "0\tABC12"])
    case("invalid regex", ["REGEX [", "SCAN Letters"], ["Invalid regex"], 10)
    case("empty match", ["REGEX a*", "SCAN Letters"], ["Regex can match empty text"], 10)
    case("leftmost longest", ["REGEX (a|abc|ab)", "SCAN Letters", "GET 1", "GET 2"],
         ["Regex", "DONE 2/2 rows 11 bytes", "0\tABC", "6\tabc"])
    case("literal reset", ["REGEX ABC[0-9]+", "FIND 12", "SCAN Letters", "GET 1", "MEMBER 1"],
         ["Regex", "Literal", "DONE 1/1 rows 11 bytes", "3\t12", ""])
    case("idle cancel", ["CANCEL"], ["Idle"], 5)
    case("preserve input", ["SCAN Letters", "EXPORT Letters"], ["DONE 0/0 rows 11 bytes",
         "Cannot create new file"], 10)

    data = [("Day.txt", b"Rose12\nstem", ZIP_STORED),
            ("Night.txt", b"Rose45\nfern", ZIP_DEFLATED),
            ("Notes/Blue.txt", b"\xff\xfe" + "Rose79".encode("utf-16-le"), ZIP_DEFLATED)]
    inputs["Garden.zip"] = stream_zip(data)
    inputs["Packet"] = stream_zip(data, True)
    inputs["Wait.zip"] = stream_zip([data[0], ("Slow.txt", b"Rose21\n" + b" "*(3*1024*1024), 8)])
    case("member identity", ["REGEX Rose[0-9]+", "SCAN Garden.zip", "MEMBER 2", "GET 2", "FILTER 79",
                             "MEMBER 1", "GET 1", "FILTER"],
         ["Regex", "DONE 3/3 rows 36 bytes", "2\tNight.txt", "0\tRose45", "DONE 1/3 rows 36 bytes",
          "3\tNotes/Blue.txt", "2\tRose79", "DONE 3/3 rows 36 bytes"],
         export=b"1\tDay.txt\t0\tRose12\n2\tNight.txt\t0\tRose45\n3\tNotes/Blue.txt\t2\tRose79\n")
    case("descriptor", ["ARCHIVE ZIP", "FIND Rose", "SCAN Packet", "GET 3", "MEMBER 3"],
         ["ZIP", "Literal", "DONE 3/3 rows 36 bytes", "2\tRose", "3\tNotes/Blue.txt"])
    case("separate members", ["FIND stemRose", "SCAN Garden.zip"], ["Literal", "DONE 0/0 rows 36 bytes"])
    inputs["Named.zip"] = stream_zip([("Übung/Blüte.txt", b"Seed", 0), ("葉.txt", b"Seed", 8)])
    case("UTF-8 member names", ["FIND Seed", "SCAN Named.zip", "MEMBER 1", "MEMBER 2"],
         ["Literal", "DONE 2/2 rows 8 bytes", "1\tÜbung/Blüte.txt", "2\t\\u8449.txt"])
    inputs["Empty.zip"] = stream_zip([])
    case("empty container", ["SCAN Empty.zip"], ["DONE 0/0 rows 0 bytes"])
    inputs["Plain.zip"] = b"StemRose"
    case("raw override", ["ARCHIVE RAW", "FIND Rose", "SCAN Plain.zip", "GET 1"],
         ["RAW", "Literal", "DONE 1/1 rows 8 bytes", "4\tRose"])
    case("bad header", ["SCAN Plain.zip"], ["BAD ARCHIVE 0/0 rows 0 bytes"], 10)
    inputs["Check.zip"] = inputs["Garden.zip"].replace(b"Rose12", b"Rose13")
    case("ZIP checksum", ["FIND Rose", "SCAN Check.zip"], ["Literal", "BAD ARCHIVE 0/0 rows 11 bytes"], 10)

    inputs["Leaf.lha"] = lha(b"Leaf.txt", b"Leaf50")
    inputs["Drawer.lzh"] = level_one(b"Leaf.txt", b"Leaf60")
    for path, name, value in [("Leaf.lha", "Leaf.txt", "Leaf50"), ("Drawer.lzh", "Garden/Leaf.txt", "Leaf60")]:
        case("LhA " + path, ["REGEX Leaf[0-9]+", "SCAN " + path, "GET 1", "MEMBER 1"],
             ["Regex", "DONE 1/1 rows 6 bytes", "0\t"+value, "1\t"+name])
    inputs["Check.lha"] = inputs["Leaf.lha"].replace(b"Leaf50", b"Leaf51")
    case("LhA checksum", ["FIND Leaf", "SCAN Check.lha"], ["Literal", "BAD ARCHIVE 0/0 rows 6 bytes"], 10)
    for method in range(4, 8):
        name = f"Packed{method}.lha"
        inputs[name] = compressed_lha(method)
        case(f"LhA LH{method}", ["REGEX H+", "SCAN " + name, "GET 1", "MEMBER 1"],
             ["Regex", "DONE 1/1 rows 300 bytes", "0\t"+"H"*300, "1\tLeaf"])

    if not short:
        for fast in [False, True]:
            stem = "FFS" if fast else "OFS"
            disk = bytes(image(fast))
            inputs[stem+".adf"] = disk
            inputs[stem+".dms"] = bytes(dms(disk, 0, True))
            for ext in (".adf", ".dms"):
                case(stem+ext, ["REGEX Tulip(Orchid|Tree)", "SCAN "+stem+ext, "GET 1", "MEMBER 1"],
                     ["Regex", "DONE 1/1 rows 531 bytes", "520\tTulipOrchid", "2\tGarden/Blüte.txt"])
        for method in range(2, 7):
            name = f"Track{method}.dms"
            inputs[name] = bytes(packed_disk(inputs["FFS.adf"], method, through=79))
            case(name, ["FIND TulipOrchid", "SCAN "+name, "GET 1", "MEMBER 1"],
                 ["Literal", "DONE 1/1 rows 531 bytes", "520\tTulipOrchid", "2\tGarden/Blüte.txt"])
        inputs["HD.adf"] = high_density(inputs["OFS.adf"])
        inputs["HD.dms"] = packed_disk(inputs["HD.adf"], 6, through=79, hd=True)
        for name in ("HD.adf", "HD.dms"):
            case(name, ["FIND TulipOrchid", "SCAN "+name, "GET 1", "MEMBER 1"],
                 ["Literal", "DONE 1/1 rows 531 bytes", "520\tTulipOrchid", "2\tGarden/Blüte.txt"])
        broken = bytearray(inputs["Track3.dms"])
        broken[-1] ^= 1
        inputs["Failed.dms"] = broken
        case("track integrity", ["SCAN Failed.dms"], ["BAD ARCHIVE 0/0 rows 0 bytes"], 10)
        inputs["Partial.dms"] = bytes(dms(inputs["FFS.adf"], 40, True))
        case("incomplete FFS", ["SCAN Partial.dms"], ["UNSUPPORTED 0/0 rows 0 bytes"], 10)
        inputs["ManyFiles.zip"] = stream_zip([(str(i), b"X", 0) for i in range(1025)])
        case("member count limit", ["SCAN ManyFiles.zip"], ["ARCHIVE LIMIT 0/0 rows 0 bytes"], 10)
        inputs["Large.zip"] = stream_zip([("large.txt", b" "*(8*1024*1024+1), 8)])
        case("expanded size limit", ["SCAN Large.zip"], ["ARCHIVE LIMIT 0/0 rows 0 bytes"], 10)
    edges = [508, 1022, 1532, 2047, 2557, 3068, 3584, 4094, 8188, 12288]
    text, out = bytearray(), []
    for i, start in enumerate(edges):
        text += b" "*(start-len(text))
        word = f"Rose{i:03d}".encode()
        text += word
        out.append(str(start).encode()+b"\t"+word+b"\n")
    inputs["Edges"] = bytes(text)
    case("prefix and digit runs across read boundaries",
         ["REGEX [Rr]ose[0-9]+", "SCAN Edges", "GET 10"],
         ["Regex", f"DONE 10/10 rows {len(text)} bytes", "12288\tRose009"], export=b"".join(out))

    digits = b"1"*9203
    inputs["Digits"] = b"X"+digits+b"\x00Aa22\n333"
    case("class run across two buffers", ["REGEX [0-9]+", "SCAN Digits", "GET 3"],
         ["Regex", f"DONE 3/3 rows {len(inputs['Digits'])} bytes", "9210\t333"],
         export=b"1\t"+digits+b"\n9207\t22\n9210\t333\n")
    inputs["Twice"] = b"RoseRose67\nrOsE03\nrosERose99\x00rose\x01Rose5"
    case("restart on failed repeat", ["REGEX Rose[0-9]+", "SCAN Twice"],
         ["Regex", f"DONE 4/4 rows {len(inputs['Twice'])} bytes"],
         export=b"4\tRose67\n11\trOsE03\n22\tRose99\n34\tRose5\n")
    case("case sensitive run", ["CASE ON", "REGEX Rose[0-9]+", "SCAN Twice"],
         ["ON", "Regex", f"DONE 3/3 rows {len(inputs['Twice'])} bytes"],
         export=b"4\tRose67\n22\tRose99\n34\tRose5\n")
    inputs["Together"] = b"ababa\nabababa\nAbaa\nabaaba"
    case("repeat prefix overlap", ["REGEX aba", "SCAN Together"],
         ["Regex", "DONE 6/6 rows 25 bytes"],
         export=b"0\taba\n6\taba\n10\taba\n14\tAba\n19\taba\n22\taba\n")
    inputs["Runs"] = b"22\x00A\t\x80\x9f\xaa\xff\n\r9"
    case("printable runs", ["REGEX .+", "SCAN Runs"],
         ["Regex", "DONE 4/4 rows 12 bytes"],
         export=b"0\t22\n3\tA\n7\t\xaa\xff\n11\t9\n")
    if not short:
        inputs["Petals.lha"] = compressed_lha(7, wrap=True)
        case("LH7 full history and wrap", ["FIND IrisRose", "SCAN Petals.lha", "GET 1"],
             ["Literal", "DONE 1/1 rows 65544 bytes", "65536\tIrisRose"],
             export=b"1\tLeaf\t65536\tIrisRose\n")
    case("value length and slices", ["SCAN Long", "INFO 1", "PART 1 0 8", "PART 1 8889 256"],
         [f"DONE 1/1 rows {len(inputs['Long'])} bytes", "4091\t8897", "https://", "bark/end"])
    case("part beyond end", ["FIND Herb", "SCAN Many", "PART 513 4 1"],
         ["Literal", "DONE 513/513 rows 2565 bytes", "Invalid range"], 10)
    case("part count limit", ["FIND Herb", "SCAN Many", "PART 513 0 16385"],
         ["Literal", "DONE 513/513 rows 2565 bytes", "Invalid range"], 10)
    case("info checks visible index", ["FIND Herb", "SCAN Many", "FILTER no", "INFO 1"],
         ["Literal", "DONE 513/513 rows 2565 bytes", "DONE 0/513 rows 2565 bytes",
          "Invalid row"], 10)
    inputs["Tails"] = b"TeaRd teArD teard TEARd tearD teart tail small SMALL"
    case("folded jumps", ["FIND TEARD", "SCAN Tails", "GET 3", "GET 5"],
         ["Literal", f"DONE 5/5 rows {len(inputs['Tails'])} bytes", "12\tteard", "24\ttearD"])
    case("sensitive jumps", ["CASE ON", "FIND teard", "SCAN Tails", "GET 1"],
         ["ON", "Literal", f"DONE 1/1 rows {len(inputs['Tails'])} bytes", "12\tteard"])
    case("repeated suffix", ["FIND small", "SCAN Tails", "GET 2"],
         ["Literal", f"DONE 2/2 rows {len(inputs['Tails'])} bytes",
          f"{len(inputs['Tails'])-5}\tSMALL"])
    inputs["Overlap"] = b"BaBaBaBa"
    case("overlapping jumps", ["FIND baba", "SCAN Overlap"],
         ["Literal", "DONE 3/3 rows 8 bytes"], export=b"0\tBaBa\n2\tBaBa\n4\tBaBa\n")
    inputs["High"] = b"\xba\xda\xfa\xc1"*51 + b"hTTps://tree.test/ab"
    case("high bit distractors", ["SCAN High", "GET 1", "FILTER z"],
         ["DONE 1/1 rows 224 bytes", "204\thTTps://tree.test/ab", "DONE 0/1 rows 224 bytes"])
    inputs["Same"] = b"r"*99+b"Eer"
    case("short suffix", ["FIND eer", "SCAN Same", "GET 1"],
         ["Literal", "DONE 1/1 rows 102 bytes", "99\tEer"])
    if not short:
        inputs["Window"] = b"-"*65533+b"pApeR"+b"-"*65532+b"Paper"
        case("refill and last byte", ["FIND Paper", "SCAN Window", "GET 1", "GET 2"],
             ["Literal", "DONE 2/2 rows 131075 bytes", "65533\tpApeR", "131070\tPaper"],
             export=b"65533\tpApeR\n131070\tPaper\n")
        inputs["Page"] = b" " * 65530 + b"https://trees.test/page"
        case("link colon at refill", ["SCAN Page", "GET 1"],
             ["DONE 1/1 rows 65553 bytes", "65530\thttps://trees.test/page"])
        inputs["Filter"] = b"https://tree.test/" + b"m"*(32769-18)
        case("long absent byte", ["SCAN Filter", "FILTER z", "FILTER !", "FILTER M", "INFO 1"],
             ["DONE 1/1 rows 32769 bytes", "DONE 0/1 rows 32769 bytes",
              "DONE 0/1 rows 32769 bytes", "DONE 1/1 rows 32769 bytes", "0\t32769"])
        inputs["Banks"] = ("."*32767+"Lily").encode("utf-16-le")
        case("wide refill", ["MODE UTF16LE", "FIND lily", "SCAN Banks", "GET 1"],
             ["UTF16LE", "Literal", "DONE 1/1 rows 65542 bytes", "65534\tLily"])
        inputs["Sprout"] = b" " * 65534 + b"LEAF12"
        case("shifted refill", ["MODE SHIFTED", "CASE ON", "FIND leaf", "SCAN Sprout", "GET 1"],
             ["SHIFTED", "ON", "Literal", "DONE 1/1 rows 65540 bytes", "65534\tleaf"])
        case("regex refill", ["REGEX Leaf[0-9]+", "SCAN Sprout", "GET 1"],
             ["Regex", "DONE 1/1 rows 65540 bytes", "65534\tLEAF12"])
        word = "a"*125+"bd"
        inputs["Boundary"] = b" "*65527+word.upper().encode()
        case("longest pattern", ["FIND "+word, "SCAN Boundary", "GET 1"],
             ["Literal", "DONE 1/1 rows 65654 bytes", "65527\t"+word.upper()])
    done = "DONE 8/8 rows 474 bytes"
    groups = "DONE 6/8 rows 474 bytes"
    case("interactive example", ["DEMO", "GET 1", "UNIQUE ON", "COUNT 1", "UNIQUE OFF", "CLEAR"],
         [done, "30\thttps://garden.test/spring", groups, "2", done, "IDLE 0/0 rows 0 bytes"])
    case("saved settings", ["CASE ON", "REGEX Leaf-[0-9]+", "SAVEPRESET Flowers",
                            "FIND", "MODE PETSCII", "LOADPRESET Flowers", "DEMO", "GET 1"],
         ["ON", "Regex", "Saved", "URLs", "PETSCII", "Preset loaded", "DONE 3/3 rows 474 bytes",
          "9\tLeaf-15"])
    inputs["Wrong"] = b"StringRipper 1\nAUTO\nASCII\nFOLD\nREGEX\n[\n"
    case("invalid preset", ["LOADPRESET Wrong"], ["Cannot load preset"], 10)
    case("preserve preset", ["SAVEPRESET Wrong"], ["Cannot create new file"], 10)
    case("idle pause", ["PAUSE"], ["Idle"], 5)
    case("idle resume", ["RESUME"], ["Idle"], 5)
    inputs["Rank.zip"] = stream_zip([("Zed", b"Ab:Ab", 0), ("Aye", b"ab:AB:Ab", 8)])
    ranked = "DONE 5/5 rows 13 bytes"
    distinct = "DONE 3/5 rows 13 bytes"
    case("group archive", ["FIND ab", "SCAN Rank.zip", "UNIQUE ON", "COUNT 1",
                           "ORDER VALUE", "GET 1", "COUNT 2", "MEMBER 2"],
         ["Literal", ranked, distinct, "3", distinct, "3\tAB", "3", "1\tZed"],
         export="2\tAye\t3\tAB\n1\tZed\t0\tAb\n2\tAye\t0\tab\n")
    case("source and order", ["FIND ab", "SCAN Rank.zip", "ORDER FILE", "MEMBER 1",
                              "SCOPE FILE", "FILTER zEd", "UNIQUE ON", "COUNT 1"],
         ["Literal", ranked, ranked, "2\tAye", ranked, "DONE 2/5 rows 13 bytes",
          "DONE 1/5 rows 13 bytes", "2"], export="1\tZed\t0\tAb\n")
    case("ordered offsets", ["FIND ab", "SCAN Rank.zip", "ORDER OFFSET", "GET 2", "GET 4",
                             "ORDER INPUT", "GET 2"],
         ["Literal", ranked, ranked, "0\tab", "3\tAB", ranked, "3\tAb"])
    inputs["Quotes"] = b'=gr\xfcne "Rose", + Blatt\n+Blau\n-rot\n@weiss\n'
    quoted = f"DONE 4/4 rows {len(inputs['Quotes'])} bytes"
    case("structured reports", ["REGEX .+", "SCAN Quotes", "EXPORTCSV Csv", "EXPORTJSON Json",
                                "EXPORTTXT Text"], ["Regex", quoted, "Saved", "Saved", "Saved"])
    case("empty JSON", ["EXPORTJSON Empty"], ["Saved"])
    for kind in ("TXT", "CSV", "JSON"):
        case("refuse "+kind, ["EXPORT"+kind+" Quotes"], ["Cannot create new file"], 10)
    return inputs, checks


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def make(root, short):
    files, checks = fixtures(short)
    script = ["FailAt 21", "Stack 16384", "If EXISTS sr-codes", "Quit 10", "EndIf"]
    for name in files:
        with (root/name).open("xb") as f:
            f.write(files[name])
    for c in checks:
        n = c["id"]
        args = " ".join('"' + s.replace("*", "**") + '"' for s in c["args"])
        script.extend([f"StringRipper >log{n} --batch {args}", f'Echo >>sr-codes "{n} $RC"'])
    script.append("Echo >>sr-codes finished")
    with (root/"RunChecks").open("x", encoding="ascii", newline="\n") as f:
        f.write("\n".join(script)+"\n")
    with (root/"expected.json").open("x", encoding="ascii") as f:
        json.dump({"inputs": {name: digest(root/name) for name in files}, "checks": checks}, f)
    return checks


def verify(root):
    data = json.loads((root/"expected.json").read_text())
    for name, sha in data["inputs"].items():
        assert digest(root/name) == sha, name
    codes = (root/"sr-codes").read_text().splitlines()
    assert codes[-1] == "finished" and len(codes) == 1+len(data["checks"]), codes
    failures = 0
    for status, c in zip(codes, data["checks"]):
        n = c["id"]
        actual = (root/("log"+n)).read_bytes().decode("latin1").replace("\r\n", "\n")
        expected = "".join(s+"\n" for s in c["lines"])
        exported = root/("rows"+n)
        same = (exported.read_bytes() == c["export"].encode("latin1") if c["export"] is not None
                and exported.is_file() else not exported.exists() and c["export"] is None)
        if status != n+" "+str(c["code"]) or actual != expected or not same:
            print(n, c["name"], status, "expected", c["code"], repr(expected[-98:]),
                  "got", repr(actual[-98:]), "export", same)
            failures += 1
    assert not failures, f"{failures} search cases failed"
    if "Quotes" in data["inputs"]:
        import csv
        raw = (root/"Quotes").read_bytes()
        assert (root/"Text").read_bytes() == raw
        assert json.loads((root/"Empty").read_text()) == []
        expected = [dict(file="Quotes", member=0, name="", offset=raw.index(val),
                         length=len(val), count=1, value=val.decode("latin1"))
                    for val in raw.splitlines()]
        assert json.loads((root/"Json").read_text(encoding="ascii")) == expected
        with (root/"Csv").open(encoding="latin1", newline="") as stream:
            rows = list(csv.DictReader(stream))
        assert rows == [{k: ("'" if k == "value" else "")+str(v) for k, v in obj.items()}
                        for obj in expected]
        assert (root/"Flowers").read_bytes() == b"StringRipper 1\nAUTO\nASCII\nCASE\nREGEX\nLeaf-[0-9]+\n"
    print(f"{len(codes)-1} complete search cases passed, {len(data['inputs'])} inputs unchanged")


def pressure(folder, flags=()):
    app = folder/"limited"
    files = {"Many": b"A"*100000, "Small": b"--A-",
             "Long": b"-- https://tree.test/"+b"Z"*100000}
    files["Sort"] = b"aA"*50000
    files["Two.zip"] = stream_zip([("First", b"..A", 0), ("Second", b"......"+files["Many"], 8)])
    for name, body in files.items():
        (folder/name).write_bytes(body)

    def batch(*args):
        p = subprocess.run([app, "--batch", *args], cwd=folder, capture_output=True, timeout=30)
        assert p.returncode == 5 and not p.stderr, (args, p.returncode, p.stdout[:120], p.stderr[:200])
        return p.stdout.splitlines()

    previous = 0
    for free in (40000, 100000, 500000, 1500000):
        subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", *flags,
                        "-DSR_TEST_RAM="+str(free)+"UL", here/"test_core.c", here/"sr.c",
                        "-o", app], check=True)
        log = batch("FIND A", "SCAN Many", "MEMORY", "EXPORT all"+str(free),
                    "SCAN Small", "GET 1")
        n = int(log[1].split()[1].split(b"/")[0])
        assert log[1] == f"LIMIT {n}/{n} rows {n} bytes".encode()
        assert previous < n < 100000 and log[-1] == b"2\tA"
        assert (folder/("all"+str(free))).read_bytes() == b"".join(
            str(i).encode()+b"\tA\n" for i in range(n))
        used, budget = map(int, log[2].split()[0].split(b"/"))
        assert 0 < used <= budget < free
        previous = n
        log = batch("FIND a", "SCAN Sort", "ORDER VALUE", "EXPORT sorted"+str(free),
                    "ORDER INPUT", "EXPORT restored"+str(free))
        assert log[1] == f"LIMIT {n}/{n} rows {n} bytes".encode()
        for name, indices in (("sorted", [*range(1, n, 2), *range(0, n, 2)]), ("restored", range(n))):
            assert (folder/(name+str(free))).read_bytes() == b"".join(
                str(i).encode()+b"\t"+files["Sort"][i:i+1]+b"\n" for i in indices)
        proc = subprocess.run([app, "--batch", "FIND A", "SCAN Many", "UNIQUE ON"],
                              cwd=folder, capture_output=True, timeout=30)
        assert proc.returncode == 10 and b"Not enough memory to count copies" in proc.stdout
        print("free", free, "stored", n, "used", used, "budget", budget)
        if free <= 100000:
            log = batch("SCAN Long", "FIND A", "SCAN Small", "GET 1")
            assert log[0] == b"LIMIT 0/0 rows 3 bytes" and log[-1] == b"2\tA"
        if free >= 100000:
            log = batch("FIND A", "SCAN Two.zip", "CURRENT", "MEMORY", "MEMBER 1",
                        "GET 1", "FILTER A", "EXPORT first"+str(free), "SCAN Small", "GET 1")
            assert log[1:3] == [b"LIMIT 1/1 rows 6 bytes", b"Second"], log
            assert int(log[3].split(b"/")[0]) < 16384, log
            assert log[4:6] == [b"1\tFirst", b"2\tA"] and log[-1] == b"2\tA"
            assert (folder/("first"+str(free))).read_bytes() == b"1\tFirst\t2\tA\n"


def check_views(program, root):
    """Compare every exported row with the original member bytes across pages."""
    from collections import Counter

    archive = root/"Views.zip"
    members, rows = [], []
    names = ["North/B.txt", "East/A.txt", "West/A.txt", "South/C.txt", "East/D.txt"]
    for member, name in enumerate(names, 1):
        data = bytearray()
        for i in range(167):
            key = (i*37 + member*11) % 211
            value = ("sun" if key & 1 else "SUN") + f"-{key:03d}"
            data.extend(b"." * ((i+member) % 4))
            rows.append(dict(file=archive.name, member=member, name=name, offset=len(data),
                             length=len(value), count=1, value=value))
            data.extend((value+"\n").encode())
        members.append((name, data, ZIP_DEFLATED if member & 1 else ZIP_STORED))
    body = stream_zip(members)
    archive.write_bytes(body)
    orders = dict(INPUT=("member", "offset"), VALUE=("value", "member", "offset"),
                  FILE=("name", "member", "offset"), OFFSET=("offset", "member"))
    seen = 0
    for scope, match in (("VALUE", ""), ("FILE", "east/"), ("VALUE", "Sun-1")):
        subset = [r for r in rows if match.lower() in r["name" if scope == "FILE" else "value"].lower()]
        counts = Counter(r["value"] for r in subset)
        first = {}
        for r in subset:
            first.setdefault(r["value"], dict(r, count=counts[r["value"]]))
        for group in (True, False):
            commands = ["REGEX [A-Za-z]+-[0-9]+", "SCAN Views.zip", "SCOPE "+scope,
                        ("FILTER "+match).strip(), "UNIQUE ON"]
            if not group:
                commands.append("UNIQUE OFF")
            reports = {}
            for order in ("VALUE", "OFFSET", "FILE", "INPUT"):
                file = f"view{seen}.json"
                commands.extend(["ORDER "+order, "EXPORTJSON "+file])
                reports[file] = order
                seen += 1
            subprocess.run([*program, "--batch", *commands], cwd=root,
                           stdout=subprocess.PIPE, check=True, timeout=120)
            for file, order in reports.items():
                actual = json.loads((root/file).read_text(encoding="ascii"))
                want = sorted(first.values() if group else subset,
                              key=lambda row: tuple(row[k] for k in orders[order]))
                assert actual == want, (match, group, order, len(actual), len(want))
    assert body == archive.read_bytes()
    print(f"{seen} ordered reports match {len(rows)} hits across {len(names)} members")


def large_views(program, root):
    """Check both grouping paths, restoring input order and wide row numbers."""
    from collections import Counter

    for size, distinct in ((127, 13), (128, 13), (129, 128), (513, 447),
                           (2049, 2049), (65539, 257)):
        rows = [f"https://row.test/{(71*i) % distinct:04d}" for i in range(size)]
        folder = root/f"rows-{size}"
        folder.mkdir()
        data = "".join(v+"\n" for v in rows).encode()
        (folder/"Many").write_bytes(data)
        unique = list(dict.fromkeys(rows))
        counts = Counter(rows)
        first = {}
        for i, v in enumerate(rows):
            first.setdefault(v, i)
        commands = ["SCAN Many", "UNIQUE ON", "EXPORTJSON Groups",
                    "ORDER VALUE", "EXPORTJSON Sorted", "UNIQUE ON",
                    "ORDER OFFSET", "ORDER INPUT", "EXPORTJSON Again",
                    "UNIQUE OFF", "ORDER VALUE", "EXPORT Ordered",
                    "ORDER INPUT", "EXPORT All"]
        subprocess.run([*program, "--batch", *commands], cwd=folder, timeout=30,
                       stdout=subprocess.PIPE, check=True)
        for name, keys in (("Groups", unique), ("Sorted", sorted(unique)), ("Again", unique)):
            found = json.loads((folder/name).read_text(encoding="ascii"))
            assert found == [dict(file="Many", member=0, name="", offset=22*first[v],
                                  length=21, count=counts[v], value=v) for v in keys]
        for name, indices in (("All", range(size)), ("Ordered", sorted(range(size), key=rows.__getitem__))):
            assert (folder/name).read_bytes() == "".join(
                f"{i*22}\t{rows[i]}\n" for i in indices).encode()
        assert (folder/"Many").read_bytes() == data
    print("Distinct counts, first offsets and original order through 65539 rows passed")


def run(program, root, short):
    checks = make(root, short)
    with (root/"sr-codes").open("x") as log:
        for c in checks:
            with (root/("log"+c["id"])).open("xb") as out:
                p = subprocess.run([*program, "--batch", *c["args"]], cwd=root,
                                   stdout=out, timeout=90)
            print(c["id"], p.returncode, file=log)
        print("finished", file=log)
    verify(root)
    if not short:
        check_views(program, root)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--make", type=Path, help="create a fresh test drawer for the Amiga")
    mode.add_argument("--verify", type=Path, help="check the returned drawer")
    mode.add_argument("--vamos", type=Path, help="run a 68000 executable on vamos")
    parser.add_argument("--short", action="store_true", help="omit disk images and large inputs")
    args = parser.parse_args()
    if args.make:
        args.make.mkdir()
        make(args.make, args.short)
    elif args.verify:
        verify(args.verify)
    else:
        with tempfile.TemporaryDirectory(prefix="sr-check-") as work:
            folder = Path(work)
            if args.vamos:
                (folder/"vols").mkdir()
                program = ["vamos", "-S", "--vols-base-dir", folder/"vols", "-C", "68000",
                           "-m", "1024", "-s", "16", "--", args.vamos.resolve()]
            else:
                program = [folder/"local"]
                subprocess.run(["cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
                                here/"test_core.c", here/"sr.c", "-o", *program], check=True)
            run(program, folder, args.short)
            if not args.vamos and not args.short:
                large_views(program, folder)
                (folder/"pressure").mkdir()
                pressure(folder/"pressure")
