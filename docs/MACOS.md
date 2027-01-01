# StringRipper 1.8.0 for macOS

This package is a Terminal command for local files and folders.
The 1.8.0 release includes ZIP, LhA/LZH, ADF and DMS readers. See
[limits](containers.md). For local builds check Containers in `BUILD.txt`.
No compiler or installation step is required.

## Verify and start

Place the release ZIP and its matching .sha256 file in a new folder.
Open Terminal in that folder. Stop if either check fails. The archive
creates a folder with the same base name. Always use an empty destination.

~~~bash
shasum -a 256 -c StringRipper-1.8.0-macos.sha256 &&
unzip -n -q StringRipper-1.8.0-macos.zip &&
cd StringRipper-1.8.0-macos &&
shasum -a 256 -c SHA256SUMS &&
./stringripper --version &&
./stringripper --help
~~~

If macOS blocks launch, keep the system protections in place and check
with the distributor. For a first scan, create a plain text file named
`garden.txt` containing `Tulip17` next to the executable.

~~~bash
./stringripper --file garden.txt --regex 'Tulip[0-9]+' --format json
~~~

Expect one match. See [file commands](file-cli.md) for filters, exports
and exit codes. Quote paths containing spaces. Choose a new output file.

## Upgrade, roll back and remove

Close running commands. Back up your edited presets, exports and any
workspace databases with their companion files. Check each working
directory for `stringripper-sessions.sqlite` and any paths set with
`--db`. Keep your working files outside the unpacked program folder.

Unpack the update in a fresh parent. Verify both checksums, then scan
a small file before switching scripts to the new executable. Test with
a separate workspace. Keep the old copy and its data for rollback.
To revert, restore the previous command path and use its original data.
To remove, keep your own files and delete only unchanged package files
listed in the original manifest, then the manifest and empty directories.

## Runtime evidence

The universal executable ran on Apple Silicon with macOS 26.7.3.
The Intel slice was inspected but has no native runtime result.
The deployment targets are macOS 11.0 for arm64 and 10.15 for x86_64.
Earlier macOS versions than the tested host remain unverified.
