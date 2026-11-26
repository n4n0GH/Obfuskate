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

## What a censored file protects

Obfuskate changes pixels, and writes nothing else of the original.

- **Images**: the covered pixels are replaced. Metadata of the original, such
  as the place a photo was taken, is not copied into the new file.
- **PDF documents**: every page is turned into a picture, the bars are drawn
  into the picture, and a new document is made of the pictures alone. The
  text, fonts, comments, form fields, hidden layers and metadata of the
  original are not carried over. Nothing can be selected, copied or searched
  for in the result, under a bar or anywhere else.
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
