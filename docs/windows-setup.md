# Windows x64 file edition setup

Setup installs the files from the matching ZIP for the current user.
It requires an interactive session and runs without requesting elevation.
It creates no shortcuts, registry entries, services or updater. No program
starts automatically. There is no separate uninstaller.

## Verify and choose a package

Use either `StringRipper-1.8.0-windows-x64-files.zip` or
`StringRipper-1.8.0-windows-x64-files-setup.exe`. In PowerShell, check
the file you chose against its line in the release SHA256SUMS.

~~~powershell
Get-FileHash -Algorithm SHA256 -LiteralPath .\StringRipper-1.8.0-windows-x64-files.zip
~~~

For setup, substitute the setup filename. Stop if the hash differs.
For portable use, extract the complete ZIP into a fresh writable folder,
then open `StringRipper.exe`. The two packages contain the same files.
Verify the files before first launch, which can move the starter presets.

## Install with setup

1. Compare the setup file's SHA-256 with the checksum supplied for this
   build. Open setup as your normal user.
2. Review **Parent folder**. The default is
   `%LOCALAPPDATA%\Programs\StringRipper`. To change it, type an absolute
   path such as `D:\Apps\StringRipper` on a writable local drive. Avoid
   network drives, links and junctions.
3. Check **New installation folder** before selecting **Install files**.
   Setup appends `1.8.0-files` for this release. The
   resulting path may contain up to 220 characters. Setup creates missing
   parent folders and refuses an existing version folder, even an empty one.
4. After installation, open `StringRipper.exe` for the [window](file-gui.md)
   or use `stringripper-cli.exe` for [file commands](file-cli.md).

If setup fails, leave any partial files in place. Check free space and
write access. Retry under a different parent and verify the fresh copy.

## Upgrade or roll back

Close StringRipper before backing up your work. **About** shows the active
data folder, normally `data\` beside the executable. It can also be
`%LOCALAPPDATA%\StringRipper\data\`. Save the entire folder, including
settings, presets, backups and the workspace database with any journal
files. Back up separate CLI databases and exports too.

Install the next build alongside the previous one. Keep the old folder
and backup until you have checked the new build. To reuse portable data,
copy your backup into the new version's absent `data\` folder before first
launch. Preserve both copies if data already exists. To roll back, close
the new build and reopen the previous executable with its original data.
If the builds share a data folder, back up newer changes before restoring
the earlier snapshot.

For another copy of this release, choose a different parent. The file edition
shares one window per running edition. Close it before testing a
different build so the older window cannot receive your files.

## Manual removal

1. Close the application and back up your data. Use the original
   `SHA256SUMS` from the matching ZIP as the list of shipped files. Paths
   are relative to the version folder.
2. For each listed file still present, compare its SHA-256 with the matching
   line. For example, in PowerShell from the version folder, run
   `Get-FileHash -LiteralPath .\StringRipper.exe -Algorithm SHA256`.
   Remove only unchanged package files. Keep modified, unlisted or uncertain
   files. The GUI may have moved the starter presets into `data\`.
3. Keep the installed manifest unless it matches the original copy.
   Remove only empty package folders. Leave shared parents, personal files
   and other versions intact.
