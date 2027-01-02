#!/usr/bin/env bash
# Local universal CLI. See docs/macos-build.md for optional static libraries.
set -euo pipefail
cd "$(dirname "$0")"

die() { echo "$*" >&2; exit 1; }
[[ $(uname -s) == Darwin ]] || die "Run this build on macOS."
host=$(uname -m)
[[ $host == arm64 || $host == x86_64 ]] || die "Unsupported build host: $host"
sdk=$(xcrun --sdk macosx --show-sdk-path)
python=$(command -v python3) || die "Local Python 3 required for CLI tests."
export PYTHONOPTIMIZE=0 PYTHONDONTWRITEBYTECODE=1
for tool in cmake ctest lipo otool cmp shasum zip unzip; do
    command -v "$tool" >/dev/null || die "Missing local build tool: $tool"
done
printf 'Mac host %s, macOS %s, SDK %s\n' "$host" "$(sw_vers -productVersion)" "$(xcrun --sdk macosx --show-sdk-version)"
version=$(awk '$2 == "SR_VER_STR" {gsub(/"/, "", $3); print $3}' src/version.h)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "Missing release version."
out=${SR_MAC_OUT:-dist/mac}
[[ ! -e $out && ! -L $out ]] || die "Choose a new SR_MAC_OUT directory: $out already exists."
mkdir -p "$(dirname "$out")"
work=$(mktemp -d "$(dirname "$out")/.sr-mac.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
work=$(cd "$work" && pwd)
name="StringRipper-$version-macos"
package="$work/$name"
mkdir "$package" "$work/release"
mkdir "$package/docs" "$package/amiga"
cp docs/file-cli.md docs/containers.md docs/MACOS.md "docs/RELEASE-$version.md" "$package/docs/"
cp docs/README-macos.txt "$package/README.txt"
LC_ALL=C sed "s/%VERSION%/$version/g" amiga/StringRipper.guide > "$package/amiga/StringRipper.guide"
cp LICENSE regex-user-presets.ini src/psl_data.hpp "$package/"
cat third_party/pcre2/LICENCE.md third_party/pcre2/deps/sljit/LICENSE > "$package/PCRE2-LICENCE.md"

verify_both() {
    lipo "$1" -verify_arch arm64
    lipo "$1" -verify_arch x86_64
}

config=(-G "Unix Makefiles" -DSR_FILES_ONLY=ON -DCMAKE_BUILD_TYPE=Release
        "-DCMAKE_OSX_SYSROOT=$sdk" "-DPython3_EXECUTABLE=$python"
        "-DSQLite3_INCLUDE_DIR=$sdk/usr/include" "-DSQLite3_LIBRARY=$sdk/usr/lib/libsqlite3.tbd")
formats="ADF"
if [[ -d offline ]]; then
    [[ -z ${SR_MAC_ARCHIVE:-} && -z ${SR_MAC_ANCIENT:-} ]] || die "Use the bundled sources without external prefixes."
    cp offline/libarchive/COPYING "$package/libarchive-COPYING"
    cp offline/ancient/LICENSE "$package/Ancient-LICENSE"
    cp offline/ancient/LICENSE.bzip2 "$package/Ancient-LICENSE.bzip2"
    config+=(-DSR_OFFLINE_KIT=ON "-DZLIB_INCLUDE_DIR=$sdk/usr/include" "-DZLIB_LIBRARY=$sdk/usr/lib/libz.tbd"
             "-DICONV_INCLUDE_DIR=$sdk/usr/include" "-DLIBICONV_PATH=$sdk/usr/lib/libiconv.tbd"
             "-DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew;/usr/local")
    formats="$formats ZIP LhA DMS"
elif [[ -n ${SR_MAC_ARCHIVE:-} ]]; then
    prefix=$(cd "$SR_MAC_ARCHIVE" && pwd)
    verify_both "$prefix/lib/libarchive.a"
    cp "$prefix/COPYING" "$package/libarchive-COPYING"
    config+=("-DLibArchive_INCLUDE_DIR=$prefix/include" "-DLibArchive_LIBRARY=$prefix/lib/libarchive.a"
             "-DCMAKE_EXE_LINKER_FLAGS=-lz -lbz2 -llzma -liconv")
    formats="$formats ZIP LhA"
else
    config+=(-DCMAKE_DISABLE_FIND_PACKAGE_LibArchive=ON)
fi
if [[ ! -d offline && -n ${SR_MAC_ANCIENT:-} ]]; then
    prefix=$(cd "$SR_MAC_ANCIENT" && pwd)
    verify_both "$prefix/lib/libancient.a"
    cp "$prefix/LICENSE" "$package/Ancient-LICENSE"
    cp "$prefix/LICENSE.bzip2" "$package/Ancient-LICENSE.bzip2"
    config+=("-DANCIENT_INCLUDE=$prefix/include" "-DANCIENT_LIBRARY=$prefix/lib/libancient.a")
    formats="$formats DMS"
elif [[ ! -d offline ]]; then
    config+=(-DANCIENT_INCLUDE:PATH= -DANCIENT_LIBRARY:FILEPATH=)
fi

build_slice() {
    local cpu=$1 minimum=$2 build="$work/$1"
    local slice=("-DCMAKE_OSX_ARCHITECTURES=$cpu" "-DCMAKE_OSX_DEPLOYMENT_TARGET=$minimum")
    if [[ $cpu != "$host" ]]; then
        slice+=("-DCMAKE_SYSTEM_NAME=Darwin" "-DCMAKE_SYSTEM_PROCESSOR=$cpu")
    fi
    cmake -S . -B "$build" "${config[@]}" "${slice[@]}"
    if [[ $cpu == "$host" ]]; then
        cmake --build "$build" --parallel 2
        ctest --test-dir "$build" --no-tests=error --output-on-failure
    else
        cmake --build "$build" --target stringripper --parallel 2
    fi
    lipo "$build/stringripper" -verify_arch "$cpu"
    otool -l "$build/stringripper" | awk -v target="$minimum" '
        $1 == "cmd" { cmd=$2 }
        (cmd == "LC_BUILD_VERSION" && $1 == "minos") ||
        (cmd == "LC_VERSION_MIN_MACOSX" && $1 == "version") {
            found=($2 == target || $2 == target ".0")
        }
        END { exit !found }' || die "Unexpected deployment target for $cpu."
    otool -L "$build/stringripper" | awk '
        NR > 1 && $1 !~ /^\/(usr\/lib|System\/Library)\// {
            print "External dependency: " $0; bad=1
        }
        END { exit bad }'
    cp "$build/stringripper" "$work/release/stringripper-$cpu"
}

build_slice arm64 11.0
build_slice x86_64 10.15
lipo -create "$work/release/stringripper-arm64" "$work/release/stringripper-x86_64" \
    -output "$package/stringripper"
verify_both "$package/stringripper"
printf 'StringRipper %s\nDeployment targets: arm64 11.0 / x86_64 10.15\nContainers: %s\nLocal tests: %s\n' \
    "$version" "$formats" "$host" > "$package/BUILD.txt"
(
    cd "$package"
    shasum -a 256 BUILD.txt README.txt LICENSE PCRE2-LICENCE.md regex-user-presets.ini psl_data.hpp stringripper docs/* amiga/* > SHA256SUMS
    for notice in Ancient-LICENSE* libarchive-COPYING; do
        if [[ -f $notice ]]; then shasum -a 256 "$notice" >> SHA256SUMS; fi
    done
    cd "$work"
    zip -Xqr "release/$name.zip" "$name"
    (cd release && shasum -a 256 "$name.zip" > "$name.sha256")
    unzip -q "release/$name.zip" -d check
    cd "check/$name"
    shasum -a 256 -c SHA256SUMS
)

cli="$work/check/$name/stringripper"
for cpu in arm64 x86_64; do
    lipo "$cli" -thin "$cpu" -output "$work/extracted-$cpu"
    cmp "$work/release/stringripper-$cpu" "$work/extracted-$cpu" || die "ZIP slice mismatch for $cpu."
done
[[ $("$cli" --version) == "StringRipper $version" ]] || die "Unexpected CLI version."
"$cli" --list-user-presets | grep -F 'Support ticket IDs'
"$python" -B tests/file_commands.py "$cli"
"$python" -B tests/local_paths.py "$cli"
if [[ $formats == *ZIP* ]]; then
    "$python" -B tests/file_qa.py "$cli" "$work" --archives
else
    "$python" -B tests/file_qa.py "$cli" "$work"
fi
"$python" -B - "$cli" "$formats" <<'PY'
import sys
import tempfile
from pathlib import Path
sys.path.insert(0, "tests")
from local_containers import archives, disks, image, scan

with tempfile.TemporaryDirectory() as work:
    root = Path(work)
    if "ZIP" in sys.argv[2]:
        archives(root)
    else:
        for ext in ("zip", "lha"):
            path = root / ("disabled." + ext)
            path.write_bytes(b"sample")
            assert not scan(path, b"unsupported")
    if "DMS" in sys.argv[2]:
        disks(root)
    else:
        path = root / "disabled.dms"
        path.write_bytes(b"sample")
        assert not scan(path, b"unsupported")
        for fast in (False, True):
            path = root / "test.adf"
            path.write_bytes(image(fast))
            assert scan(path) == [(str(path) + " :: Garden/Blüte.txt", 520)]
PY
cp "$cli" "$work/release/stringripper"
(
    cd "$work/release"
    shasum -a 256 stringripper* "$name.zip" > SHA256SUMS
    shasum -a 256 -c SHA256SUMS
)
mkdir "$out"
mv "$work"/release/* "$out/"
echo "Verified $out/$name.zip ($formats) on $host, macOS $(sw_vers -productVersion)"
(cd "$out" && shasum -a 256 "$name.zip")
