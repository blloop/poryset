# poryset

A cross-platform tileset asset manager for [porymap](https://github.com/huderlem/porymap) projects. poryset builds
GBA tilesets from reusable metatiles, and writes the `bottom.png`, `middle.png` and `top.png` layer
images that [porytiles](https://github.com/grunt-lucas/porytiles) compiles.

poryset writes transparency as `rgb(248,0,248)`, so run porytiles with `--extrinsic-transparency 248,0,248`.

Your metatiles live in the **tilemap**: one PNG, 8 metatiles (128 px) wide, in the app data folder. A metatile is a
16×16 cell of it, and empty cells are fully transparent. The Tilemap Editor paints metatiles and imports them from a
tileset or any image.

A tileset is just its three PNGs; poryset writes nothing else into the tileset folder. Placing a metatile copies its
pixels into the layer, so changing the tilemap later doesn't change tilesets it was placed in.

The design and build plan are in [part_00_overview.md](part_00_overview.md) and the `part_NN_*.md` files.

## Building

poryset requires Qt 5.14.2 or newer (Qt 6 is supported) and a C++17 compiler. It builds with qmake, the same way
porymap does.

### macOS

1. Install the Xcode Command Line Tools: `xcode-select --install`
2. Install Qt, either with [Homebrew](https://brew.sh) (`brew install qt`) or with the
   [Qt Online Installer](https://www.qt.io/download-qt-installer-oss).
3. Build from the repository root:

   ```bash
   mkdir -p build && cd build
   qmake ../poryset.pro
   make -j$(sysctl -n hw.ncpu)
   ```

4. Run it: `open poryset.app`

With the Qt Online Installer, `qmake` is at `~/Qt/<version>/macos/bin/qmake`. Use that full path or add its folder to
your `PATH`.

#### Troubleshooting: "Cannot run compiler" or `tapi error: unknown architecture arm64e.x1`

This happens when the Command Line Tools include a macOS SDK newer than their own linker can read. qmake always
picks the newest SDK. To use an older SDK instead, list the installed SDKs and seed qmake's cache with one before
configuring. Use a fresh build folder:

```bash
ls /Library/Developer/CommandLineTools/SDKs/
rm -rf build && mkdir build && cd build
printf 'QMAKE_MAC_SDK.macosx.Path = /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk\nQMAKE_MAC_SDK.macosx.SDKVersion = 26.5\n' > .qmake.stash
qmake ../poryset.pro
QT_MAC_SDK_NO_VERSION_CHECK=1 make -j$(sysctl -n hw.ncpu)
```

Updating the Command Line Tools (Software Update, or `xcode-select --install`) fixes the mismatch for good.

### Linux

Install Qt 6 and the OpenGL headers. On Debian or Ubuntu:

```bash
sudo apt-get install qt6-base-dev qt6-base-dev-tools libgl1-mesa-dev build-essential
```

Then build:

```bash
mkdir -p build && cd build
qmake6 ../poryset.pro
make -j$(nproc)
./poryset
```

### Windows

Install Qt with the Qt Online Installer, including a MinGW or MSVC kit. Open `poryset.pro` in Qt Creator and click
Build. Or, from the Qt command prompt for your kit:

```bat
mkdir build && cd build
qmake ..\poryset.pro
mingw32-make
```

### Qt Creator

Open `poryset.pro` in Qt Creator, choose a kit, and press Run.

## Running with separate data (for testing)

poryset keeps its tilemap (`tilemap.png`) and settings in the app data folder (`~/Library/Application Support/poryset/`
on macOS). To try things without touching them, point it at other files:

```bash
open build/poryset.app --args --library "$PWD/testdata/scratch-tilemap.png" --config "$PWD/testdata/scratch.cfg"
```

Both paths must be absolute when you use `open` (it starts the app from `/`). `poryset <tileset-folder>` also opens a
tileset at startup.

## Preferences

Edit → Preferences… (poryset → Settings… on macOS, Cmd+,) sets the tilesets folder, the default new-tileset height,
the default zoom, the grid size and color, how transparent pixels are shown, and the thumbnail size. They're saved
in `poryset.cfg`; a value poryset can't use falls back to its default.

## Packaging

Every push to `main` builds and packages the downloads (pull requests only build). Like porymap, poryset ships as a
standalone app with no installer.

| Platform | File | What's inside |
| --- | --- | --- |
| macOS (Apple Silicon, Intel) | `poryset-<tag>-macos-arm64.zip`, `…-macos-intel.zip` | `poryset.app`, with Qt bundled. Run it from anywhere, or drag it to Applications. |
| Windows (64-bit) | `poryset-<tag>-windows.zip` | A single, self-contained `poryset.exe` (Qt is linked in statically). Extract it anywhere and run it. |
| Linux | `poryset-<tag>-linux.tar.gz` | The binary plus docs; needs Qt 6 installed |

Pushing a tag doesn't build again: it takes the packages from the `main` build of the tagged commit (waiting for that
build if it's still running) and attaches them to a **draft** GitHub Release for the tag. A draft is visible only to the
repository's maintainers; nothing is public until someone clicks **Publish release** on it.

### Cutting a release

1. Under `## [Unreleased]` in `CHANGELOG.md`, rename the section to the version and date, and set `VERSION` in
   `poryset.pro` to the same version (see [Changelog](#changelog)). Commit and push to `main`.
2. Tag that commit and push the tag: `git tag v0.2.0 && git push origin v0.2.0`. The commit must have its own `main`
   build: it has to be the latest commit of a push (GitHub builds only the newest commit of each push).
3. When the tag's **Build poryset** run finishes, open **Releases**, check the draft, and click **Publish release**.

### Packaging locally (macOS)

```bash
packaging/macos/package.sh build/poryset.app dist/poryset-macos.zip
```

### Packaging locally (Windows)

Releases link Qt statically, so `poryset.exe` is one file. To build it the same way, install
[MSYS2](https://www.msys2.org), open the **MSYS2 UCRT64** shell, and install the compiler and static Qt:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-make mingw-w64-ucrt-x86_64-qt6-static
```

Then, in the repository root:

```bash
/ucrt64/qt6-static/bin/qmake -config release poryset.pro
mingw32-make -j$(nproc)
```

The program is `release/poryset.exe`. A normal (non-static) Qt from the Qt Online Installer also builds poryset, but
that `poryset.exe` needs Qt's DLLs next to it (`windeployqt` copies them).

### Unsigned builds

The packages aren't signed with a paid certificate, so first launch shows a warning:

- **macOS:** "Apple could not verify poryset…". Click Done, then open System Settings → Privacy & Security, scroll
  down, and click **Open Anyway** next to poryset. This is needed only once.
- **Windows:** SmartScreen says "Windows protected your PC". Click **More info**, then **Run anyway**.

Removing these warnings requires an Apple Developer ID with notarization (macOS) and a code-signing certificate
(Windows).

## Changelog

`CHANGELOG.md` follows [Keep a Changelog](https://keepachangelog.com/en/1.0.0/). Add each user-visible change under
`## [Unreleased]`, in the matching section (`Added`, `Changed`, `Fixed`, `Removed`). Write it from the user's point of
view: what they can now do, or what changed for them. When cutting a release, rename `[Unreleased]` to the version and
date (for example `## [0.2.0] - 2026-12-01`), bump `VERSION` in `poryset.pro` to match, and start a new empty
`[Unreleased]` section.

## License

poryset is licensed under the GNU Lesser General Public License v3.0, the same as porymap. See
[LICENSE.md](LICENSE.md).
