# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.2.1] - 2026-11-29
### Added
- Import from… in the Tilemap Editor: Import from Tileset… (the open tileset's Bottom, Middle and Top layers, side by side
  and labelled; with no tileset open it asks for a tileset folder) or Import from Image… (any image; colors rounded
  down to 15-bit, fully transparent pixels transparent). Click a metatile, or drag with either mouse button, to select
  a rectangle of metatiles within one layer or image, then click in the tilemap to stamp it there, with a preview
  like the main window's. The tilemap goes on past its last row, so you can stamp anywhere below it. File → Save
  (Cmd+S) writes the tilemap; closing with unsaved stamps asks first. If the Tilemap Editor has unsaved changes,
  Import asks to save them first.
- New Row in the Tilemap Editor adds a row of 8 empty metatiles at the bottom.

### Changed
- The tilemap is now a single PNG (`tilemap.png` in the app data folder), 8 metatiles wide, instead of a list of
  metatiles in `library.json`. A metatile is a 16×16 cell of it; empty cells are fully transparent. It's saved only
  as tall as its last non-empty row, and the main window and the Tilemap Editor show it at that height. An existing
  `library.json` isn't used. `--library` now takes the tilemap image.
- The Tilemap Editor's Delete… is now Clear Cell: it makes the open metatile transparent, as an unsaved change you
  can undo. Its buttons (New Row, Clear Cell, Import from…) are stacked full width under the tilemap, which is always
  shown at 2× (no thumbnail size buttons there; the main window keeps them).

### Fixed
- A crash when quitting after editing in the Tilemap Editor.

## [0.2.0] - 2026-11-29
### Added
- Region selection in the tilemap: drag with the left or right mouse button to select a rectangle of metatiles. The
  whole rectangle is highlighted, the canvas preview shows the whole block, and a click stamps it onto the active
  layer as one undo step (right-click removes it again). A click selects a single metatile, as before.

### Changed
- The Prefab Editor is now the Tilemap Editor (Tools → Tilemap Editor…, Ctrl+E, or the Tilemap Editor… button in the
  side panel). It edits one library metatile at a time:
  - it opens with the first metatile loaded, and clicking another in its tilemap loads it straight away;
  - edits stay in the editor as you move between metatiles (its tilemap shows them as you paint, and each metatile
    has its own undo history). Cmd+S saves every change to the library at once, and closing the editor (or quitting)
    asks whether to save them. A new metatile you never paint in isn't saved;
  - its tilemap selects one metatile at a time and has its own selection, separate from the main window's;
  - the metatile is scaled to fill the middle area without being stretched or cut off, centered on a black
    background, with a grid line around every pixel, and follows the window's size;
  - right-click a pixel to pick up its color (transparent included) for painting;
  - Cmd+C copies the open metatile as a 16×16 image (transparent as `rgb(248,0,248)`). Cmd+V pastes an image from
    the clipboard over it: its top-left 16×16 pixels, transparent where the image is smaller, with colors rounded
    down to 15-bit and fully transparent pixels kept transparent, as one undo step. Anything else on the clipboard
    is ignored;
  - New adds a blank metatile to the editor's tilemap straight away.
- The side panel and the Tilemap Editor show the tilemap: one grid of every library metatile, with no Metatiles /
  Prefabs tabs. It always has 8 columns (the tileset's width) and lists metatiles oldest first, so each keeps its
  place as new ones are added. The side panel opens wide enough to show all 8 columns.
- The Tilemap Editor's grid follows the grid size in Preferences, like the main window.
- Placing a metatile copies its pixels into the layer. Editing or deleting it in the library afterwards no longer
  changes tilesets it was placed in.
- Right-click removes a whole placement only for placements made since the tileset was opened. Otherwise it clears
  the one cell, like Shift+right-click.
- A tileset is now just `bottom.png`, `middle.png` and `top.png`: Save writes nothing else, and New Tileset no longer
  saves straight away. A `poryset/tileset.json` from an older version is ignored and can be deleted.

### Removed
- Prefabs: the Prefabs tab, making prefabs of a chosen size, Duplicate and Rename, and the "Shared Metatiles Changed"
  prompt.
- The editor's Edit, Revert and Save buttons, zoom box and Ctrl+wheel zoom, and the editor zoom preference (the
  metatile now always fills the space).
- The 16×16 / 8×8 grid buttons above the main canvas and the editor canvas, and the View → Grid menu. Set the grid
  size in Preferences instead.
- Links between placed metatiles and the library, and everything built on them: the per-tileset
  `poryset/tileset.json` file, the out-of-date / edited-outside / deleted-item banner and cell borders,
  View → Show Link Status, the "Show link status borders" preference, the "Edited Outside poryset" prompt, opening a
  tileset read-only when its mapping file can't be used, and the per-layer placement readout in the status bar.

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
  and a zipped, single, self-contained `poryset.exe` for Windows, plus a Linux `.tar.gz`. A tag builds all of them and
  attaches them to a draft GitHub Release, which is only made public when someone publishes it.
- GitHub Actions build on Linux (Qt 5.14.2, 6.8), macOS (Qt 6.10) and Windows (static Qt 6 from MSYS2, MinGW).
