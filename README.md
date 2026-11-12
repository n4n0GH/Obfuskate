# Obfuskate

Censor private information in images and PDF documents on KDE Plasma.
A Kirigami counterpart to GNOME's [Obfuscate](https://apps.gnome.org/Obfuscate/).

- **Black Bar** (Ctrl+1) and **Blur** (Ctrl+2): drag over the area to hide
- Undo and redo, zoom (Ctrl+wheel), copy the result, paste a screenshot, drop a file
- Opens images and PDF documents; PDF pages are saved as flat pictures, so no
  text survives under a bar
- Always saves a copy (`name-censored.ext`); the original is never changed
- Right-click a file in Dolphin → **Censor Private Information…**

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

Needs Qt 6, KDE Frameworks 6 (Kirigami, KI18n, KCoreAddons, extra-cmake-modules),
and `pdftoppm` from poppler-tools at run time for PDF documents.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build
cmake --install build
```

Uninstall with `xargs rm < build/install_manifest.txt`.

A Flatpak can be built with
`flatpak-builder --user --install --force-clean build-flatpak flatpak/io.github.n4n0gh.obfuskate.yml`.

## Releasing

Publishing a GitHub release for a tag starting with `v` runs
`.github/workflows/flatpak.yml`: it builds the Flatpak, attaches
`obfuskate.flatpak` to the release, and publishes the Flatpak repository to
GitHub Pages. Before that, set the version in `CMakeLists.txt` and add a
`<release>` to `data/io.github.n4n0gh.obfuskate.metainfo.xml`.

The repository needs, once: Pages enabled with *GitHub Actions* as its source;
the `github-pages` environment allowing deployments from `main` and from tags
matching `v*`; and the secret `FLATPAK_GPG_PRIVATE_KEY` (ASCII-armoured, no
passphrase) for signing. Without the secret the repository is published
unsigned.

Licensed under GPL-3.0-or-later.
