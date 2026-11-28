# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.1.0] - 2026-11-28
### Added
- Initial qmake project, laid out like porymap.
- File → New Tileset creates a tileset folder with `bottom.png`, `middle.png` and `top.png`, each 128 px wide,
  a chosen multiple of 64 px tall, and filled with the transparency color `rgb(248,0,248)`.
- File → Open Tileset shows a tileset folder with its three layers stacked, at 4× zoom. Colors are rounded down
  to 15-bit values, alpha 0 becomes transparent, and heights are padded to a multiple of 64. A dialog reports
  each adjustment.
- The status bar shows the hovered pixel's position, metatile number, and color on each layer.
- Main window layout: a 100 px context panel on the right that can be dragged between 80 px and half the window,
  with a Prefab Editor button (not active yet) and Metatiles/Prefabs tabs.
- Bottom/Middle/Top layer visibility toggles, a 16×16 or 8×8 grid, and zoom from 100% to 1600%. Zoom is set from
  the Zoom box, View menu, Ctrl+= / Ctrl+− / Ctrl+0, or Ctrl+wheel, which zooms around the cursor.
- View → Transparent Display: magenta or checkerboard.
- `poryset [tileset-folder]` opens a tileset at startup.
- Machine-wide prefab library at `<app data>/poryset/library.json` (versioned JSON). Every change is saved
  straight away, with a `.bak` of the previous version. A corrupt file is moved aside, and a file from a newer
  version opens read-only. `--library <file>` uses a different file.
- Prefab Editor window (the Prefab Editor… button, or Tools → Prefab Editor, Ctrl+E). New prefab with its size chosen
  first (1×1 = a metatile), Duplicate, Rename and Delete. Its own grid and zoom (800%).
- 15-bit color picker in the Prefab Editor: a swatch, a Transparent button, R/G/B sliders and boxes (8-bit or
  5-bit), a hex field, a system color dialog, and a Recent row. Every input is rounded down to a multiple of 8, and
  248,0,248 counts as transparent.
- Painting in the Prefab Editor:
  - a pencil with gap-free drags and a hover outline
  - Undo/Redo (Cmd+Z / Cmd+Shift+Z), Save (Cmd+S), Revert, and Save/Discard/Cancel prompts
  - Save turns each cell into a library metatile and reuses ones with identical pixels. A 1×1 saves as a standalone
    metatile. Changing a metatile shared with other prefabs (or a standalone one) asks Update Everywhere or Only
    This Prefab.
  - the editor's list now shows metatiles (with thumbnails), which can be opened, edited and deleted. A metatile
    that a prefab uses can't be deleted.
- Prefabs and library metatiles are a single layer (256 pixels per metatile). The Prefab Editor has no
  Bottom/Middle/Top controls; the layer is chosen when placing into a tileset. `library.json` stores one `pixels`
  string per metatile. Entries in the earlier three-layer form are skipped with a warning.
- Library picker in the main window's context panel and the Prefab Editor:
  - a Metatiles tab (tight grid, newest first) and a Prefabs tab (a collage at one scale; prefabs too wide for the
    panel are shrunk and marked)
  - one selection across both tabs, with a highlight border; Esc clears it
  - shared −/+ thumbnail size (1×–4×), and tooltips. It updates as soon as the library changes and follows
    View → Transparent Display.
  - in the editor, a click selects; double-click or Edit opens. Prefab Editor… in the main window opens the
    selected item.
- Placing on the tileset:
  - a Place on: B/M/T active-layer selector (keys 1/2/3, also in a new Tileset menu)
  - a hover preview snapped to the 16×16 grid, tagged and outlined in the layer's color, red where it doesn't fit
  - left-click places on the active layer only; right-click removes that placement; Shift+right-click clears one
    cell layer; Esc deselects
  - Edit → Undo/Redo, `*` in the title for unsaved placements, and a per-layer readout of what's placed in the
    status bar
  - library edits show up on placed copies straight away
- Saving tilesets: Save (Cmd+S) writes `bottom.png`, `middle.png`, `top.png` and `poryset/tileset.json`, which
  records each layer of each cell (links, raw pixels, instance numbers, saved hashes). Reopening restores every
  link.
- Save As, Close Tileset (Cmd+W), and Open Recent (with "(missing)" entries and Clear Recent).
- Save/Discard/Cancel before New, Open, Open Recent, Close and Quit.
- Tileset → Resize Tileset… (64–4096 px in steps of 64). It warns before removing rows with content, and can be
  undone.
- Safety rules:
  - links keep their last-known pixels if the library item is deleted
  - PNG pixels the mapping doesn't know about are kept as raw
  - an unusable mapping opens read-only
  - an import that adjusted colors opens as modified
- `poryset.cfg` settings (porymap style): window layout, splitter, zoom, grid, recent tilesets and the last New
  location. `--config <file>` uses a different file.
- Change detection, checked for each layer of each placed cell:
  - out of date (a library item was edited since the last save): orange border and `*`; Save writes the new pixels
  - edited outside poryset (the PNG changed): on open, choose Keep External Edits (undoable) or Use Library Version
  - deleted from the library: red dashed border; the last saved pixels are kept
  - a yellow banner summarizes these, View → Show Link Status toggles the borders, and the status bar shows the
    state per layer. New, unsaved placements are never flagged.
- Preferences (Edit → Preferences…, Cmd+,): tilesets folder, new-tileset height, default zooms, grid size and color,
  transparent display, thumbnail size and link-status borders. Changes apply straight away, and bad values fall
  back to defaults.
- Help menu: Using with porytiles… (the `--extrinsic-transparency 248,0,248` flag, the YAML key, and the folder
  layout, with Copy Flag), Show Library Folder, and About poryset.
- App icon showing three stacked layers (from `resources/images/poryset.png`; the macOS `resources/poryset.icns`
  and the Windows `resources/poryset.ico` are built from it), and the bundle identifier `io.github.poryset.poryset`.
- Downloads that run without installing, like porymap: a zipped `poryset.app` for macOS (Apple Silicon and Intel)
  and a zipped `poryset` folder with `poryset.exe` for Windows, plus a Linux `.tar.gz`. A tag builds all of them and
  attaches them to a draft GitHub Release, which is only made public when someone publishes it.
- GitHub Actions build on Linux (Qt 5.14.2, 6.8), macOS (Qt 6.10) and Windows (Qt 6.8, MSVC).
