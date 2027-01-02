# StringRipper for Windows · file edition

Start `StringRipper.exe` without switches. Choose **Files...** or **Folders...**
for multiple selections, or drop files and folders together onto the window.
Each selection replaces the previous one. Folders include subfolders.
Press **Scan** to begin.

For a first scan, create a plain text file containing `Tulip17`. Choose
**Files...**, select that file, choose **Regex** and enter `Tulip[0-9]+`.
Press **Scan**. Look for `Tulip17`, then use **Export...** to write JSON
to a new file. For updates and removal see [Windows setup](windows-setup.md).

Passing existing paths directly to the executable starts a scan immediately.
A second launch forwards absolute paths to the open file window. If it is
busy or unavailable, check that window before retrying.

## Choose what to find

- **URLs** starts with **Crap filter** enabled to discard broken and placeholder
  links. **Regex** combines built-in patterns with your own PCRE2 expression.
  Press Enter in the pattern field to scan. **My presets → Edit presets...**
  lets you test samples, run saved cases, combine presets and save changes.
- **ASCII** includes UTF-8 and ANSI. UTF-16, Base64, Hex, Escaped and gzip/zlib
  are also enabled initially. The file pickers accept Unicode paths.
- Under **Settings**, choose 1–64 workers or leave the field blank for automatic
  selection. Narrow the scan by name (`*.txt,*.log`), size in bytes, local
  dates (`YYYY-MM-DD`) or byte range. The end offset is exclusive. Filters
  apply to outer files. Byte ranges skip [containers](containers.md).
- **Pause** changes to **Resume**. **Stop** also works while paused and can
  leave partial results. **Live** waits 1–3600 seconds after each complete
  scan. Turn it off to prevent another pass. **New only** compares complete
  scans with matching sources and settings.

## Review and export

Use **Ctrl+F** to filter by group, value, source or encoding. **By site**
groups related URL hosts. Right-click a hit to edit the **Ignore list**.
An ignored host stays hidden when you group by site or export the filtered view.
Turn off **Ignore list** to see it again.
**Dashboard** summarizes hits. Double-click a value for context.

**Details → Inspect bytes** rereads the original file at a known offset.
Move in 4 KiB steps and optionally preview PETSCII alongside ASCII.
Archive offsets are relative to each member. The inspector cannot reopen
virtual members. See [container support and limits](containers.md).

| Action | What it saves |
|---|---|
| **Ctrl+C** in the list | Selected values on the clipboard |
| **To editor** | A temporary TXT file opened with the Windows text file association. The file can remain on disk. |
| **Export...** | Filtered results. TXT groups duplicate values. CSV, JSON and SQLite retain individual hits. |
| **Workspace → Save current** | All current hits, including hidden ones. Open a session or select two to compare. |

Choose the export format in the dialog. An existing TXT, CSV or JSON file
can be replaced after confirmation. SQLite appends a session without a
replace prompt. Keep exports outside scanned folders.

## Keep your work

**About** shows the data folder. The window uses `data\` beside the executable
when writable, otherwise `%LOCALAPPDATA%\StringRipper\data\`. Back up this folder
with the application closed.

- `settings.ini` stores workers, the optional browser for **Open in** and
  panel visibility. `regex-user-presets.ini` holds presets with a `.bak` fallback.
- `workspace.sqlite` stores sessions, favorites, ignore rules and jobs.
  **Save job** keeps sources, search options, file limits and the Live interval.
  Reusing a job name replaces that job.

For scripts use [file commands](file-cli.md) via `stringripper-cli.exe`
or `StringRipper.exe --cli`. CLI `--out` requires a new file.
The CLI defaults to `stringripper-sessions.sqlite` in the working directory.
Pass `--db` with the GUI database path to share a workspace.
