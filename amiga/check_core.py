"""Run document-core regressions and repeatable 68000 emulator measurements."""
import os
from pathlib import Path
import re
import shutil
import statistics
import subprocess
import tempfile

src = Path(__file__).resolve().parent
vbcc = Path(os.environ.get("VBCC", "/opt/vbcc"))
ndk = Path(os.environ.get("NDK_INCLUDE", "/opt/ndk-dl/Include_H"))
cpus = ("68000", "68020", "68030", "68040", "68060")
sources = [src / "sr.c", src / "test_core.c"]


def run(*args, capture=False):
    return subprocess.run(args, check=True, text=True, capture_output=capture)


def check_loop():
    if not shutil.which("qemu-m68k"):
        print("skipped QEMU m68k hot loop")
        return
    Path("loop.ld").write_text(
        "PHDRS { code PT_LOAD FILEHDR PHDRS FLAGS(5); }\n"
        "SECTIONS { . = 0x10000 + SIZEOF_HEADERS; .text: { *(.text) *(sr) } :code }\n"
    )
    run("vasmm68k_mot", "-quiet", "-m68000", "-Felf", src / "test_seek.asm", "-o", "test_seek.o")
    for cpu in cpus:
        assembler(cpu, "elf")
        run("vlink", "-belf32m68k", "-e", "_start", "-Bstatic", "-nostdlib",
            "-T", "loop.ld", "-o", "loop", "test_seek.o", "seek.o")
        run("qemu-m68k", "-cpu", "m" + cpu, "./loop")
        print("QEMU", cpu, "assembly loop passed")


def assembler(cpu, fmt):
    flags = [] if cpu == "68000" else ["-DSR_FAST68K"]
    if cpu in ("68040", "68060"):
        flags.append("-DSR_WIDE68K")
    run("vasmm68k_mot", "-quiet", "-m" + cpu, *flags, "-F" + fmt,
        src / "sr68k.asm", "-o", "seek.o")
    return flags


def vamos(cpu):
    return ["vamos", "-S", "--vols-base-dir", Path.cwd() / "vols",
            "-C", cpu, "-m", "512", "-s", "8"]


def benchmark():
    line = b"Sunset over the hills, a little canoe on the lake. 1920 x 1080 pixels.\n"
    record = (line * 1400)[:65504] + b" https://example.org/Paper.pdf \n"
    Path("bench.txt").write_bytes(record * 64)
    for cmd in ("FIND", "FIND Paper"):
        for exe in ("./reference", "./core68000"):
            cycles = []
            for _ in range(3):
                result = run(*vamos("68000"), "-l", "machine:info", exe, cmd, capture=True)
                cycles.append(int(re.search(r"cycles=(\d+),time_delta", result.stderr)[1]))
            print(cmd, exe, result.stdout.strip(), statistics.median(cycles), "median emulated cycles")


def check():
    run("cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", src / "test_layout.c", "-o", "layout")
    run("./layout")
    run("cc", "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror", *sources, "-o", "host")
    run("./host")
    run("./host", "--file-cases")
    if os.environ.get("SR_TEST_PPC") == "1" and shutil.which("powerpc-linux-gnu-gcc") and shutil.which("qemu-ppc"):
        cc = ["powerpc-linux-gnu-gcc", "-std=c99", "-O2", "-static", "-mcpu=603e"]
        run(*cc, *sources, "-o", "ppc")
        run("qemu-ppc", "./ppc")
        print("PPC Linux big-endian C reference passed")
        asm = ["-Wa,-mregnames", src / "srppc.s"]
        run(*cc, *asm, src / "test_seek_ppc.c", "-o", "seek-ppc")
        run(*cc, *asm, "-DSR_PPC_ASM", *sources, "-o", "core-ppc")
        for model in ("603e", "604e"):
            print("QEMU PowerPC", model, flush=True)
            run("qemu-ppc", "-cpu", model, "./seek-ppc")
            run("qemu-ppc", "-cpu", model, "./core-ppc")
    else:
        print("skipped PPC Linux reference")
    check_loop()
    vc = ["vc", "+aos68k", "-c99", "-O2", "-I" + str(ndk)]
    run(*vc, "-cpu=68000", *sources, "-o", "reference")
    run(*vamos("68000"), "./reference")
    for cpu in cpus:
        model = {"68030": "68020", "68060": "68040"}.get(cpu, cpu)
        print("core", cpu, "on vamos", model, flush=True)
        run(*vc, "-DSR_ASM", *assembler(cpu, "hunk"), "-cpu=" + cpu, *sources, "seek.o", "-o", "core" + cpu)
        run(*vamos(model), "./core" + cpu)
    benchmark()


if __name__ == "__main__":
    os.environ["VBCC"] = str(vbcc)
    os.environ["PATH"] = str(vbcc / "bin") + os.pathsep + os.environ["PATH"]
    with tempfile.TemporaryDirectory(prefix="sr-core-") as work:
        os.chdir(work)
        check()
