# StringRipper 1.8.0 file commands

Run these examples from the unpacked program folder. Replace the first
word `stringripper` with `.\stringripper-cli.exe` in Windows PowerShell
or `./stringripper` in macOS Terminal. Use your own input paths.
For a first check, save `Tulip17` as plain text in a new `garden.txt`.
The first scan below should return one JSON row.
The Windows file edition also accepts `StringRipper.exe --cli ...`.
Start that executable without switches for the window. For scripts, use
the console executable so your shell waits for the exit status.

~~~text
stringripper --help
stringripper --version
stringripper --file garden.txt --regex "Tulip[0-9]+" --format json
stringripper --folder garden --include "*.txt,*.log" --scheme https --format json
stringripper --file garden.zip --regex "Tulip[0-9]+" --icase --whole-word --format csv --out flowers.csv
stringripper --file notes.bin --inspect 0x80 --length 64 --petscii mixed
stringripper --filter violet --format values -- --spring.txt
~~~

## Sources and search

- Use positional paths for files or folders. Repeat `--file PATH` for
  regular files and `--folder DIR` for directories. A mismatched type
  fails before scanning. Folders recurse. Symbolic links encountered
  during traversal are skipped. Use
  `--` before positional paths that start with a dash.
- `--include GLOBS` and `--exclude GLOBS` accept comma-separated names or
  paths with `*` and `?`. A question mark matches one Unicode code point.
  Use forward slashes and quote the list.
  `--min-size` and `--max-size` are bytes. `--modified-after` and
  `--modified-before` are Unix seconds. These limits include the endpoints.
  The maximum size and upper timestamp must be positive when given.
  Omit the option for no upper bound.
- `--range-start` includes the given byte. `--range-end` stops before it.
  Numbers accept decimal or a `0x` prefix. Containers skip ranged scans.
  `--threads N` chooses 1–64 workers. Automatic selection uses up to 16.
- Default search finds URLs. `--scheme https,ftp` selects schemes.
  `--no-crap` disables the default noise filter.
- Select a PCRE2 pattern with `--regex PATTERN`, optionally `--whole-word`
  and `--icase`, or built-ins with `--preset ID,ID`. Discover the IDs with
  `--list-presets`. Patterns have a 512-byte limit. Regex matches are
  bounded to 512 characters within overlapping 1024-character windows.
- `--list-user-presets` lists profiles. Repeat `--user-preset NAME` to
  combine profiles. Select a different INI with `--presets-file PATH`.
  Explicit pattern and decoder switches take precedence.
- Turn individual decoders off with `--no-ascii`, `--no-utf16`,
  `--no-base64`, `--no-hex`, `--no-escaped`, `--no-inflate`.
- ADF support is built in. ZIP, LhA/LZH and DMS depend on the package.
  See [containers](containers.md) for limits, diagnostics and offsets.
  Selection applies to the outer file. Offsets in members are relative
  to that member. No archive is extracted to disk. A UTF-16 byte order
  mark at the start of the input fixes the byte order and alignment for
  all scan windows. A range starting after the mark uses auto-detection.
- `--inspect OFFSET` reads one local file. `--length N` accepts 1–65536
  bytes and defaults to 4096. `--petscii upper` or `--petscii mixed`
  adds a display column beside the hex and ASCII columns. PETSCII here
  is a preview, with approximations for graphic cells.

## Results

Use `--by-site` to group URLs by registrable domain. `--filter TEXT`
matches substrings of group, value, source or encoding with ASCII case
folding. Repeat `--ignore RULE`, load `--ignore-file PATH` or use saved
workspace rules with `--use-ignore`. One rule per line, with a bare group
or host, an exact value prefixed by `=`, or a value glob using `*` and
`?`. Blank lines and lines beginning with `#` are ignored.
UTF-8 rule files can start with a byte order mark. Ignoring one host
still works when multiple hosts are shown under the same site.

| `--format` | Output |
|---|---|
| `txt` | Grouped findings with available offsets, the default |
| `json` | Array of rows including group, value, encoding, source, offset, context and captures |
| `csv` | Header and rows with details |
| `list` | Grouped values with duplicates folded |
| `values` | Folded values alone, one per line |
| `stats` | Summary of visible findings |
| `sqlite` | Save a session to a workspace or create a standalone database using `--out` |

Standard output carries UTF-8 results. Use `--out NEWFILE` for a new
file. Text scan exports print a short confirmation on stdout. SQLite
reports the session ID on stderr. Existing paths are refused.
Publication uses a temporary sibling and requires hard-link support on
Unix. Errors, container warnings and session IDs go to stderr. A skipped
or incomplete container can produce a warning alongside valid results.
For complete coverage check stderr. A decoded value may have no offset.

A scan returns 0 for hits, 1 for an empty result, 2 for invalid input or
an error and 130 on interruption. Successful administrative commands,
inspection, opening and comparing sessions return 0. Ctrl+C interrupts a
scan. Windows also accepts Ctrl+Break. Interrupting before publication
leaves the destination absent. A job and session saved together share a
transaction. Jobs saved alone also roll back on interruption before commit.
The program stages text
exports before saving. A committed workspace change can persist if a later
publication or stdout write fails. Earlier stdout records persist. Keep exports and databases outside scanned folders.

## Repeated scans and saved work

~~~text
stringripper --folder garden --live 5 --passes 3 --new-only
stringripper --file notes.txt --save-job spring --save-session first --db flowers.sqlite
stringripper --run-job spring --save-session second --db flowers.sqlite
stringripper --db flowers.sqlite --list-sessions
stringripper --db flowers.sqlite --compare-sessions 1 2 --format json
stringripper --db flowers.sqlite --open-session 2 --new-since 1 --format values
~~~

`--live SECONDS` waits 1–3600 seconds between completed file or job
scans. It runs until interrupted or until `--passes N` scans finish.
Each stdout line is a JSON object with `pass`, `added`, `removed`,
`unchanged` and `rows`. `--new-only` shows all initial rows and then
only additions. Changes compare group and value. Live mode cannot save
to a workspace or output file. A bounded run returns 0 if any pass found
a match, otherwise 1.

`--db PATH` defaults to `stringripper-sessions.sqlite` in the current
directory. Reading requires an existing workspace. When writing, use a fresh path
or a StringRipper workspace. Even an existing empty file is refused.
`--save-session NAME`
appends visible rows. `--open-session ID` reads them back.
`--compare-sessions OLD NEW` emits added and removed findings in text
or JSON. `--new-since ID` selects additions to an earlier session.
Both sides use the selected filters and grouping. Use `--by-site` to
compare a site-grouped session with a scan grouped by host.

`--save-job NAME` stores inputs, file selection and search options.
Choose a fresh name. A job supports up to 1024 explicit source paths.
A folder counts as one path. Use `--list-jobs` and `--run-job NAME` to reuse them.
Relative paths are resolved in the working directory of the new run.
`--favorite PATH`, `--unfavorite PATH` and `--favorites` maintain a
local source list. Use `--format sqlite --out NEWFILE` without `--db`
or `--save-job` for a standalone session database.

Window layout, clipboard actions, opening external applications and
interactive pickers remain graphical operations. These commands
work with local files. The [Amiga guide](../amiga/StringRipper.guide)
describes the separate native port and its ARexx interface.
