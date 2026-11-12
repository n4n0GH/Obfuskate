<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Architecture

Three parts, each in one place:

| Part | Where | What it is |
| --- | --- | --- |
| `Document` | `src/document.*` | The file being censored. Knows nothing about the screen. |
| `PageView` | `src/pageview.*` | A Qt Quick item that paints one page of a `Document`. |
| Interface | `src/qml/Main.qml` | Everything the user sees. Creates the `Document` and tells it what to do. |

`main.cpp` sets up the application data (which the About page shows), reads
the file name from the command line, and loads `Main.qml` with that file as
the `initialFile` property. `Document` and `PageView` are registered to QML by
`QML_ELEMENT` in the module `io.github.n4n0gh.obfuskate`.

Everything runs in the main thread. The two things that take long, reading a
PDF document and writing one, are arranged so that the window stays
responsive without threads (see below).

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

Both go through `QSaveFile`: the file appears under its name only once it is
complete, so a failure never leaves half a file behind or damages a file
being replaced.

Because a PDF document is written from pictures alone, nothing of the
original's text or structure can end up in it. That is the point of the
design, not a limitation to be fixed: see
[what a censored file protects](usage.md#what-a-censored-file-protects).

## What the interface is told

`Document` reports through properties and these signals.

| Signal | Meaning |
| --- | --- |
| `contentChanged` | Another file was opened: pages, name and kind changed |
| `historyChanged` | `modified`, `canUndo` or `canRedo` changed |
| `busyChanged` | Reading or writing started, progressed or ended |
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
