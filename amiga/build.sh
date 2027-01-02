#!/bin/sh
set -eu
if [ "$#" -ne 1 ]; then
    echo "usage: $0 OUTPUT_DIRECTORY" >&2
    exit 2
fi
mkdir -p "$1"
src=$(cd "$(dirname "$0")" && pwd)
cd "$1"
VBCC=${VBCC:-/opt/vbcc}
NDK_INCLUDE=${NDK_INCLUDE:-/opt/ndk-dl/Include_H}
export VBCC
"$VBCC/bin/vasmm68k_mot" -quiet -m68000 -Fhunk "$src/sr68k.asm" -o sr68k.o
"$VBCC/bin/vasmm68k_mot" -quiet -m68020 -DSR_FAST68K -Fhunk "$src/sr68k.asm" -o fast.o
env PATH="$VBCC/bin:$PATH" vc +aos68k -c99 -O2 -size -cpu=68000 -I"$NDK_INCLUDE" \
    -c "$src/view.c" -o view.o
for cpu in 68000 68020 68030 68040 68060; do
    name=StringRipper
    asm=sr68k.o
    options=-size
    case "$cpu" in
        68020|68030) asm=fast.o; options=-DSR_FAST68K ;;
        68040|68060)
            asm="fast-$cpu.o"
            options=-DSR_FAST68K
            "$VBCC/bin/vasmm68k_mot" -quiet -m"$cpu" -DSR_FAST68K -DSR_WIDE68K \
                -Fhunk "$src/sr68k.asm" -o "$asm"
            ;;
    esac
    required=0
    if [ "$cpu" != 68000 ]; then
        required="AFF_$cpu"
        name="$name.${cpu#68}"
    fi
    env PATH="$VBCC/bin:$PATH" vc +aos68k -c99 -O2 -size -cpu=68000 -DSR_REQUIRED="$required" \
        -I"$NDK_INCLUDE" -I"$src/../src" -c "$src/main.c" -o "main-$cpu.o"
    env PATH="$VBCC/bin:$PATH" vc +aos68k -c99 -O2 -DSR_ASM $options -cpu="$cpu" -I"$NDK_INCLUDE" \
        "main-$cpu.o" "$src/sr.c" view.o "$asm" -lamiga -o "$name"
done
