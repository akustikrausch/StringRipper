# StringRipper

Small Windows tool for ripping strings out of running processes, files or whole folders.

![A running process scanned for URLs, each hit with the module and section it sat in](docs/img/process-scan.png)

Give it a process and it digs through readable memory looking for URLs or whatever regex you throw at it. Works with ASCII/ANSI/UTF-8, UTF-16 LE/BE and also unwraps one layer of Base64, hex or escaping along the way. So `https:\/\/`, `https%3A%2F%2F` and `\u002F` from JSON blobs and query strings come out as plain URLs.

gzip and zlib streams get unpacked too, in memory and files, also when they hide behind Base64. Programs love to keep JSON replies and configs compressed, `strings` only sees noise there. Own inflater, no extra library, 4 MiB per stream, the hits say `Inflated`. zlib needs the usual 32 KiB window header (`78 xx`).

Umlauts and other non-ASCII letters stay inside the string, `C:\Users\Jürgen\...` comes out whole instead of cut at the ü. UTF-8, ANSI and UTF-16 alike. Same in URLs: a path like `/ufs/Pulsación.rar` keeps its `ó`, also in the Download preset. Host names too: `https://www.münchen.de/` is found (other scripts in UTF-8 text), and `xn--` hosts show their readable form in the details. A lone non-ASCII word with nothing ASCII around it is still missed, that keeps random memory from turning into fake text.

**All instances** scans every process with the selected name in one go. Browsers like to spawn twenty of them. Each hit then says which pid it came from.

**With children** scans the selected process and everything it started below it, whatever those are called. Launchers and installers do their real work in child processes.

**Catch on start** is for the programs that are gone before you can click them: installers, updaters, helpers. Type the name into the process filter (`setup*.exe`, `.exe` optional), switch it on and hit Scan. StringRipper watches every 100 ms, scans each new instance the moment it shows up and again every Live interval until it exits. All passes add up and the results stay when it is gone. With **With children** on it also follows whatever the caught program starts, after it quit too: a setup that hands over to its child and exits is still covered. Cancel stops the wait.

Memory hits also say where they sat: `app.dll .rdata`, `mapped foo.dat`, `stack`, `heap`, `cmdline`, `env` or `private`. It's part of the source, so the filter box finds them. `cmdline` and `env` are the process's own command line and environment block, where launchers like to pass URLs and tokens. `heap` means the process heaps' base segments, everything else unnamed stays `private`.

One portable exe. No installer, no DLL mess. Really portable: workspace, update settings and presets live in a `data` folder next to the exe (`workspace.sqlite`, `update.ini`, `regex-user-presets.ini`), so the folder is the whole install. Copy it to a stick and everything comes along. In a folder you can't write to (Program Files) it uses `%LOCALAPPDATA%\StringRipper\data`, About tells you which. Older layouts move in on first start: the 1.3.0 files next to the exe and a dropped-in `regex-user-presets.ini` go into `data`, 1.2.x app data is copied once.

It checks GitHub for a newer version on startup (you get asked once, on first run) and can download and install it in place, even from another drive. Your presets and saved scans are kept. The check is off if you say no; a manual one sits behind the About button. Closing the window cancels an update in progress.

Read-window overlap keeps a hit whole instead of adding a cut-off twin. Hits from different sources stay separate (the GUI list folds repeats of a value into one row, exports keep them all); groups sort Z-A.

URL mode knows http/https, ftp, ws, rtsp, rtmp, mms, udp etc. I made the URL detector a bit picky on purpose. The host has to look real, so random memory garbage containing `://` doesn't flood the results.
Long text runs are searched too; URL schemes survive stray prefix letters, encoded URLs inside redirect links are found, and UTF-16 is read at either byte alignment.

Regex mode has presets for the usual stuff: email, IPv4/IPv6, GUIDs, API keys, JWTs, file paths, download URLs... or give it your own ECMAScript regex.

Any hit holding a JWT, also one tucked into a URL as `?access_token=...`, gets it decoded in its details: issuer, audience, subject, issued and expiry in local time, expired or not, header and payload as readable JSON. The signature is not checked and nothing goes anywhere.

## User presets

StringRipper always starts in URL mode. In regex mode the custom field starts empty and a dropdown next to it lists your presets in your order, one click applies one. Drop a `regex-user-presets.ini` next to the exe and it moves into `data` on first start. **Edit user presets...** creates, edits, validates and saves them, decoder and built-in switches included. The list is numbered; **Up**, **Down** and **Sort A-Z** set the order, which the file and the dropdown follow after **Save all**. Unsaved edits stay until you save or discard. The editor resizes and maximizes; while it's open the main window waits in the taskbar and comes back when you close it.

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

## Workspace

**Workspace...** keeps scan sessions in a local SQLite file (`data\workspace.sqlite` next to the exe), compares two sessions side by side (added, removed, unchanged) and saves named jobs: sources, profile, file filter, live interval. Process jobs follow the program name across restarts; old PID-only jobs need to be saved again. Favorite processes and paths live there too, and so does the ignore list. **Dashboard** counts findings by pattern, source and encoding. Nothing leaves your machine.

Direct ASCII/UTF-16 hits and unescaped ones carry their file offset or memory address, a bit of context and named captures like `(?<version>...)`. Double-click a hit for details, right-click to inspect the bytes, open the source file or favorite the source. The byte inspector shows offsets, hex and ASCII in three panes that scroll together, so selecting in the hex or ASCII pane copies just that, no offsets or dividers. It starts with 4 KiB around the hit, marked, and loads 4 KiB more either way. Decoded Base64/hex hits don't claim an offset.

## Ignore list

Right-click a hit and ignore its host or just that value, gone from the list. The **Ignore list** chip switches it on and off, the status line counts what it hides. Nothing gets deleted, exports just follow what you see. **Edit ignore list...** (same menu) takes one rule per line:

```text
microsoft.com      that host and all its subdomains
*telemetry*        values matching the pattern, * and ?
=https://x.y/z     exactly this value
# comment
```

Case doesn't matter. The CLI takes the same rules with `--ignore`, repeatable.

**Scan settings...** filters files by include/exclude glob (`*.txt,*.log`, `logs/*.txt`), size, modified date (YYYY-MM-DD) or byte/address range. **Pause/Resume** freezes producer and workers without losing queued work. **Live** rescans every N seconds and tells you what got added, removed, unchanged. **New only** shows what appeared since the last complete scan of the same source with the same options. Cancelled or failed scans never replace that baseline, Clear resets it.

## Results

All results sit in one list, no pages, and it stays quick with a few hundred thousand rows. The same value found again (another memory region, another encoding) is folded into one row with a count like `×50`, details and inspection use its first hit by source and offset, the filter looks at every hit. Selected rows are grey, not white.

URL mode and regex mode keep their own results and their own filter text, switching shows each mode's last scan with the filter you left there.

**By site** groups URL hosts under their registrable domain, so `cdn1.example.com`, `api.example.com` and `static.example.com` land in one `example.com` group and `a.b.example.co.uk` in `example.co.uk`. The Public Suffix List decides, `alice.github.io` and `bob.github.io` stay apart. Filter, Copy all and exports follow what you see.

**Copy all** sits right of the count on every group header: one click copies every value the list shows for that host, once each, one per line. Same thing in the header's right-click menu.

Filter by value, pattern, source or encoding, or drag a row onto the filter field: a row gives its value, a group header its host. The filter takes text dropped from anywhere, also a selection from the byte inspector.

| | |
|---|---|
| ![URLs unwrapped from JSON escapes, percent-encoding, Base64, hex and gzip/zlib](docs/img/decoders.png) | ![The same hits grouped by site under one registrable domain](docs/img/by-site.png) |
| Decoders: escaped, percent-encoded, Base64, hex and inflated URLs come out plain, umlaut hosts stay readable | By site: every host of one domain in one group |
| ![Regex mode with presets and the preset dropdown](docs/img/regex.png) | ![Finding details with a decoded JWT](docs/img/jwt-details.png) |
| Regex mode: presets, your own pattern, the preset dropdown | Details: a JWT decoded, issuer, audience, expiry in local time |

![Byte inspector with offset, hex and ASCII panes and the hit marked](docs/img/inspector.png)

## Process tools

Bottom right, next to About, a small meter shows the whole system's CPU and GPU load, updated once a second. Hover it to see how much of that is StringRipper itself.

**Info...** shows the selected process: image path, parent, start time, user, 32/64-bit, the full command line and every environment variable, selectable, with Copy all.

**Dump...** saves the selected process as a full-memory minidump (`.dmp`, opens in WinDbg or Visual Studio, and StringRipper scans it like any file). **Kill...** ends the selected process after asking. Windows' own core processes (System, csrss, lsass, winlogon and friends) are refused outright, other programs from the Windows folder and services get a second warning that defaults to No.

Esc closes the inspector, dashboard, workspace, details and info; windows with Save or Apply stay open.

## Regex limits

Regex scans run in overlapping 1024-char windows. Hits over 512 chars aren't returned, patterns over 512 bytes are refused. When the regex engine gives up on a window (complexity or stack limit) that window is skipped and the scan goes on. A nasty pattern can miss hits, it can't take the scan down. libstdc++ builds (MinGW, Linux) force its non-recursive matcher, which also rejects backreferences like `(a)\1`. The MSVC build accepts them.

## Export

**Export...** writes TXT, CSV, JSON or appends a SQLite session, and only what the filter currently shows. TXT and **Send to editor** write the list as you see it: each value once, no offsets. CSV, JSON and SQLite keep every single hit with offsets, context and captures, so do the dashboard and saved sessions. CSV cells starting with `=`, `+`, `-` or `@` get a leading quote so Excel doesn't run them.
Invalid bytes are escaped in JSON and NUL bytes in CSV; console output keeps the same bytes as a saved export.

Findings stay plain text. No clickable URLs. `Export...` and `Send to editor` write straight to disk and never touch the clipboard. This is intentional... some download managers love watching the clipboard and immediately grabbing every URL they see. `Copy selected` and `Copy all` are the only things that put anything there.

It only reads memory the current user is allowed to open. No injection, no writing into other processes, no messing around with the Windows security stuff.

Export looks basically like this:

```text
example.com  (3)

https://example.com/foo
https://example.com/bar
https://example.com/baz
```

## Some FXChainPlayer DNA inside

The process reader comes from the ripper backend I originally wrote for FXChainPlayer (`src/audio/rip_backend_win32.cpp` through `IMemoryReader`). That part does the memory region walking, integrity handling and image classification.

It gets compiled from an FXChainPlayer checkout, it's not copied into this repo.

The actual StringRipper side is pretty small: `scan_driver.hpp` throws the work over a pool of `cores - 2` (at least one, capped at 16), and `scan_core.hpp` does the detection. URLs use my own scanner, `std::regex` is only used for regex patterns.

On my 32 core machine I currently get around 277 MB/s scanning URLs and ~37 MB/s with regex. Good enough for ripping through some rather stupidly large processes :) Packed data costs what its unpacked text costs: a folder full of `.gz` changelogs takes longer with regex because there is suddenly a lot more text to read. `--no-inflate` or the gzip/zlib chip switch that off.

## Build

You need MSVC C++ build tools and an FXChainPlayer checkout.

`FXCHAINPLAYER_DIR` points to that checkout. Default is `..\VST-Player`.

```powershell
pwsh -File build.ps1
```

Result:

```text
bin\StringRipper.exe
```

Static CRT + LTO. There's also a prebuilt exe in `bin\`.

No MSVC? `build-mingw.sh` cross-builds from Linux. CMake works too:

```text
cmake -DFXCHAINPLAYER_DIR=<checkout>
```

Tests: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.

## Usage

Run it without arguments for the GUI. Pick or filter a process or file, choose URL or Regex mode, tick the encodings and hit Scan.

Drop files or folders on the window or straight on the exe. Several at once is fine, folders get walked. On the window it only sets the source and you hit Scan, on the exe it scans right away. Only one instance runs, a second launch hands its files to the first and bows out, so scans never race.

The process list follows programs as they come and go (rebuilt when you open it or search, so an idle window stays idle), and if the process you scanned exits the results clear themselves (with All instances: once the last one is gone). Progress shows a percent with two decimals, against a plan made up front: file sizes, or the readable memory regions of a process (first 2 GiB). Pause and Cancel take effect between work chunks. Crap filter (on by default in URL mode) drops placeholder and XML-namespace hosts. The Download preset catches partial URLs ending in .exe/.zip/.dmg/.pkg and the like. A bare path like `/downloads/tool/setup_2_1.zip` gets the host of a full URL from the same process or file that shares its folder (`https://cdn.example.com/downloads/tool/...`). No shared folder, or two hosts equally likely: it stays a path. The details say which URL the host came from.

Audit notes, tests and benchmark instructions are in [docs/AUDIT-1.2.md](docs/AUDIT-1.2.md).

CLI works too:

```text
StringRipper.exe --pid 4821
StringRipper.exe --name app.exe --ignore example.org   # every instance, minus the noise
StringRipper.exe --file sample.bin --preset email,apikey
StringRipper.exe --folder .\dump --regex "\bTKT-[0-9]{6}\b" --out tickets.txt
StringRipper.exe --file setup.bin --preset fileurl        # download URLs
StringRipper.exe --folder .\dump --scheme https --no-crap  # keep every host
StringRipper.exe --wait setup*.exe --out caught.txt   # catch it on start, scan until it exits
StringRipper.exe --pid 4821 --tree                       # the process and everything it started
StringRipper.exe --help
```

Saved presets and structured output (`stringripper` on macOS/Linux):

```text
StringRipper.exe --list-user-presets
StringRipper.exe --file log.txt --user-preset "Support ticket IDs" --format json --out tickets.json
StringRipper.exe --file log.txt --presets-file C:\Tools\regex-user-presets.ini --user-preset "Semantic versions" --format csv --out versions.csv
```

`--wait` polls every 100 ms and rescans every `--every N` seconds (default 2), `--tree` works with `--pid` and `--wait`. Ctrl+C ends a wait and still writes what it found. Both are Windows-only.

Also: `--no-escaped`, `--no-inflate`, `--ignore`, `--include`, `--exclude`, size/date/range filters, `--db`, `--save-session`, `--open-session`, `--compare-sessions`, `--save-job`, `--run-job`, `--list-jobs`, `--favorite`, `--favorites` and `--format sqlite`. Repeat `--user-preset` to stack patterns. Dates are Unix seconds, ranges take decimal or `0x` hex with an exclusive end. Explicit regex/decoder switches beat the preset, whatever the order.

Without `--presets-file` it reads `data\regex-user-presets.ini` next to the executable (or `regex-user-presets.ini` right next to it), not from the working directory. Exit code 0 hits, 1 no hits, 2 error (bad file, unknown preset name...).
Both CLIs reject unknown presets, schemes, missing inputs, invalid numbers and `--regex` mixed with `--preset` with exit code 2; numbers are decimal unless prefixed with `0x`.

Reading a higher-integrity process needs an elevated StringRipper. Windows being Windows :) Drag and drop keeps working when it runs elevated, the drop messages are let through on purpose.

The exe asks for nothing at startup, it runs as whoever started it (the manifest is `asInvoker`, on purpose). When a target needs more than that - a process running higher, or files you are not allowed to read - it says so and asks you to close it and start it again as administrator yourself (right-click the exe, Run as administrator). It does not silently relaunch itself. When it is running elevated the title says `[admin]`.

## Source layout

- `src/scan_core.hpp` - scanner/detector, no platform stuff, self-tested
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

## macOS / Linux

CLI only: files and folders, no process reader. Same flags as the Windows CLI, minus `--pid`, `--name`, `--wait`, `--every` and `--tree`. `build-macos.sh` makes arm64 (11.0+), x86_64 (10.15+) and a universal binary, and a GitHub Actions workflow does the same on a `v*` tag. Details, incl. building both slices on an Apple Silicon Mac, are in [`docs/MACOS.md`](docs/MACOS.md).

Akustikrausch.
