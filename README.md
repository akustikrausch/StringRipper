# stringripper 1.8.0 · file edition

find urls or use regular expressions to search local files, archives and amiga disk images. see where each match came from, filter the results and export the rows you need.

## downloads

| platform | direct download | included |
| --- | --- | --- |
| windows x64 | [installer](https://github.com/akustikrausch/StringRipper/releases/download/v1.8.0/StringRipper-1.8.0-windows-x64-files-setup.exe) · [portable zip](https://github.com/akustikrausch/StringRipper/releases/download/v1.8.0/StringRipper-1.8.0-windows-x64-files.zip) | gui and cli |
| macos | [universal zip](https://github.com/akustikrausch/StringRipper/releases/download/v1.8.0/StringRipper-1.8.0-macos.zip) | command line for apple silicon and intel |
| classic amiga | [68k lha](https://github.com/akustikrausch/StringRipper/releases/download/v1.8.0/StringRipper-1.8.0.lha) | workbench, arexx, installer and amigaguide |

[release notes](https://github.com/akustikrausch/StringRipper/releases/tag/v1.8.0) · [sha-256 checksums](https://github.com/akustikrausch/StringRipper/releases/download/v1.8.0/SHA256SUMS) · [supported formats and limits](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/containers.md)

## windows

drop files or folders into the window, choose **urls** or **regex** and press **scan**. here, filtering for `trails` leaves 9 of 16 links. the details panel shows the file inside the zip and the byte offset of the selected link.

![stringripper 1.8.0 on windows with nine filtered links grouped by host and the selected match in paths.txt](docs/img/stringripper-1.8-windows.png)

[window guide](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/file-gui.md) · [installation and updates](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/windows-setup.md) · [command line](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/file-cli.md)

## classic amiga

unpack the lha into an empty drawer and open **install**. choose a destination, then your processor and workbench icons. use **68000** if unsure. **classic** suits four-colour or non-interlaced screens. **colour** includes a classic fallback.

press **d** in the window to load eight example links. **unique** groups them into six values. type `park` in **filter** and press return to see the three shown below.

![stringripper 1.8.0 on a real amiga 1200 with a 68040 showing three unique links and a repeated match](docs/img/stringripper-1.8-amiga.png)

amigaos 2.04 or later · 640 × 200 or larger · 1 mib recommended for workbench. the 68000, 020, 030, 040 and 060 builds need no fpu. the 060 was tested in emulation. search one file at a time. results grow with available ram.

[getting started](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/amiga/README) · [amigaguide and arexx commands](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/amiga/StringRipper.guide)

## macos

open terminal in the unpacked folder. for a first search, save `Tulip17` in a plain text file named `garden.txt` alongside the program.

```sh
./stringripper --file garden.txt --regex 'Tulip[0-9]+' --format json
```

tested on apple silicon. intel and older macos versions remain unverified.

[macos setup](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/MACOS.md) · [command line](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/docs/file-cli.md)

## source

use the [1.8.0 source, installer and build instructions](https://github.com/akustikrausch/StringRipper/tree/601d80e2fcf4aede61ae390b3cade2da681690ac#build-and-test) for the file edition. the code on `main` belongs to the [earlier 1.7.0 release](https://github.com/akustikrausch/StringRipper/blob/v1.7.0/README.md).

[mit license](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/LICENSE) · [pcre2](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/third_party/pcre2/LICENCE.md) · [public suffix list](https://github.com/akustikrausch/StringRipper/blob/601d80e2fcf4aede61ae390b3cade2da681690ac/src/psl_data.hpp)
