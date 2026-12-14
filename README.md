# StringRipper

Shows what a program really talks to. StringRipper reads the memory of a running process, a file, a folder or a memory dump and pulls out the URLs, tokens, keys, paths and addresses hiding in there, also the ones a plain `strings` never sees because they sit in UTF-16, Base64, hex, JSON escapes or a gzip stream.

Windows, one portable exe, no installer, no DLLs. A command line version runs on macOS and Linux (files and folders).

![A running process scanned for URLs, each hit with the module and section it sat in](docs/img/process-scan.png)

## What people use it for

- Where does this installer or updater download from? Catch it the moment it starts and read the links out of it and its children.
- Which servers does a program know? Scan it, group the hosts by site, copy the lot.
- Is there a token, an API key or a path with a user name sitting in memory or in a dump?
- What is in this binary blob, log folder or crash dump? Drop it on the window.

It only reads. No injection, no writing into other processes, no driver, nothing leaves your machine. It reads what the user who started it is allowed to read, and says so when a target needs an elevated start.

## Three steps

1. Pick a source: type a process name or pick one from the list, or drop files and folders on the window.
2. Choose **URLs** or **Regex** and hit **Scan** (or Enter). Pause and Stop take its place while it runs.
3. Filter, group, copy, open, export. Click a hit and the panel on the right tells you the rest.

![The start page: one row for source, mode and Scan, the three steps below](docs/img/start.png)

Source, mode and Scan sit in one row at the top, scope and decoders in the row below, everything else belongs to the results. Every chip explains itself when you hover it.

## Sources

**A process.** Readable committed memory, up to 2 GiB per process. Each hit says where it sat: `app.dll .rdata`, `mapped foo.dat`, `stack`, `heap`, `cmdline`, `env` or `private`. `cmdline` and `env` are the process's own command line and environment block, where launchers like to pass URLs and tokens.

**All instances** scans every process with the selected name in one go, each hit says which pid it came from.

**With children** scans the selected process and everything it started below it, whatever those are called. Launchers and installers do their real work in child processes.

**Catch on start** is for the programs that are gone before you can click them: installers, updaters, helpers. Type the name into the process field (`setup*.exe`, `.exe` optional), switch it on and hit Scan. StringRipper watches every 100 ms, scans each new instance the moment it shows up and again every Live interval until it exits. All passes add up and the results stay when it is gone. With **With children** on it also follows whatever the caught program starts, after it quit too. **Stop** ends the wait.

**Files, folders, dumps.** Drop them on the window or on the exe, several at once is fine, folders get walked. **Settings** narrows files by include/exclude glob (`*.txt,*.log`, `logs/*.txt`), size, modified date (YYYY-MM-DD) or byte/address range.

**Live** rescans every N seconds and tells you what got added, removed, unchanged. **Pause/Resume** freezes a scan without losing queued work.

## What it finds

**URL mode** knows http/https, ftp, ws, rtsp, rtmp, mms, udp etc. The detector is picky on purpose: the host has to look real, so random memory containing `://` doesn't flood the results. The **Crap filter** (on by default) drops placeholder and XML-namespace hosts. Hosts with umlauts are found (`https://www.münchen.de/`), `xn--` hosts show their readable form in the details.

**Regex mode** has presets for the usual stuff: email, IPv4/IPv6, GUIDs, API keys, JWTs, file paths, download URLs. Or give it your own pattern in ECMAScript syntax, with named groups like `(?<version>...)` that show up as captures. Patterns are run by PCRE2 with its JIT, on every platform the same, lookbehind and backreferences included.

The **Download** preset catches partial URLs ending in .exe/.zip/.dmg/.pkg and the like. A bare path like `/downloads/tool/setup_2_1.zip` gets the host of a full URL from the same process or file that shares its folder. No shared folder, or two hosts equally likely: it stays a path. The details say which URL the host came from.

Any hit holding a **JWT**, also one tucked into a URL as `?access_token=...`, gets it decoded in its details: issuer, audience, subject, issued and expiry in local time, expired or not, header and payload as readable JSON. The signature is not checked.

## Decoders

ASCII/ANSI/UTF-8 and UTF-16 LE/BE at either byte alignment, plus one layer of:

- **Base64** and **Hex**
- **Escaped**: `https:\/\/`, `https%3A%2F%2F` and `\u002F` from JSON blobs and query strings come out as plain URLs
- **gzip/zlib**: streams get unpacked, in memory and files, also behind Base64. Programs love to keep JSON replies and configs compressed. Own inflater, 4 MiB per stream, the hits say `Inflated`

Umlauts and other non-ASCII letters stay inside the string, `C:\Users\Jürgen\...` comes out whole instead of cut at the ü. A lone non-ASCII word with nothing ASCII around it is still missed, that keeps random memory from turning into fake text.

## Results

All results sit in one list, no pages, quick with a few hundred thousand rows. The same value found again (another region, another encoding) folds into one row with a count like `×50`. URL mode and regex mode keep their own results and filter.

- **Filter** by value, pattern, source or encoding, or drag a row onto the filter field.
- **By site** groups hosts under their registrable domain: `cdn1.example.com` and `api.example.com` land in `example.com`, `a.b.example.co.uk` in `example.co.uk`. The Public Suffix List decides.
- **Copy all** on a group header copies every value of that host, once each.
- **New only** shows what appeared since the last complete scan of the same source with the same options.
- **Details**, the panel on the right, follows the row you are on: the whole value, site and host, where it was found and how often, the text around it, a token decoded. Close it for a wider list. Double-click a row to get all of it as text in a window.
- The tag says how a hit was found, each kind in its own colour: plain, UTF-16, Base64 or hex, escaped, inflated.
- Ctrl+F goes to the filter, Ctrl+C copies the selected rows.

The panel's buttons and the right-click menu do the rest:

**Copy URL** (regex mode: **Copy value**) puts that one hit on the clipboard.

**Open in ...** hands the link to a browser of your choice: a portable one, a sandboxed one, one behind a proxy. Set its name and program under **Settings**, the entry then shows up for http, https and ftp links. Only that program is started, with the link as its one argument. StringRipper never opens anything in the system's default browser.

**Inspect bytes** shows offsets, hex and ASCII in three panes that scroll together, 4 KiB around the hit, more on demand.

| | |
|---|---|
| ![URLs unwrapped from JSON escapes, percent-encoding, Base64, hex and gzip/zlib](docs/img/decoders.png) | ![The same hits grouped by site under one registrable domain](docs/img/by-site.png) |
| Decoders: escaped, percent-encoded, Base64, hex and inflated URLs come out plain, umlaut hosts stay readable | By site: every host of one domain in one group |
| ![Regex mode with the ready patterns and a decoded token](docs/img/regex.png) | ![Finding details with a decoded JWT](docs/img/jwt-details.png) |
| Regex mode: ready patterns, your own, your presets | Details window: a JWT decoded, issuer, audience, expiry in local time |

![Byte inspector with offset, hex and ASCII panes and the hit marked](docs/img/inspector.png)

### Ignore list

Right-click a hit and ignore its host or just that value, gone from the list. The **Ignore list** chip switches it on and off, the status line counts what it hides. Nothing gets deleted, exports just follow what you see. **Edit ignore list...** (same menu) takes one rule per line:

```text
microsoft.com      that host and all its subdomains
*telemetry*        values matching the pattern, * and ?
=https://x.y/z     exactly this value
# comment
```

Case doesn't matter. The CLI takes the same rules with `--ignore`, repeatable.

## Process tools

All in the **Process** menu. **Info...** shows the selected process: image path, parent, start time, user, 32/64-bit, the full command line and every environment variable, selectable, with Copy all.

**Dump memory...** saves the selected process as a full-memory minidump (`.dmp`, opens in a debugger, and StringRipper scans it like any file). **Kill...** ends the selected process after asking. Windows' own core processes are refused outright, other programs from the Windows folder and services get a second warning that defaults to No.

A small meter in the status bar shows the whole system's CPU and GPU load. Hover it to see StringRipper's own share.

## Speed and load

A scan of a large process is a lot of bytes. 1.7 got rid of most of the work:

- A map of each block, built with SSE2, marks where text can be at all. The extractors only look there. Same results, a fraction of the time on binary data.
- Regex runs on PCRE2's JIT instead of `std::regex`.
- A pattern that backtracks without end (`(a+)+b` and friends) is cut off per window after a fixed number of steps. It can miss hits there, it can't take the scan down.

Measured here on a 32 core machine against a test process holding 1.9 GB of mixed binaries, 1.6.0 and 1.7.0, same results:

| scan | 1.6.0 | 1.7.0 |
|---|---|---|
| URLs | 3.8 s, 35 s of CPU | 2.9 s, 14 s of CPU |
| all eight regex presets | 98 s, 970 s of CPU | 4 s, 29 s of CPU |
| a pattern that backtracks without end | not done after 15 minutes | 7 to 12 s |

One worker does roughly 250 MB/s in URL mode, the rest of the wall time is reading the process.

Workers run below normal priority, so whatever else you do goes first. **Settings** has a **Workers** field (CLI: `--threads N`) when a scan should take fewer cores than the default of cores minus two, at most 16.

Packed data costs what its unpacked text costs: a folder full of `.gz` files takes longer because there is suddenly a lot more text to read. The gzip/zlib chip or `--no-inflate` switch that off.

## Workspace

**Workspace** keeps scan sessions in a local SQLite file, compares two sessions side by side (added, removed, unchanged) and saves named jobs: sources, profile, file filter, live interval. Process jobs follow the program name across restarts. Favorite processes and paths live there too, and so does the ignore list. **Dashboard** counts findings by pattern, source and encoding.

## Export

**Export...** writes TXT, CSV, JSON or appends a SQLite session, and only what the filter currently shows. TXT and **To editor** write the list as you see it: each value once, no offsets. CSV, JSON and SQLite keep every single hit with offsets, context and captures. CSV cells starting with `=`, `+`, `-` or `@` get a leading quote so a spreadsheet doesn't run them.

Findings stay plain text. Export and To editor write straight to disk and never touch the clipboard, on purpose: some download managers watch the clipboard and grab every URL they see. `Copy`, `Copy all` and `Copy URL` are the only things that put anything there.

```text
example.com  (3)

https://example.com/foo
https://example.com/bar
https://example.com/baz
```

## User presets

StringRipper always starts in URL mode. In regex mode your own pattern starts empty and **My presets** next to it lists your presets in your order, one click applies one. Drop a `regex-user-presets.ini` next to the exe and it moves into `data` on first start. **Edit presets...** in that menu creates, edits, validates and saves them, decoder and built-in switches included. The list is numbered; **Up**, **Down** and **Sort A-Z** set the order, which the file and the menu follow after **Save all**. Unsaved edits stay until you save or discard. The editor resizes and maximizes; while it's open the main window waits in the taskbar and comes back when you close it.

Presets can carry example lines. **Test sample** runs the patterns against pasted text (2048 chars, not saved), **Run saved cases** checks every saved line, **Add to profile** stacks presets into one scan.

Every save goes to a temp file first and the old file stays as `regex-user-presets.ini.bak`. A broken ini gets restored from it. Builds only drop the starter file when there is none.

One section per preset, only `Regex` is required. Backslashes are doubled in the file, `\n` and `\r` stand for line breaks. The editor does the escaping for you.

```ini
[Regex User Preset: Support ticket IDs]
Description=Find ticket references such as TKT-123456.
Regex=\\bTKT-[0-9]{6}\\b
Positive=TKT-123456
Negative=ABC-123456
ASCII=1
UTF-16=1
HEX=0
BASE64=0
ESCAPED=1
Custom=1
```

`Email`, `IPv4`, `IPv6`, `GUID`, `APIKey`, `JWT`, `Filepath` and `Download` switch the built-in patterns on (1) or off (0), `INFLATE` the gzip/zlib decoder (on when missing).

## Portable

Workspace, settings and presets live in a `data` folder next to the exe (`workspace.sqlite`, `settings.ini`, `update.ini`, `regex-user-presets.ini`), so the folder is the whole install. Copy it to a stick and everything comes along. In a folder you can't write to it uses `%LOCALAPPDATA%\StringRipper\data`, About tells you which.

It checks GitHub for a newer version on startup (you get asked once) and can download and install it in place. Presets and saved scans are kept. The check is off if you say no; the switch and a manual check are in Settings.

The exe asks for nothing at startup, it runs as whoever started it. When a target needs more, a process running higher or files you are not allowed to read, it says so and asks you to start it again as administrator yourself. It does not relaunch itself. Elevated, the title says `[admin]`. Only one instance runs, a second launch hands its files to the first.

## Command line

Run it without arguments for the GUI. With arguments it is a CLI:

```text
StringRipper.exe --pid 4821
StringRipper.exe --name app.exe --ignore example.org   # every instance, minus the noise
StringRipper.exe --pid 4821 --tree                     # the process and everything it started
StringRipper.exe --wait setup*.exe --out caught.txt    # catch it on start, scan until it exits
StringRipper.exe --file sample.bin --preset email,apikey
StringRipper.exe --folder .\dump --regex "\bTKT-[0-9]{6}\b" --out tickets.txt
StringRipper.exe --folder .\dump --scheme https --no-crap --threads 4
StringRipper.exe --file log.txt --user-preset "Support ticket IDs" --format json --out tickets.json
StringRipper.exe --help
```

`--wait` polls every 100 ms and rescans every `--every N` seconds (default 2), `--tree` works with `--pid` and `--wait`. Ctrl+C ends a wait and still writes what it found.

Also: `--no-ascii`, `--no-utf16`, `--no-base64`, `--no-hex`, `--no-escaped`, `--no-inflate`, `--icase`, `--ignore`, `--include`, `--exclude`, size/date/range filters, `--format txt|csv|json|sqlite`, `--db`, `--save-session`, `--open-session`, `--compare-sessions`, `--save-job`, `--run-job`, `--list-jobs`, `--favorite`, `--favorites`, `--list-user-presets`, `--presets-file`. Repeat `--user-preset` to stack patterns. Dates are Unix seconds, ranges take decimal or `0x` hex with an exclusive end. Explicit regex/decoder switches beat the preset, whatever the order.

Exit code 0 hits, 1 no hits, 2 error. Unknown presets, schemes, missing inputs and bad numbers are errors.

## macOS / Linux

`stringripper`, CLI only: files and folders, no process reader, no window. Same flags as the Windows CLI minus `--pid`, `--name`, `--wait`, `--every` and `--tree`. Releases carry a universal macOS binary (arm64 11.0+, x86_64 10.15+). After download:

```text
xattr -dr com.apple.quarantine StringRipper-macos
chmod +x StringRipper-macos
```

`build-macos.sh` builds it, details in [`docs/MACOS.md`](docs/MACOS.md).

## Limits

- Regex scans run in overlapping 1024-char windows. Hits over 512 chars aren't returned (JWTs are matched by hand and may be longer), patterns over 512 bytes are refused.
- 2 GiB of readable memory per process, 4 MiB per unpacked stream.
- Decoded Base64/hex/gzip hits have no offset of their own.
- A process that lives under 100 ms can slip past Catch on start.

## Build

You need the MSVC C++ build tools and an FXChainPlayer checkout: the process reader is the ripper backend I wrote for FXChainPlayer (`src/audio/rip_backend_win32.cpp`), compiled from there, not copied here. `FXCHAINPLAYER_DIR` points to it, default `..\VST-Player`.

```powershell
pwsh -File build.ps1
```

gives `bin\StringRipper.exe`, static CRT + LTO. A prebuilt exe is in `bin\`. No MSVC? `build-mingw.sh` cross-builds from Linux. CMake works too (`-DFXCHAINPLAYER_DIR=<checkout>`).

Tests: `cmake -S . -B build && cmake --build build && ctest --test-dir build`. Audit notes and benchmark instructions are in [docs/AUDIT-1.2.md](docs/AUDIT-1.2.md).

## Third-party code

- [PCRE2](https://github.com/PCRE2Project/pcre2) 10.49 with its JIT compiler (sljit), in `third_party/pcre2`. BSD licences, see `third_party/pcre2/LICENCE.md`. Copyright University of Cambridge, Zoltan Herczeg and contributors.
- The Public Suffix List (`src/psl_data.hpp`), Mozilla Public License 2.0, publicsuffix.org.
- SQLite, public domain, from the FXChainPlayer checkout.

Everything else is written here: URL detector, extractors, decoders, the inflater, the JWT reader.

## Source layout

- `src/scan_core.hpp` - scanner/detector, no platform stuff, self-tested
- `third_party/pcre2/` - the regex engine, one translation unit (`pcre2_all.c`)
- `src/regex_presets.hpp` - portable user-preset parser, writer and backup save
- `src/result_tools.hpp` - structured exports and scan comparison
- `src/workspace.hpp` - scan jobs, file selection and session comparison
- `src/session_store.hpp/.cpp` - SQLite persistence adapter
- `src/scan_driver.hpp` - worker pool for memory + files
- `src/scan_service.hpp` - shared file-scan use case for GUI and CLI
- `src/process_scan_win32.hpp` - Windows process-reader adapter, catch on start
- `src/process_info_win32.hpp` - command line, environment, parent, user
- `src/watch.hpp` - name matching, process tree, catch bookkeeping
- `src/inflate.hpp` - gzip/zlib inflater
- `src/token_tools.hpp` - JWT reader
- `src/domain_tools.hpp`, `src/psl_data.hpp` - registrable domains, punycode; the Public Suffix List (MPL 2.0, publicsuffix.org), `tools/gen_psl.py` refreshes it
- `src/process_guard_win32.hpp` - which processes Kill refuses or warns about
- `src/file_read.hpp` - folder crawling
- `src/main.cpp` - Win32 GUI + CLI
- `src/cli_main.cpp` - portable CLI for macOS/Linux (files/folders, no process reader)
- `src/StringRipper.rc`, `src/version.h`, `src/StringRipper.ico` - icon + version info
- `tests/` - core/driver tests
- `docs/MACOS.md` - how the macOS build works and how to build it
- `docs/ARCHITECTURE.md` - dependency boundaries and workspace design
- `CODE_STYLE.md` - some rules so the native code doesn't turn into complete spaghetti

Akustikrausch.
