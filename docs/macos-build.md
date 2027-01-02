# Building the macOS file CLI

Use a local Mac with the command line developer tools, the macOS SDK, CMake
3.20 or newer and Python 3.

## Offline Mac mini kit

Use a fresh folder in your home directory on the Mac. Keep the ZIP and
the matching .sha256 file together. Verify the archive before unpacking.
The local build includes ZIP, LhA, ADF and DMS.

~~~bash
shasum -a 256 -c StringRipper-1.8.0-macos-offline.sha256
unzip -q StringRipper-1.8.0-macos-offline.zip
cd StringRipper-1.8.0-macos-offline
bash "Build StringRipper.command"
~~~

The launcher verifies the files, builds each architecture from source, tests
the host architecture and compares both slices from the unpacked ZIP with
the originals. Each run creates a fresh folder under `dist`. It holds
`build.log` and a `release` directory with the ZIP and `SHA256SUMS`. Look
for the final `Verified` line and the ZIP checksum. Nothing is
uploaded or installed. This build needs no runner, signing identity or
prebuilt archive libraries. Keep the log, the ZIP and checksums together.
A second Mac can use the unpacked CLI directly.

To prepare this kit from a checkout, run
`python3 -B tools/package_mac_kit.py LIBARCHIVE_TAR_GZ ANCIENT_SOURCES NOTICES NEW_DEST`.
Supply the original libarchive 3.8.9 archive, the matching local Ancient
source tree with api and src, and its Ancient.txt and Ancient-bzip2.txt
notices. The build kit carries source code and license notices only.

## Plain checkout

Run from the repository root.

~~~bash
bash -n build-macos.sh
./build-macos.sh
~~~

The script builds the file CLI in two clean CMake directories with
`SR_FILES_ONLY=ON`. It uses SDK SQLite and the bundled PCRE2. The deployment
targets are macOS 11.0 for arm64 and 10.15 for x86_64. CTest runs on the
build host's architecture. A second native machine is needed to confirm the
other architecture. Minimum OS versions require separate runtime checks.

## Local archive support

A plain checkout without the offline sources reads ADF and reports unavailable ZIP, LhA and DMS
support. To include optional decoders, point either or both variables at
local prefixes with universal static libraries built for both deployment
targets. Provide these files relative to each prefix.

| variable | contents |
| --- | --- |
| `SR_MAC_ARCHIVE` | `include/archive.h`, `include/archive_entry.h`, `lib/libarchive.a` (3.4+), `COPYING` |
| `SR_MAC_ANCIENT` | `include/ancient/ancient.hpp` and companion headers, `lib/libancient.a`, `LICENSE`, `LICENSE.bzip2` |

Use libarchive with ZIP, deflate and LhA support and only SDK dependencies
(zlib, bzip2, lzma, iconv). The script checks both architectures, copies the
notices and rejects extra runtime library paths. An incompatible or missing
requested decoder fails the build or the package checks.

~~~bash
SR_MAC_ARCHIVE=/path/to/archive SR_MAC_ANCIENT=/path/to/ancient \
  SR_MAC_OUT=dist/mac-full ./build-macos.sh
~~~

## Local verification and handoff

The build runs the native CTest suite, joins both slices and unpacks the
ZIP into a fresh directory. It verifies the manifest and runs
version, preset, file-command, Unicode path and container checks through
the unpacked executable. This includes OFS and FFS, the requested
optional formats and diagnostics for omitted decoders. Tests use synthetic
inputs. The build stops on failure.

A direct build defaults to `dist/mac`. Choose a fresh `SR_MAC_OUT` for
each repeat. The directory contains `stringripper-arm64`, `stringripper-x86_64`,
the universal `stringripper`, `StringRipper-<version>-macos.zip` and
`SHA256SUMS`. The ZIP includes the universal CLI, sample presets, notices,
the suffix list source, build details and its own `SHA256SUMS`.

~~~bash
(cd dist/mac && shasum -a 256 -c SHA256SUMS)
lipo -info dist/mac/stringripper
otool -l dist/mac/stringripper-arm64 | grep -A4 LC_BUILD_VERSION
otool -l dist/mac/stringripper-x86_64 | grep -A4 LC_BUILD_VERSION
dist/mac/stringripper --version
python3 -B tests/file_commands.py dist/mac/stringripper
python3 -B tests/local_paths.py dist/mac/stringripper
~~~

For a package with both optional decoders, repeat the complete archive
suite with `python3 -B tests/local_containers.py dist/mac-full/stringripper`.
Record the Mac architecture, OS version, tested formats, CTest result and
ZIP hash in the local handoff.
