<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Using Obfuskate

![Obfuskate with a blurred line and two black bars](images/screenshot.png)

## Opening a file

- In Dolphin, right-click an image or a PDF document and choose
  **Censor Private Information…**. (A Flatpak installation needs this entry
  added once; see the [README](../README.md).)
- In Obfuskate, choose **Open…**, drop a file onto the window, or **Paste**
  (in the ⋮ menu) to open a picture or a copied file from the clipboard.
- From a terminal: `obfuskate FILE`.

Images in every format Qt and KDE's image plugins read can be opened: PNG,
JPEG, WebP, BMP, GIF, TIFF, and, where the plugins are installed, AVIF, HEIF,
JPEG XL and SVG. Photos are shown the way up the camera recorded.

Only files on this system can be opened. Password-protected PDF documents
cannot be opened.

## Hiding things

Choose a tool, then drag over the area to hide.

| Tool | What it does | Use it for |
| --- | --- | --- |
| **Black Bar** | Covers the area with solid black. | Anything that matters. Nothing of what was underneath remains. |
| **Blur** | Smears the area until text cannot be read. | Faces and backgrounds, or where a black bar would be distracting. |

Blurring keeps the rough layout: how long a word is, where the spaces are.
Short or predictable values, such as a four-digit code or one name out of a
known list, can sometimes be guessed from that. Use the black bar for those.

Dragging again over a blurred area blurs it further. **Undo** and **Redo**
step through everything done to the file, across pages; the view moves to the
page that changed. Pressing Esc while dragging abandons the drag.

In a PDF document, the footer shows the page and has buttons to move between
pages. The footer also holds the zoom controls.

## Saving

**Save As…** always writes a new file, suggested as `name-censored` next to
the original. The file that was opened is never changed.

The ending of the file name decides what is written:

| Ending | Result |
| --- | --- |
| `.pdf` | A PDF document with all pages |
| `.png`, `.jpg`, `.webp`, `.bmp`, `.tif` | A picture of the page being shown |
| none | `.pdf` for a PDF document, `.png` for an image |

**Copy** puts the censored picture of the current page on the clipboard, for
pasting into a chat or an email.

### PDF documents: pictures, or pictures with text

Saving under a name ending in `.pdf` asks how:

- **Save as Pictures** writes the pages as pictures and nothing else.
  Nothing in the document can be searched for or selected.
- **Save with Text** also reads the text that is still visible on each
  censored page and adds it to the document, invisibly, where it stands in
  the picture. The document looks the same; its text can be found, selected
  and copied again.

The question is asked every time; neither answer is remembered.

Where a bar or a blurred area is, there is only the picture. A word that is
partly covered is left out entirely, or kept as the part that can still be
seen.

Reading takes a moment per page; several pages are read at once. **Cancel**
(or Esc) under the progress bar stops it: nothing is saved, and a file that
was going to be replaced stays as it was. The text is
as good as the reading: small or unusual print can come out with mistakes,
and tables or columns in a different order. The picture is not affected by
that. Text is read in the languages of the desktop and in English, as far as
Tesseract has the data for them (the Flatpak carries English, German,
French, Spanish, Italian and Portuguese).

Reading text needs the `tesseract` tool. Where it is not installed, the
question is not asked and PDF documents are saved as pictures.

Closing the window or opening another file with unsaved changes asks first.

## Metadata

Files say things about themselves besides what they show: a photo which
camera took it, when and where; a PDF document its title, its author and the
program it was written in.

**None of this is written into the censored copy** unless it is asked for.
**Metadata…** in the ⋮ menu lists what the opened file has, and each entry
has a switch:

- An entry that is switched on is written into the copy. **Keep All** and
  **Remove All** switch every entry at once.
- The text of an entry can be changed before it is written. Typing into an
  entry switches it on; emptying it switches it off.
- Entries that are not text, such as an exposure time or a position, are
  kept as they are or not at all.
- Title, author, subject and keywords of a PDF document, and description,
  author and copyright of a picture, are always listed, so that they can be
  filled in where the file has none. Several keywords are separated by
  commas.
- The dates of a PDF document are written like `2024-05-01T10:00:00+02:00`.

**OK** takes the choices over, and the next **Save As…** writes them.
**Cancel** leaves them as they were. A changed choice counts as an unsaved
change; **Undo** does not take it back.

What can be written depends on the file that is saved:

| Opened | Saved as | Entries that are written |
| --- | --- | --- |
| Picture | `.png`, `.jpg`, `.webp`, `.tif` | Those switched on. The entries under *Text*, which are a matter of the picture file itself, such as the comment of a PNG file, only in `.png` and `.jpg`; press information (IPTC) not in `.webp` |
| Picture | `.bmp`, `.pdf` | None |
| PDF document | `.pdf` | Those switched on |
| PDF document | A picture of a page | None |

**Copy** never puts metadata on the clipboard.

Some things are not listed and so never written, whatever is switched on:

- Small copies of the picture that cameras and editing programs embed as
  previews. They would show what was covered.
- The notes camera makers add in formats of their own, which can hold more
  such copies and serial numbers.
- Entries that describe how the opened file is built, such as its size in
  pixels, its compression and which way up it is. They would not be true of
  the copy.
- Entries longer than 2,000 characters.

A PDF document saved with nothing switched on says nothing about itself at
all: not what it was made from, not that Obfuskate wrote it, and not when.

## What a censored file protects

Obfuskate changes pixels, and writes nothing else of the original unless it
is asked to.

- **Images**: the covered pixels are replaced. Metadata of the original, such
  as the place a photo was taken, is not copied into the new file, except
  for the entries switched on under [Metadata](#metadata).
- **PDF documents**: every page is turned into a picture, the bars are drawn
  into the picture, and a new document is made of the pictures alone. The
  text, fonts, comments, form fields and hidden layers of the original are
  not carried over, and of its metadata only the entries switched on under
  [Metadata](#metadata). Nothing can be selected, copied or searched for in
  the result, under a bar or anywhere else.
- **PDF documents saved with text**: the same, and then the text is read from
  those finished pictures, the way a person would read a printout. The text
  of the original is not used for it. The censored areas are blanked before
  reading, and any word found touching one is discarded, so the document has
  no text where something was hidden.

The price is that the saved PDF document is usually larger than the original
and that, unless it is saved with text, its text cannot be searched for or
selected at all.

What remains to watch for:

- **The original still exists**, next to the copy. Send the right one.
- **Only what is covered is hidden.** A line half covered can still be read,
  and so can the same detail where it appears again on another page.
- **The file name** of the copy contains the name of the original.
- **Metadata that is kept is in the copy**, whatever the picture hides. A
  name under a black bar is still in the file if the author entry with the
  same name is switched on.
- **Blur is weaker than a bar**, as described above.

## Keyboard and mouse

The shortcuts for standard actions follow the system's settings; these are
the defaults.

| Action | Shortcut |
| --- | --- |
| Open… | Ctrl+O |
| Save As… | Ctrl+S |
| Copy | Ctrl+C |
| Paste | Ctrl+V |
| Undo | Ctrl+Z |
| Redo | Ctrl+Shift+Z |
| Black Bar | Ctrl+1 |
| Blur | Ctrl+2 |
| Zoom In, Zoom Out | Ctrl++, Ctrl+− |
| Fit to Window | Ctrl+9 |
| Actual Size | Ctrl+0 |
| Previous Page, Next Page | Page Up, Page Down |
| Abandon the drag, cancel saving | Esc |

| Mouse | Effect |
| --- | --- |
| Drag | Apply the chosen tool to the area |
| Wheel | Scroll |
| Shift+wheel | Scroll sideways |
| Ctrl+wheel | Zoom around the pointer |

Zoom ranges from 5 % to 1600 %. **Fit to Window** shrinks large pictures to
fit and shows small ones at their actual size.
