#!/usr/bin/env python3
"""Check generated media with a local NDK AGuideCheck and vamos."""

from pathlib import Path
import re
from struct import unpack_from
import subprocess
import sys
import tempfile

from package import files, manifest, name, powerpc, stage, template


def check_icon(path, kind, tool=None, classic=False):
    raw = path.read_bytes()
    assert raw[:4] == b"\xe3\x10\x00\x01" and raw[48] == kind
    assert unpack_from(">HHH", raw, 12) == (48, 24, 6)
    assert unpack_from(">I", raw, 74)[0] >= 16384

    pos = 78 + (56 if kind == 2 else 0)
    planes = []
    for _ in range(2):
        assert unpack_from(">HHH", raw, pos + 4) == (48, 24, 2)
        assert raw[pos + 14] == 3
        pos += 20
        planes.append(raw[pos:pos + 288])
        pos += 288
    assert planes[0] != planes[1]
    for pair in planes:
        pens = [((a >> bit) & 1) + 2*((b >> bit) & 1)
                for a, b in zip(pair[:144], pair[144:]) for bit in range(8)]
        assert set(pens) == {0, 1, 2, 3}
        if kind == 3:
            assert min(pens.count(i) for i in [1, 2, 3]) >= 64

    if tool:
        size = unpack_from(">I", raw, pos)[0]
        assert raw[pos + 4:pos + 4 + size] == tool + b"\0"
        pos += 4 + size
        pointers = unpack_from(">I", raw, pos)[0]
        pos += 4
        for _ in range(pointers // 4 - 1):
            pos += 4 + unpack_from(">I", raw, pos)[0]
    if kind == 2:
        pos += 6

    if classic:
        assert pos == len(raw)
        return
    assert unpack_from(">4sI4s", raw, pos) == (b"FORM", len(raw) - pos - 8, b"ICON")
    pos += 12
    assert unpack_from(">4sIBB", raw, pos) == (b"FACE", 6, 47, 47)
    pos += 14
    colour = []
    for _ in range(2):
        chunk, length, transparent, last, flags, codec, palette_codec, depth, pixels, palette = \
            unpack_from(">4sIBBBBBBHH", raw, pos)
        assert chunk == b"IMAG" and length == 10 + pixels + 1 + palette + 1
        assert (transparent, flags, codec, palette_codec, depth) == (0, 3, 0, 0, 8)
        assert pixels + 1 == 48 * 48 and palette + 1 == (last + 1) * 3
        colour.append(raw[pos + 18:pos + 19 + pixels])
        assert max(colour[-1]) <= last
        assert last < 16 and len(set(colour[-1])) >= 4
        pos += 8 + length + length % 2
    assert pos == len(raw) and colour[0] != colour[1]


def check_guide(path):
    text = path.read_text(encoding="ascii")
    assert "@FONT topaz.font 8" in text.splitlines()
    commands = text.split("@NODE Commands ", 1)[1].split("@ENDNODE", 1)[0]
    for verb in ("DEMO PAUSE RESUME CLEAR SCOPE ORDER UNIQUE COUNT "
                 "SAVEPRESET LOADPRESET EXPORTTXT EXPORTCSV EXPORTJSON").split():
        assert re.search(r"@{b}" + verb + r"\b", commands), verb
    for topic in ("Menus", "Export", "Window", "Keys", "Results", "Limits"):
        assert "@NODE " + topic + " " in text
    for example in (r"\\d", r"\\w", r"\\s", r"\\xHH", r"\\.", r"\\\\"):
        assert example in text, example
    nodes = re.findall(r"^@NODE (\S+)", text, re.MULTILINE)
    assert len(set(nodes)) == len(nodes) == text.splitlines().count("@ENDNODE")
    links = set(re.findall(r' LINK (\S+?)}', text))
    assert links == set(nodes)
    home = text.split("@ENDNODE", 1)[0]
    assert set(re.findall(r' LINK (\S+?)}', home)) == links - {"Main"}
    for line in text.splitlines():
        if line.startswith("@") and not line.startswith("@{"):
            continue
        rendered = re.sub(r'@{"(.*?)" LINK \S+?}', r' \1 ', line)
        rendered = re.sub(r'@{u?b}', '', rendered)
        assert len(rendered) <= 74, line


def check_media(build, checker):
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / "media"
        stage(build, tree)
        drawer = tree / name
        check_icon(tree / (name + ".info"), 2)
        check_icon(drawer / "StringRipper.info", 3)
        check_icon(drawer / "Install.info", 4, b"Installer")
        check_icon(drawer / "StringRipper.guide.info", 4, b"MultiView")
        script = (drawer / "Install").read_text()
        assert name in script
        check_guide(drawer / "StringRipper.guide")
        assert f'(set drawer-icon "/{name}.info")' in script
        assert "(copyfiles (source drawer-icon) (dest parent))" in script
        assert "(exists (cat target \".info\"))" in script
        programs = re.findall(r'\(set program "([^"]+)"\)', script)
        extras = {"CPU/WarpOS/StringRipper", "CPU/OS4/StringRipper"}
        native = powerpc(build)
        classic = {"StringRipper", *(f"CPU/680{suffix}/StringRipper"
                                    for suffix in ("20", "30", "40", "60"))}
        expected = classic | extras if native else classic
        assert set(programs) == expected
        assert {p.relative_to(drawer).as_posix() for p in drawer.rglob("StringRipper")} == expected
        four = Path(tmp) / "four"
        stage(build, four, four_pens=True)
        assert [p.relative_to(tree) for p in files(tree)] == [p.relative_to(four) for p in files(four)]
        for f in files(four):
            normal = tree / f.relative_to(four)
            if f.suffix == ".info":
                kind = f.read_bytes()[48]
                tool = {"Install.info": b"Installer", "StringRipper.guide.info": b"MultiView"}
                check_icon(f, kind, tool.get(f.name), classic=True)
                assert normal.read_bytes().startswith(f.read_bytes())
            elif f.name != "SHA256SUMS":
                assert f.read_bytes() == normal.read_bytes()
        flat = four / name
        assert (flat / "SHA256SUMS").read_text() == manifest(
            [f for f in files(flat) if f.name != "SHA256SUMS"], flat)
        sums = drawer / "SHA256SUMS"
        assert sums.read_text() == manifest([f for f in files(drawer) if f != sums], drawer)
        if not native:
            words = rb"(?i)powerpc|warpos|amigaos 4|ppc|cpu/os4|128 hits|128 rows|128 matches"
            for f in files(tree):
                if f.name != "LICENSE":
                    assert not re.search(words, f.read_bytes()), f.name
            assert not re.search(words, template("StringRipper.readme"))
        if native:
            assert "16.1P2" in script
            for doc in ("StringRipper.guide", "README"):
                text = (drawer / doc).read_text().lower()
                assert "16.1p2" in text and "newlib" in text
        for program in programs:
            if program in extras and not native:
                assert not (drawer / program).exists()
                continue
            assert (drawer / program).is_file()
            icon = drawer / (program + ".info")
            check_icon(icon, 3)
            if program in extras:
                cpu = Path(program).parent.name
                assert (drawer / program).read_bytes() == native[cpu].read_bytes()
                assert unpack_from(">I", icon.read_bytes(), 74)[0] == 65536
        for source in re.findall(r'\(source "([^"]+)"\)', script):
            assert (drawer / source).is_file()

        subprocess.run(["vamos", "-S", "--vols-base-dir", Path(tmp) / "vols",
                        checker, "StringRipper.guide", "FMTCHECK", "ALL"],
                       cwd=drawer, check=True)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: python3 -B test_media.py BUILD_DIRECTORY PATH_TO_AGUIDECHECK")
    check_media(Path(sys.argv[1]), Path(sys.argv[2]).resolve())
