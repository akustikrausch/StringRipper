# stringripper 1.8.0 file edition

search local files, supported archives and disk images. filter results and export a selection.

- windows x64 has a [window](docs/file-gui.md) and [console](docs/file-cli.md). choose the portable zip or [per-user setup](docs/windows-setup.md).
- macos has a [universal command line tool](docs/MACOS.md). start with `./stringripper --help`.
- classic amiga has a [workbench interface](amiga/README), [amigaguide](amiga/StringRipper.guide) and arexx. press d in the window to try the example. choose one archive. use -4pen for four colours.

see [formats and limits](docs/containers.md) and [release notes](docs/RELEASE-1.8.0.md).
check the matching sha-256 before use. unpack into a fresh folder and keep your old files while testing.

## build and test

use cmake 3.20 or newer, a c++20 compiler and sqlite3 development files. libarchive and ancient enable the additional archive readers. python 3 enables the command tests.

~~~sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
~~~

see the [windows build](docs/windows-build.md) and [macos build](docs/macos-build.md) for libraries and packaging. for classic amiga use vbcc with the aos68k target, vasm and the amiga ndk. packaging requires jlha and lha. set VBCC and NDK_INCLUDE to the local tool and header folders. use fresh output directories.

~~~sh
sh amiga/build.sh build-68k
python3 -B amiga/package.py build-68k dist-68k
python3 -B amiga/package.py --four-pens build-68k dist-68k
~~~
