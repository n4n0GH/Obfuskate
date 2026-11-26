<!--
SPDX-FileCopyrightText: 2026 Obfuskate contributors
SPDX-License-Identifier: CC0-1.0
-->

# Obfuskate documentation

| Page | What it covers |
| --- | --- |
| [Using Obfuskate](usage.md) | Opening files, the two tools, saving, searchable PDF documents, metadata, keyboard shortcuts, and what a censored file does and does not protect |
| [Architecture](architecture.md) | The parts, how a document is held and changed, how PDF documents are read and written, how a saved one is made searchable, how metadata is listed and kept |
| [Interface](interface.md) | The QML file, where each control lives, and the design rules it follows |
| [Development](development.md) | Building, the Flatpak, trying changes, conventions, how to add things |
| [Releasing](releasing.md) | Making a release, what the workflow does with it, the Flatpak repository and its signing key |

The [README](../README.md) at the top of the repository says what Obfuskate
is and how to install it. The headers under `src/` carry the reference
documentation of each class as comments; these pages explain how the pieces
fit together and why.

## The code at a glance

About 2,900 lines: C++20 for the document and the drawing, QML (Kirigami) for
the interface.

```
src/
  main.cpp        Start-up: application data, command line, loads the interface
  document.*      The file being censored: pages, operations, undo, loading, saving
  metadata.*      What the file says about itself, and writing the part that is kept
  pageview.*      Paints the visible part of one page
  qml/Main.qml    The whole interface
data/             Launcher entry, Dolphin menu entry, metainfo, icon
flatpak/          Flatpak manifest and the script that publishes the repository
.github/          The release workflow
docs/             These pages
```
