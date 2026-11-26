<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Development

## Building

Needed: a C++20 compiler, CMake, Ninja, Qt 6.6 or later (Quick, Quick
Controls 2, Widgets), KDE Frameworks 6.8 or later (extra-cmake-modules,
Kirigami, KI18n, KCoreAddons), and exiv2 0.28 or later for the metadata of
pictures. At run time: the Breeze style for Qt Quick
(`qqc2-desktop-style`), `pdftoppm` and `pdfinfo` from Poppler for PDF
documents and their metadata, and `tesseract` with the data for at least
one language for PDF documents with text.

On openSUSE Tumbleweed the development packages are `qt6-base-devel`,
`qt6-declarative-devel`, `qt6-quickcontrols2-devel`, `qt6-widgets-devel`,
`kf6-extra-cmake-modules`, `kf6-kirigami-devel`, `kf6-ki18n-devel`,
`kf6-kcoreaddons-devel` and `libexiv2-devel`; `pdftoppm` and `pdfinfo` are
in `poppler-tools`, `tesseract` in `tesseract-ocr`, and its languages in
packages named `tesseract-ocr-traineddata-…`.

```sh
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build
build/bin/obfuskate some-file.png
```

`cmake --install build` installs the program, the launcher entry, the Dolphin
menu entry, the metainfo and the icon. `xargs rm < build/install_manifest.txt`
removes them again.

The launcher entry and the Dolphin entry are generated from the `.desktop.in`
files in `data/` with the full path of the installed program, so that they
work from a prefix that is not in the session's `PATH`.

CMake prints `error: No such remote 'origin'` in a checkout without a remote.
It comes from KDE's CMake settings and is harmless.

## Flatpak

`flatpak/io.github.n4n0gh.obfuskate.yml` builds Obfuskate on the KDE runtime.
The runtime has no Poppler, so the manifest builds it first, with everything
but the library and the command line tools turned off, and removes all tools
except `pdftoppm` and `pdfinfo`. `poppler-data` is included for documents in
Chinese, Japanese and Korean.

exiv2 is built as the library alone, for the metadata of pictures.

Tesseract and Leptonica, which it reads pictures with, are built the same
way for PDF documents with text. The `tessdata` module lists the languages
that are included, from the small and quick `tessdata_fast` set. The sandbox
has no network, so a language cannot be fetched later: adding one means
adding its file and checksum there.

```sh
flatpak-builder --user --install --force-clean build-flatpak flatpak/io.github.n4n0gh.obfuskate.yml
flatpak run io.github.n4n0gh.obfuskate
```

The sandbox is given the display, the graphics device and the home folder,
and no network. With the home folder, a file opened from Dolphin is read
where it is and the copy is suggested next to it. Files elsewhere are opened
through the portal; for those the suggested folder is not the original's.

Flatpak exports launcher entries but not Dolphin's menu entries. The README
has the entry that users add by hand; it starts the Flatpak with
`--file-forwarding`.

How a version gets to users is described in [Releasing](releasing.md).

## Trying changes

There are no automated tests in the repository yet. What a change should be
checked against:

- An image and a PDF document of several pages: draw with both tools, undo
  and redo across pages, save as PNG, JPEG and PDF.
- `pdftotext` on a saved PDF document prints nothing.
- Saving a PDF document asks for the kind. **Save as Pictures**: `pdftotext`
  prints nothing. **Save with Text**: `pdftotext` prints the text that is
  still visible and nothing of what was covered, also for a word half under
  a bar; the document looks the same as the one saved as pictures; text can
  be selected in Okular and the selection sits on the words.
- **Cancel** while a long document is read or written: the window is usable
  again at once, no file appears, no `tesseract` process is left running,
  and a file that was to be replaced is unchanged.
- With `tesseract` not installed: saving a PDF document does not ask and
  writes pictures.
- A photo from a camera or a phone, a PNG file with a comment, and a PDF
  document with a title and an author, each saved without opening
  **Metadata…**: `exiftool` and `pdfinfo` find nothing of the original in
  the copy, and for the PDF document no producer and no date either.
- The same three with entries switched on and one changed: the copy has
  exactly those, with the changed text. A photo never comes out with a
  thumbnail or an orientation, whatever is switched on.
- A saved PDF document opens in Okular and passes
  `gs -q -dNOPAUSE -dBATCH -sDEVICE=nullpage` without a message.
- **Cancel** in the Metadata dialog changes nothing; **OK** with a change
  makes closing the window ask.
- A file that cannot be opened shows a message and leaves the open document
  alone.
- Closing with unsaved changes asks; all three answers do what they say.
- The window made narrow: nothing is cut off.
- Breeze Light and Breeze Dark.

Qt's *offscreen* platform runs the application without a display, which is
enough to catch QML errors:

```sh
QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1 timeout 5 build/bin/obfuskate some-file.pdf
```

It should print nothing. (`QT_FORCE_STDERR_LOGGING` matters: on a system with
journald, warnings otherwise go to the journal and the terminal stays quiet
whatever happens.) `desktop-file-validate` and
`appstreamcli validate --no-net` check the files in `data/`.

A good first test to add would be one for `Document`: it has no dependency on
the interface and can be driven entirely through its methods.

## Conventions

- **C++**: C++20, Qt's naming, `Q_EMIT`/`Q_SIGNALS`, string literals with
  `u"…"_s`. Comments say why, not what.
- **Text for users** goes through `i18n()` or `i18nc()` in C++ and QML, with
  a context where the string alone is ambiguous. The translation domain is
  `obfuskate`. No translations are shipped yet.
- **Wording** follows the design guide: title case for buttons and titles,
  sentence case elsewhere, "…" (the character) where more input follows, no
  "you".
- **QML**: no colour values, no pixel sizes; see
  [Interface](interface.md#rules-the-interface-follows).
- **Licences**: code is GPL-3.0-or-later, data and documentation CC0-1.0,
  each file says so in an SPDX line.

## How to add things

### A tool

1. Add a value to `Document::Tool`.
2. Draw it in `Document::apply()`. It is given the page as it is at that
   point, and must only change pixels inside `op.rect`.
3. Add a checkable `Kirigami.Action` in the page's `actions` in `Main.qml`,
   in the `toolGroup`, and extend `root.tool`.

Undo, redo, saving and PDF documents need no change: they all replay the
list of operations.

A tool that needs more than a rectangle (a colour, a strength) means adding
that to `Document::Operation` and to `addOperation()`.

### A file format to save

For a format `QImageWriter` can write, add its ending to the filters of
`saveDialog`. `Document::save()` picks the format from the ending. Formats
without transparency have to be added to the list of those put on white.

### A setting

The window size is the only thing stored, in the `Settings` item at the top
of `Main.qml`; another property there is all it takes. The design guide asks
for restraint: a setting that only turns something off is usually a sign
that the default should be better.
