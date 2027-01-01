#!/usr/bin/env python3
"""Exercise the actual Amiga executables with their batch dispatcher in vamos."""

from pathlib import Path
import subprocess
import sys
import tempfile


def check(cpu, binary, root):
    def batch(*commands, rc=0):
        proc = subprocess.run(
            ["vamos", "--vols-base-dir", root / "vols", "-C", cpu, "-m", "512",
             "-s", "16", "--", binary, "--batch", *commands],
            cwd=root, capture_output=True, timeout=30)
        if proc.returncode != rc:
            raise RuntimeError((binary, cpu, commands, proc.returncode, proc.stdout, proc.stderr))
        return proc.stdout.splitlines()

    if cpu == "68000" and binary.suffix:
        assert b"68000 build" in batch("STATUS", rc=10)[0]
        return

    data = b" " * 4093 + b"https://example.org/a http://example.net/b"
    src = root / "my input"
    src.write_bytes(data)
    lines = batch("MODE ASCII", "FIND", "FILTER", "SCAN my input", "STATUS",
                  "GET 1", "FILTER .org", "EXPORT new file")
    assert lines[-4:] == [b"DONE 2/2 rows 4135 bytes", b"4093\thttps://example.org/a",
                          b"DONE 1/2 rows 4135 bytes", b"Saved"]
    output = root / "new file"
    expected = b"4093\thttps://example.org/a\n"
    assert output.read_bytes() == expected
    batch("EXPORT new file", rc=10)
    batch("EXPORT my input", rc=10)
    assert src.read_bytes() == data and output.read_bytes() == expected
    batch("SCAN missing", "EXPORT unused", rc=10)
    assert not (root / "unused").exists()
    assert batch("CANCEL", rc=5) == [b"Idle"]
    assert batch("FIND hello", "SCAN my input")[-1] == b"DONE 0/0 rows 4135 bytes"

    for mode, codec in [("UTF16BE", "utf-16-be"), ("UTF16LE", "utf-16-le")]:
        src.write_bytes((" " * 2047 + "Paper").encode(codec))
        assert batch("MODE " + mode, "FIND paper", "SCAN my input", "GET 1")[-1] == b"4094\tPaper"
    src.write_bytes(b"ABC")
    assert batch("MODE SHIFTED", "CASE ON", "FIND abc", "SCAN my input", "GET 1")[-1] == b"0\tabc"
    src.write_bytes(b"A" * 129)
    assert batch("FIND A", "SCAN my input", "GET 129")[-1] == b"128\tA"
    batch("MODE UTF16LE", "SCAN my input", rc=10)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: python3 test_app.py BUILD_DIRECTORY")
    build = Path(sys.argv[1]).resolve()
    for target in ["68000", "68020", "68030", "68040", "68060"]:
        name = "StringRipper" if target == "68000" else "StringRipper." + target[2:]
        program = build / name
        hunk = subprocess.run(["hunktool", "validate", program], capture_output=True, text=True)
        if not hunk.stdout.strip().endswith("TYPE_LOADSEG"):
            sys.exit(hunk.stdout or hunk.stderr or "missing executable")
        for cpu in dict.fromkeys(["68000", target]):
            if cpu == "68060":
                print("68060 execution unavailable in vamos")
                continue
            with tempfile.TemporaryDirectory() as work:
                check(cpu, program, Path(work))
            label = "CPU guard" if cpu != target else "batch"
            print(f"{name}, vamos {cpu} ({'020 core' if cpu == '68030' else cpu}), {label} passed")
