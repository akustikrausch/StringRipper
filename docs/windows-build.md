# Building the Windows file packages

Use an x64 Developer Command Prompt and matching static x64 builds of
SQLite, libarchive and zlib. Choose the static MSVC runtime. Set
`CMAKE_PREFIX_PATH` to the dependency prefix or specify the individual
CMake paths below. Tested with libarchive
3.8.9 and zlib 1.4. CMake discovers LibArchive. Builds without it report
unsupported archives. Include dependency notices from the vcpkg share
directories in any distribution. For the universal macOS build see [local dependencies](macos-build.md).

Run `python -B tests/local_paths.py EXE` and
`python -B tests/local_containers.py EXE` with a container-enabled build.
For the tested MSVC build run these commands from the repository root in
an x64 VS Developer Command Prompt, then configure the release with CMake.

```bat
git clone https://github.com/temisu/ancient.git build\ancient
git -C build\ancient checkout f8933acf37ff04ab689254a0db5a146bbe5a1d09
mkdir build\ancobj
cd build\ancobj
cl /nologo /MP2 /c /EHsc /std:c++20 /O1 /Gy /MT /I../ancient/src /I../ancient/api /I../ancient/api/ancient ../ancient/src/*.cpp ../ancient/src/common/*.cpp
lib /nologo /out:ancient.lib *.obj
cd ..\..
```

CMake looks for ancient/ancient.hpp and the ancient library. Without them
ADF remains available and DMS reports unsupported. Redistributing a binary
requires retaining Ancient's LICENSE and LICENSE.bzip2 alongside the
libarchive and zlib notices.

## Release build

With a common dependency prefix in the environment variable DEPS and
the local Ancient files above, configure and test in a fresh directory.

~~~bat
cmake -S . -B BUILD -G Ninja -DCMAKE_BUILD_TYPE=Release -DSR_STATIC_ARCHIVE=ON ^
  "-DCMAKE_PREFIX_PATH=%DEPS%" "-DANCIENT_INCLUDE=%CD%/build/ancient/api" ^
  "-DANCIENT_LIBRARY=%CD%/build/ancobj/ancient.lib"
cmake --build BUILD
ctest --test-dir BUILD --output-on-failure
~~~

If autodetection fails, specify `SQLite3_INCLUDE_DIR`, `SQLite3_LIBRARY`,
`LibArchive_INCLUDE_DIR`, `LibArchive_LIBRARY`, `ZLIB_INCLUDE_DIR` and
`ZLIB_LIBRARY` explicitly. Confirm both archive readers are enabled.

## Windows file regression

Use an isolated x64 CMake build with SQLite, libarchive, zlib, Ancient
and Python 3 available. Configure with `SR_FILES_ONLY=ON` and
`SR_STATIC_ARCHIVE=ON`. The inspector test opens hidden controls, checks
file handoff and reads a synthetic Unicode fixture. The command suites
use the two Windows entry points.

~~~bat
cmake --build BUILD --config Release
ctest --test-dir BUILD -C Release --output-on-failure -R "inspector|petscii|file_qa|local_containers|container_cancel"
~~~

## Local package checks

With the tested x64 CMake Release file build, the four dependency notices, Python 3,
NSIS and 7-Zip available locally, use a new destination on the build drive.

~~~text
python3 -B tools/package_windows.py RELEASE_DIR NOTICES_DIR NEW_DESTINATION --setup files
~~~

The builder writes a ZIP, setup executable and SHA-256 list. The outer
list covers both artifacts. The inner manifest covers all payload
files, including notices and the starter presets. The builder extracts
the setup into a new staging folder beside the destination, compares
all application bytes against the ZIP and retains the staging folder
for inspection. It never runs setup. For an independent check pass the
ZIP and a fresh scratch folder to `tests/windows_package.py`. The test
checks both manifests, follows local documentation links and compares all
files after extraction.

Check the installed files before the first window launch, since the
window can move the starter presets to its data folder. In a dedicated
Windows test session verify a new Unicode parent, an existing empty
target, a second install, paths with spaces, a read-only destination,
an interrupted copy and an upgrade alongside marker documents. Verify
that the earlier build, user edits, database and exports all survive
an upgrade and manual removal.
