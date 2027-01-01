#!/usr/bin/env python3
"""Build the private classic Amiga distribution."""

import hashlib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path


here = Path(__file__).resolve().parent
version = re.search(r'#define\s+SR_VER_STR\s+"([\d.]+)"',
                    (here.parent / "src/version.h").read_text()).group(1)
name = "StringRipper-" + version
classic_only = True


def template(filename):
    data = (here / filename).read_bytes().replace(b"%VERSION%", version.encode("ascii"))
    if filename == "Install" and classic_only:
        data, blocks = re.subn(rb"^;%PPC%\n.*?^;%END%\n", b"", data, flags=re.M | re.S)
        if blocks != 2 or b"system-choice" in data:
            raise ValueError("unable to select the classic installer")
    return data


def manifest(paths, root):
    return "".join(hashlib.sha256(p.read_bytes()).hexdigest() + "  " +
                   p.relative_to(root).as_posix() + "\n" for p in sorted(paths))


def files(root):
    return sorted(p for p in root.rglob("*") if p.is_file())


def powerpc(build):
    programs = {"WarpOS": build / "StringRipper.warpos", "OS4": build / "StringRipper.os4"}
    present = [path.is_file() for path in programs.values()]
    if classic_only and any(present):
        raise ValueError("use a fresh directory with only the five 68k programs")
    if any(present) and not all(present):
        raise ValueError("provide both PowerPC programs or neither")
    return programs if all(present) else {}


def artwork(file, four_pens):
    raw = (here / "icons" / file).read_bytes()
    if not four_pens:
        return raw
    pos = raw.index(b"FORM", 694)
    if raw[pos+8:pos+12] != b"ICON" or int.from_bytes(raw[pos+4:pos+8], "big") != len(raw)-pos-8:
        raise ValueError(f"{file}: invalid ColorIcon")
    return raw[:pos]


def stage(build, tree, four_pens=False):
    native = powerpc(build)
    drawer = tree / name
    drawer.mkdir(parents=True)
    (tree / (name + ".info")).write_bytes(artwork("Drawer.info", four_pens))
    for item in ["Install", "README", "StringRipper.guide", "example.rexx", "test_port.rexx"]:
        (drawer / item).write_bytes(template(item))
    for item in ["Install.info", "StringRipper.guide.info"]:
        (drawer / item).write_bytes(artwork(item, four_pens))
    (drawer / "LICENSE").write_bytes((here.parent / "LICENSE").read_bytes())

    icon = artwork("StringRipper.info", four_pens)
    marker = b"$VER: StringRipper " + version.encode("ascii") + b"\0"
    for cpu in ["68000", "68020", "68030", "68040", "68060"]:
        target = drawer if cpu == "68000" else drawer / "CPU" / cpu
        target.mkdir(parents=True, exist_ok=True)
        suffix = "" if cpu == "68000" else "." + cpu[2:]
        program = (build / ("StringRipper" + suffix)).read_bytes()
        if not program.startswith(b"\0\0\3\xf3") or marker not in program:
            raise ValueError(f"{cpu}: expected Amiga executable version {version}")
        (target / "StringRipper").write_bytes(program)
        (target / "StringRipper.info").write_bytes(icon)

    for cpu, path in native.items():
        program = path.read_bytes()
        if cpu == "OS4":
            kind = "AmigaOS 4"
            valid = (program.startswith(b"\x7fELF\x01\x02\x01") and
                     program[16:20] == b"\x00\x02\x00\x14")
        else:
            kind = "WarpOS"
            valid = program.startswith(b"\0\0\3\xf3") and b"powerpc.library\0" in program
        if not valid or marker[:-1] + f" ({kind} PowerPC)\0".encode("ascii") not in program:
            raise ValueError(f"{cpu}: expected PowerPC executable version {version}")
        target = drawer / "CPU" / cpu
        target.mkdir()
        (target / "StringRipper").write_bytes(program)
        (target / "StringRipper.info").write_bytes(icon[:74] + (65536).to_bytes(4, "big") + icon[78:])

    sums = manifest(files(drawer), drawer)
    (drawer / "SHA256SUMS").write_text(sums, encoding="ascii")


def package(build, out, four_pens=False):
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        tree, check = root / "tree", root / "check"
        stage(build, tree, four_pens)
        check.mkdir()
        label = name + ("-PPC" if powerpc(build) else "")
        if four_pens:
            label += "-4pen"
        archive = root / (label + ".lha")
        paths = [p.relative_to(tree) for p in files(tree)]
        stamp = int(os.getenv("SOURCE_DATE_EPOCH", (build / "StringRipper").stat().st_mtime))
        for path in paths:
            os.utime(tree / path, (stamp, stamp))
        subprocess.run(["jlha", "cq", archive, *paths], cwd=tree, check=True)
        subprocess.run(["lha", "xq", archive], cwd=check, check=True)
        if manifest(files(tree), tree) != manifest(files(check), check):
            raise ValueError("archive contents changed on extraction")
        readme = root / (label + ".readme")
        description = template("StringRipper.readme")
        if powerpc(build):
            description = description.replace(b"m68k-amigaos >= 2.0.4",
                                              b"m68k-amigaos >= 2.0.4; ppc-warpup; ppc-amigaos >= 4.1.0")
            description += (b"\nalso includes native powerpc builds for warpos and amigaos 4.1.\n"
                            b"warpos needs warpup 5.1 with powerpc.library 16.1p2.\n"
                            b"amigaos 4 needs newlib. see the guide for details.\n")
        if four_pens:
            description += b"\nthis edition uses only classic four-colour workbench icons.\n"
        else:
            description += b"\nthis edition includes colour icons with classic fallback images.\n"
        readme.write_bytes(description)
        sha = root / (label + ".sha256")
        sha.write_text(manifest([archive, readme], root), encoding="ascii")

        outputs = [archive, readme, sha]
        if any((out / item.name).exists() for item in outputs):
            raise FileExistsError("choose a fresh distribution directory")
        written = []
        try:
            for item in outputs:
                path = out / item.name
                with path.open("xb") as target:
                    written.append(path)
                    target.write(item.read_bytes())
        except BaseException:
            for path in written:
                path.unlink(missing_ok=True)
            raise
        print(sha.read_text(), end="")


if __name__ == "__main__":
    args = sys.argv[1:]
    four_pens = args[:1] == ["--four-pens"]
    if four_pens:
        args = args[1:]
    if len(args) != 2 or args[0].startswith("-"):
        sys.exit("usage: python3 package.py [--four-pens] BUILD_DIRECTORY DIST_DIRECTORY")
    try:
        package(Path(args[0]), Path(args[1]), four_pens)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"package failed: {error}")
