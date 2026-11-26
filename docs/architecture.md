<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Architecture

Four parts, each in one place:

| Part | Where | What it is |
| --- | --- | --- |
| `Document` | `src/document.*` | The file being censored. Knows nothing about the screen. |
| `Metadata` | `src/metadata.*` | What the file says about itself, and how the part that is kept gets into a saved file. Used by `Document` only. |
| `PageView` | `src/pageview.*` | A Qt Quick item that paints one page of a `Document`. |
| Interface | `src/qml/Main.qml` | Everything the user sees. Creates the `Document` and tells it what to do. |

`main.cpp` sets up the application data (which the About page shows), reads
the file name from the command line, and loads `Main.qml` with that file as
the `initialFile` property. `Document` and `PageView` are registered to QML by
`QML_ELEMENT` in the module `io.github.n4n0gh.obfuskate`.

Everything runs in the main thread. The things that take long, reading a
PDF document, reading the text of its pages and writing one, are arranged so
that the window stays responsive without threads (see below).

## How a document is held

A `Document` is a list of **pages** and a list of **operations**.

- A page is an untouched original: a `QImage` in memory for an image file, or
  the name of a PNG file in a temporary folder for a page of a PDF document.
  Its size is known either way.
- An operation is a page number, a rectangle in the pixels of that page, and
  a tool (`Fill` or `Blur`).

The originals are never changed. What the user sees and what is saved is
always *original plus operations, in order*, made by `render()`. That makes
undo simple and exact: `undo()` moves the last operation to the redo list and
the page is rendered again from its original. No copies of earlier states are
kept, so the history costs almost no memory however long it gets.

`composed(page)` is `render(page)` with a cache of one page, the one on
screen. Adding an operation applies it to the cached picture directly; undo
throws the cache away. Saving uses `render()` and leaves the cache alone.

A long PDF document therefore needs memory for one page at a time, not for
all of them. The pages wait as files in a `QTemporaryDir` that is removed when
the document is closed or replaced.

### The tools

`Document::apply()` draws one operation.

- **Fill** paints the rectangle black.
- **Blur** shrinks the area and stretches it back, both with smooth scaling.
  The factor is a third of the area's shorter side, kept between 12 and 48,
  so that a line of text ends up one or two pixels tall in the small picture.
  The detail is gone at that point; stretching only makes it look soft.
  A convolution blur was avoided on purpose: with a known kernel, such a blur
  can be partly reversed.

Rectangles are rounded outwards to whole pixels and clipped to the page.
Anything narrower or shorter than two pixels is taken for a stray click and
ignored.

## Reading PDF documents

`openPdf()` runs `pdftoppm` (from Poppler) as a separate process:

```
pdftoppm -png -r 200 -progress FILE TMPDIR/page
```

It writes one PNG file per page and, because of `-progress`, a line per
finished page on its standard error, which becomes the progress shown in the
window. When it exits, the files are listed in order of their names (the page
numbers are padded with zeros, so that is the order of the pages) and become
the pages of the document.

The document that was open stays in place until the new one has been read
completely; a file that cannot be opened leaves it untouched.

A separate process rather than a library, for three reasons: no development
package is needed to build, the window stays responsive without any
threading, and a malformed document can at worst crash `pdftoppm`.

200 dpi keeps small print readable while a page stays around 1650 × 2340
pixels.

## Writing files

`save()` looks at the ending of the file name.

- **A picture**: the current page is rendered and written with
  `QImageWriter`. For JPEG and BMP, which have no transparency, it is first
  put on white.
- **A PDF document**: `savePdfStep()` renders one page, draws it onto a page
  of a `QPdfWriter` sized to fit exactly, and schedules itself for the next
  page through the event loop. Between pages the window updates its progress
  and stays responsive. Pages keep their individual sizes and orientations.
  Pages from a PDF document are written at the 200 dpi they were read at;
  an image saved as PDF is taken to be 96 dpi.

Neither is written straight into the file. A picture is written into memory
and a PDF document into a temporary file, and from there into the file with
the metadata that is to be kept; see [Metadata](#metadata).

Both end up in a `QSaveFile`: the file appears under its name only once it
is complete, so a failure never leaves half a file behind or damages a file
being replaced.

Because a PDF document is written from pictures alone, nothing of the
original's text or structure can end up in it. That is the point of the
design, not a limitation to be fixed: see
[what a censored file protects](usage.md#what-a-censored-file-protects).

### Searchable PDF documents

The interface asks which kind of PDF document to write and passes the
answer on. `save()` with `searchable` puts a step before the writing: the text of every
page is read with `tesseract`, and `savePdfStep()` then draws the words of a
page before it draws the picture.

The rule that keeps this safe: **text only ever comes from censored
pixels.** What is handed to `tesseract` is `render(page)`, the same picture
that is saved. The original document's text is never looked at, so the text
in the result cannot hold more than its pictures show.

Two more things are done so that no text ends up *where* something was
hidden:

- Before a page is read, its censored areas are painted white in the copy
  that is read. A bar next to a word would otherwise be taken for part of
  the word, and a blurred area read as nonsense.
- `parseRecognizedText()` discards every word whose box touches the
  rectangle of an operation on that page. The first point makes for better
  reading; this one is the guarantee, and does not depend on how
  `tesseract` behaves.

Reading works like this:

- `findRecognitionLanguages()` asks `tesseract --list-langs` what is
  installed and picks the languages of the interface that are among them,
  then English. It returns what is missing, as a message, when the tool or
  its language data is not there. `textRecognitionAvailable()` is the same
  as a yes or no, for the interface to decide whether to ask at all;
  `save()` runs it again before anything is written and reports the message
  through `failed`.
- `startRecognitionJob()` starts one process per page:

  ```
  tesseract stdin stdout --dpi 200 -l deu+eng hocr
  ```

  The page goes in as a PNG picture through a pipe and the result comes back
  through another; no files are written. `--dpi` is only given for pages of
  a PDF document, where it is known. Up to as many processes run at once
  as the processor has threads, eight at most, each told to use one thread
  (`OMP_THREAD_LIMIT=1`). Pages are started one per turn of the event loop,
  and the next one whenever a process finishes.
- The result is [hOCR](https://kba.github.io/hocr-spec/1.2/): for every line
  its box, its baseline and the height of its letters, for every word its
  box and its text. A word is kept as its text, its box, the height of its
  line's letters, and where the baseline is at its left edge.
- A page that cannot be read fails the whole save, with a message. A page
  without text is not a failure.

When all pages are read, the document is written as before. The words go
*underneath* the picture as ordinary text: programs find and select text
wherever it is on a page, while what is shown and printed is the picture on
top. Each word is drawn in the size of its line and stretched to the width
of its box, so that a selection covers the word in the picture. Ligatures
are switched off, because "ﬁ" as one letter is not found by a search for
"first". The fonts used are embedded by `QPdfWriter`.

The words are held only for the duration of the save.

### Cancelling

`cancelSave()` stops a save that is under way, in either step: the
`tesseract` processes are ended, the PDF writer is dropped and the
`QSaveFile` is told not to commit, so nothing appears under the file's name.
It reports nothing; the document is simply no longer `busy`. `saving` says
whether there is something to cancel, which is the case while a PDF document
is read or written. A picture is written in one go, and opening a document
cannot be cancelled.

## Metadata

A `Document` has one `Metadata`. It lists what the opened file says about
itself, as entries with a group, a label, a value, whether the value can be
changed as text, and whether the entry is *kept*. The interface reads them
as the `metadata` property and hands the user's choices back with
`setMetadata()`.

The rule: **an entry is written only if it is kept, and none is kept until
the user says so.** A file saved without any choice carries nothing.

The pixels must not bring metadata along on their own. Qt copies the text a
picture file carries, the comment of a PNG file for one, into every file it
writes from that picture. `Metadata::withoutText()` moves the pixels into a
picture without any; that is done when a picture is opened, after its text
has been listed, and again before one is written.

### Pictures

[exiv2](https://exiv2.org/) reads the Exif, IPTC and XMP entries of a
picture when it is opened. They are held for as long as the document is, so
saving does not depend on the opened file still being there.

Not everything that is read is listed, and what is not listed cannot be
kept:

- Of Exif only the entries about the picture, the camera and the place.
  The notes of camera makers and the second picture a file may describe,
  its preview, are left out.
- Entries that describe how the file is built: sizes, offsets, compression,
  orientation. `QImageReader` has already turned the picture the right way
  up, and the copy is built differently.
- Any entry with "thumbnail" or "preview" in its name, and any longer than
  2,000 bytes. The second is the one that counts: whatever else an entry
  may be called, a picture does not fit into it.

That a preview of the uncensored picture never reaches the copy is the one
thing here that must not go wrong, which is why the list is drawn up from
what is known to be harmless rather than from what is known to be not.

The entries of an XMP structure, and an IPTC field that is there several
times as keywords are, are each shown as one entry.

When a picture is saved, `QImageWriter` writes it into memory, with the
kept entries under *Text* set on the picture. `writeToPicture()` then
collects the kept entries, an unchanged one exactly as it was read, which
keeps numbers exact, and a changed one made from its text, and has exiv2
put them into the finished file, still in memory. If that fails, the save
fails with a message: a file is not saved without what was to be kept.

exiv2 is linked as a library, unlike the tools used for PDF documents: its
entries have types and structure that would not survive being passed
between processes as text, and they are held from opening to saving.

### PDF documents

`readPdf()` runs `pdfinfo -custom -rawdates` (from Poppler, like
`pdftoppm`), which prints the information dictionary of the document, one
entry per line. Dates are shown in a readable form; the form they were
stored in is remembered, so that a date that is not changed goes back
exactly as it was.

`QPdfWriter` cannot be told what a document says about itself. It always
writes the version of Qt and the time, in two places: the information
dictionary and an XMP packet. So it writes into a temporary file, and
`Metadata::rewritePdf()` copies that into the `QSaveFile` object by object:

- the information dictionary is replaced by the kept entries, or left out
  when there are none,
- the XMP packet is left out, and so is the reference to it in the
  document's catalogue,
- the table at the end, which says where each object starts, is written
  anew.

This relies on the plain layout `QPdfWriter` produces. Where
`rewritePdf()` finds something it does not expect, it fails and with it
the save, rather than guess.

### Between kinds of files

Entries are written into the kind of file they came from: those of a
picture into a picture, those of a PDF document into a PDF document. A page
of a PDF document saved as a picture, and a picture saved as a PDF
document, carry none.

## What the interface is told

`Document` reports through properties and these signals.

| Signal | Meaning |
| --- | --- |
| `contentChanged` | Another file was opened: pages, name and kind changed |
| `historyChanged` | `modified`, `canUndo` or `canRedo` changed |
| `busyChanged` | Reading or writing started, progressed or ended |
| `metadataChanged` | Another file was opened, or other entries are kept |
| `pageEdited(page)` | The pixels of a page changed; views show that page |
| `failed(message)` | Something went wrong; the message is ready to be shown |
| `saved(fileName)` | The file was written |

Messages passed to `failed` are complete sentences for the user that say what
happened and what to do about it. Nothing fails silently, and no technical
output is passed on.

While `busy`, calls that would change the document are ignored.

## Painting

`PageView` stays the size of the visible area. It is given the zoom and the
position of the page's top-left corner, and paints only the part of the page
that is visible. Scrolling and zooming change those two values; the item's
texture never grows with the picture, so a large scan at high zoom costs the
same as a small one.

Above 300 % the picture is drawn without smoothing, so that it is plain which
pixels a bar covers.

## Where things are kept

| What | Where |
| --- | --- |
| Window size | `~/.config/n4n0gh.github.io/obfuskate.conf` (Flatpak: under `~/.var/app/io.github.n4n0gh.obfuskate/config/`) |
| Pages of an open PDF document | A temporary folder, removed on closing |

Nothing else is stored, and nothing is sent anywhere. The Flatpak has no
network access.
