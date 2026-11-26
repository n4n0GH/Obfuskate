# Obfuskate

Censor private information in images and PDF documents on KDE Plasma.
A Kirigami counterpart to GNOME's [Obfuscate](https://apps.gnome.org/Obfuscate/).

![Obfuskate with a blurred line and two black bars](docs/images/screenshot.png)

- **Black Bar** (Ctrl+1) and **Blur** (Ctrl+2): drag over the area to hide
- Undo and redo, zoom (Ctrl+wheel), copy the result, paste a screenshot, drop a file
- Opens images and PDF documents; PDF pages are saved as flat pictures, so no
  text survives under a bar
- Saving a PDF asks: **Save as Pictures**, or **Save with Text**, which reads
  the text back from the censored pictures so that the saved PDF can be
  searched and its text selected, except where something was hidden
- **Metadata…** lists what the file says about itself, such as its author,
  the camera and the place a photo was taken. None of it goes into the copy
  except the entries that are switched on there, and those can be edited first
- Always saves a copy (`name-censored.ext`); the original is never changed
- Right-click a file in Dolphin → **Censor Private Information…**

## Documentation

[docs/](docs/README.md) has the details: [using Obfuskate](docs/usage.md)
(including what a censored file does and does not protect), the
[architecture](docs/architecture.md), the [interface](docs/interface.md),
[development](docs/development.md) and [releasing](docs/releasing.md).

## Installing

```sh
flatpak install --user https://n4n0gh.github.io/Obfuskate/obfuskate.flatpakref
```

or open <https://n4n0gh.github.io/Obfuskate/> and choose *Install Obfuskate*.
Installed this way, Obfuskate is updated together with your other applications.
Each [release](https://github.com/n4n0GH/Obfuskate/releases) also carries
`obfuskate.flatpak` as a single file to download; it updates from the same place.

Flatpak does not export entries for Dolphin's context menu. The Flatpak shows
up under *Open With*; for the direct *Censor Private Information…* entry, add
it once:

```sh
mkdir -p ~/.local/share/kio/servicemenus
cat > ~/.local/share/kio/servicemenus/obfuskate.desktop <<'MENU'
[Desktop Entry]
Type=Service
MimeType=image/*;application/pdf;
Actions=censor;
X-KDE-Priority=TopLevel

[Desktop Action censor]
Name=Censor Private Information…
Icon=io.github.n4n0gh.obfuskate
Exec=flatpak run --file-forwarding io.github.n4n0gh.obfuskate @@ %f @@
MENU
chmod +x ~/.local/share/kio/servicemenus/obfuskate.desktop
```

A build from source installs that entry itself.

## Build and install

Needs Qt 6, KDE Frameworks 6 (Kirigami, KI18n, KCoreAddons, extra-cmake-modules)
and exiv2 0.28 or later (libexiv2-devel), and `pdftoppm` and `pdfinfo` from
poppler-tools at run time for PDF documents. Saving
PDF documents with text also needs `tesseract` (tesseract-ocr) with the data
for at least one language; without it, PDF documents are saved as pictures
and everything else still works.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build
cmake --install build
```

Uninstall with `xargs rm < build/install_manifest.txt`.

A Flatpak can be built with
`flatpak-builder --user --install --force-clean build-flatpak flatpak/io.github.n4n0gh.obfuskate.yml`.

## Releasing

Publishing a GitHub release for a tag starting with `v` builds the Flatpak
and publishes it; see [docs/releasing.md](docs/releasing.md).
