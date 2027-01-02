# Windows and macOS containers

These limits apply to the desktop file edition. The classic Amiga
uses its own readers. See the [AmigaGuide](../amiga/StringRipper.guide)
for archive methods, memory requirements and pattern syntax.

Use the regular file or folder picker or `--file` / `--folder`. JSON and CSV
retain the source as `outer path :: member path`. Offsets start at byte zero
inside the member. The raw file inspector does not reopen virtual sources.
Filters select outer files. Byte-range scans skip containers.

ZIP (stored or deflate, single disk, classic directory) and LhA/LZH use
libarchive. Regular text members can contain UTF-16LE or UTF-16BE with
a leading byte order mark and an even byte length. Other members with
NUL bytes are skipped. The marker counts towards byte offsets.
No recursive containers, links, passwords, extraction or execution.
Limits per container are 32 MiB input, 1024 entries, 8 MiB per member and
32 MiB decompressed total. Cancellation is checked between 64 KiB reads,
headers and 32 KiB output chunks. Partial results may precede a warning.
Legacy filenames depend on libarchive's available charset conversions.

The C64 inspector defaults to ASCII. The optional PETSCII column uses
a middle dot for controls and approximates sub-cell graphics with BMP
symbols so every byte occupies one UTF-16 position.

## Amiga floppy images

The ADF walker uses the [public AmigaDOS layout](https://adflib.github.io/FAQ/adf_info.html).
It supports 512-byte blocks, DD and HD floppies, DOS variants 0–5, ordinary
files and directories, 30-byte Latin-1 names, depth 32 and 1024 entries.
Each block is claimed once. Metadata and OFS data checksums are checked.
FFS raw data blocks have no checksum. No mounting or booting occurs.

DMS requires [Ancient](https://github.com/temisu/ancient) (BSD-2-Clause).
The reader accepts up to 4 MiB of contiguous whole tracks. It places output
at the reported image offset and rejects references outside the stored range.
Without track zero it accepts only identifiable OFS data. Cancellation is
checked during header traversal, before and after the synchronous decoder
and between filesystem blocks. Protected inputs are skipped.
