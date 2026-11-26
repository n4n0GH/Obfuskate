<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Interface

The interface is one file, `src/qml/Main.qml`: a `Kirigami.ApplicationWindow`
with a single `Kirigami.Page`. It follows the
[Kirigami Design Guide](https://n4n0gh.github.io/Doku/); the last section
lists the rules that shaped it.

## Layout

| Where | What | How |
| --- | --- | --- |
| Header, leading end | Open…, Save As…, Copy, Undo, Redo | A `Kirigami.ActionToolBar` as the page's `titleDelegate`, in place of a title |
| Header, trailing end | Black Bar, Blur; Paste, Metadata… and About in the ⋮ menu | The page's `actions` |
| Below the header | Error messages | A `Kirigami.InlineMessage` as the page's `header` |
| Middle | The picture | `viewport`: a `PageView`, a `MouseArea` and two scroll bars |
| Middle, nothing open | "Open an image or PDF document to censor" | `Kirigami.PlaceholderMessage` with Open… as its button |
| Middle, working | Progress of reading or saving; Cancel while saving a PDF document | `Kirigami.LoadingPlaceholder` with a button |
| Footer | Page buttons (PDF only), zoom controls | A `QQC2.ToolBar` with icon-only buttons |

The name of the file is in the window's title bar, not in the toolbar.

Both toolbars move what does not fit into an overflow menu, so the window can
be made narrow without anything being cut off.

## Actions

Every command is a `Kirigami.Action` with a text, an icon from the theme and
a shortcut. Those used in more than one place, or in the leading toolbar, are
declared once at the top level of the window and referred to by `id`:
`openAction` is in the toolbar and is the button of the empty state.

A QML list can hold either references or declarations, not both. That is why
the leading toolbar's actions are all declared outside it and listed by `id`.
`Kirigami.Action.fromQAction` is for C++ `QAction` objects only; pointing it
at a QML action produces warnings.

The two tools are checkable actions in a `QQC2.ActionGroup`, which keeps
exactly one of them checked. `root.tool` is derived from which one is.

`cancelSaveAction` is enabled only while a PDF document is being saved. Its
button sits under the progress bar and is hidden otherwise; its shortcut is
Esc, which it shares with abandoning a drag. The two never apply at once,
because nothing can be drawn while the document is busy.

## State

The window holds little state of its own:

| Property | Meaning |
| --- | --- |
| `page` | The page being shown |
| `fitToWindow`, `manualZoom` | Whether the zoom follows the window, and the zoom otherwise |
| `pendingAction` | What to do once unsaved changes are dealt with |

Everything about the file is in the `Document` (`doc`), and the interface
binds to its properties.

### Unsaved changes

`guard(action)` runs `action` at once when nothing is unsaved. Otherwise it
keeps it in `pendingAction` and opens the **Save Changes** dialog:

- **Cancel** forgets the action.
- **Discard** runs it.
- **Save As…** opens the file dialog; the action runs when the document
  reports `saved`. Cancelling the file dialog, or a failure to save, forgets
  it.

Opening, pasting, dropping a file and closing the window all go through
`guard`.

### Saving a PDF document

The file dialog hands the chosen name to `saveTo()`. For a picture it calls
`Document.save()` directly. For a PDF document, where text can be read
(`Document.textRecognitionAvailable()`), it first opens the **Save PDF
Document** dialog:

- **Save as Pictures** saves without text.
- **Save with Text** saves with the text read back from the pages.
- **Cancel** saves nothing and, like cancelling the file dialog, forgets a
  pending action.

The answer is not remembered: the difference matters for what is shared, so
it is asked for each file. **Cancel** under the progress bar also forgets a
pending action, so a window that was closing stays open with its changes.

### Metadata

**Metadata…** opens `metadataDialog`, a `Kirigami.Dialog` around a list.
The dialog does not work on the document. When it opens, the entries of
`Document.metadata` are copied into a `ListModel`, the draft, and every
switch and text field changes the draft. **OK** hands the draft to
`Document.setMetadata()`; **Cancel**, Esc and the close button drop it.

Each row is a check box carrying the label, and either a text field or, for
a value that is not text, a label. Typing into a field switches its entry
on and emptying it switches it off, so an entry the file does not have is
kept simply by filling it in; its check box is disabled until then. The
rows are grouped by the `group` of the entries, with the list's sections.
**Keep All** and **Remove All** sit above the list, with the sentence that
says what the switches mean and which files the entries are written into.

## The viewport

`viewport` computes the geometry and hands `PageView` two values: the zoom and
the position of the page's top-left corner (`originX`, `originY`).

- `fitZoom` is the zoom at which the page fits with a margin, never above 1.
- `zoom` is `fitZoom` or `manualZoom`.
- A page smaller than the viewport is centred; a larger one is scrolled with
  `scrollX` and `scrollY`, which `scrollTo()` keeps within bounds.
- `toImage(x, y)` turns a position in the viewport into pixels of the page.
  The rectangle passed to `Document.addOperation()` is in those pixels, so
  what is covered does not depend on the zoom.
- `zoomAround()` zooms and then scrolls so that the point under the pointer
  stays where it is.

Scrolling is done by hand rather than with a `Flickable`: dragging has to
draw, not scroll, and the page is not an item with the page's size (see
[Painting](architecture.md#painting)). The two `QQC2.ScrollBar`s are bound to
the scroll position in both directions.

While dragging, a rectangle in the theme's highlight colour shows the area.
The operation is applied when the button is released.

## Rules the interface follows

From the design guide, the ones that decided something here:

- **Colours come from the theme.** There is no colour value in the QML. The
  one fixed colour in the application is the black of the bar, which is
  content. The area around the picture uses the *View* colour set.
- **Sizes and spacing come from `Kirigami.Units`**, durations as well.
- **Icons are requested by name** from the icon theme. Icon-only buttons
  still have a text, shown as their tooltip and read by screen readers.
- **Every action has text and an icon**, because any of them can end up in
  the overflow menu. Labels are verbs in title case; those that need more
  input before anything happens end in "…".
- **Feedback uses the lightest channel that works**: nothing when the result
  is visible, a passive notification for "Copied to clipboard" and "Saved
  as …", an inline message for errors, a dialog only for unsaved changes,
  for the kind of PDF document to save and for the metadata.
- **Error messages** say what happened and what to do, in plain words.
- **A dialog that asks a question** has a verb in its title, names the file,
  offers Cancel, and labels its buttons with what they do. The Metadata
  dialog is a form instead: it is named like the menu entry that opens it
  and closes with OK or Cancel.
- **An empty window explains itself** and offers the next step.
- **Anything longer than a second shows progress**, with numbers when they
  are known ("Page 3 of 12").
- **The window size is remembered**; nothing else needs to be.
- **Every command is reachable by keyboard** and has a visible control.
  Drawing the area itself needs a pointer.
