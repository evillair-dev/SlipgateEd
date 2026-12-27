# Changelog

All notable changes to Slipgate (formerly SlipgateEd, and eQuakEd before that) are listed here, newest first.
Betas are numbered `0.9.bN`; then come the `1.0 RCN` release candidates; the first full release will be `1.0`.
Betas 2 and 3 were built as `3.3.b2` and `3.3.b3` before the version scheme changed.

## [1.0 RC1]

See WhatsNew.txt.

## [0.9.b6.5]

See WhatsNew.txt for everything since 0.9.b4.

## [0.9.b4]

### Added
- **Blender-style pane UI:** rounded panes on a dark background, with the thin gaps between them acting as splitters. Panels have rounded tabs, and an optional orange outline marks the last view you clicked (Preferences > UI).
- **Floating panel groups:** floating panels now sit together as tabs in one window. The matching tab comes to the front when you select something (the Layers tab stays put).
- **Start from Here:** a 3D view menu command that compiles and runs the map with the player start at the cursor, for that build only. Your map file is not changed.
- **Jump pad helper:** with a `trigger_push` selected, drag the peak of its arc (its target) in 2D or 3D to set where the player lands. Includes a speed lock.
- **Radiant-style FGD help:** the entity panel shows each entity's description and key help from the FGD.
- **New primitives:** Rock and Icosahedron.
- **Texture Vertex Lock:** textures follow vertices when you drag them.
- **Generators:** Door, Button Door, Secret Door, Lift and Moving Platform.
- **UV editor skew grips:** drag the squares on the rotation ring to shear a texture.
- Layers panel icons: an eye to show or hide, a padlock to freeze, and a ring to leave a layer out of compiles.
- New QE3+ and QE3.2+ layouts. Shipped layouts are restored if they go missing.
- Colored console output, and status bar fields separated by thin dividers.

### Changed
- **Renamed to SlipgateEd**, with a new About header and splash screen.
- Paths now use `$SGE` for the editor folder. Older projects that use `$EQD` or `$QE3` still load, and those paths are saved as `$SGE` from then on.
- Settings now live in `sge_default.cfg`. Per-map editor data goes in `sge_maps.cfg`, so your `.map` files stay clean.
- The version number now follows the `0.9.bN` beta scheme.
- Refreshed the UV editor's look: thin face outline, pill-shaped grips, and tabs that brighten on hover.

### Removed
- The Quarry prefab browser.

### Fixed
- Launching a build no longer pulls the editor back in front of the game.
- A crash in the Surface inspector after deleting faces that were selected.
- Focus problems when editing in floating tabs.
- Console formatting. Textures missing from the loaded WADs are now listed once and drawn as checkers.
- About box layout, and path handling after the rename.

## [0.9.b3] - 2026-12-11

### Added
- **New window system:** save your own layouts (Window > Save Layout As, Edit Layouts) and link or unlink the 2D views. Ships with *3D + Side Panel*, *4 Views*, and *Radiant* presets.
- **Radiant-style selection tools:** Select Connected (Ctrl+Shift+E), Snap Selection to Grid (Alt+G), Paste at Pointer (Ctrl+Shift+V), and CSG Hollow (No Overlap) (Alt+Shift+H).
- **Face selection tools:** Connected Faces with the Same Texture (Ctrl+Shift+T), Connected Surface, and Grow or Shrink Face Selection (`=` / `-`).
- **Quick Light (F6)** with Quick Light shading in the 3D view.
- **Compile Only (F10).**
- The map checker can now fix problems automatically.
- Entity category filters replace the old fixed filter list.
- A first-start settings screen.
- Alpha transparency for fence textures, with a transparency opacity setting.
- Gray Box options: show the real texture on the selection, and enhanced lighting.
- A redesigned color panel, with Gray Box colors set in the config.
- Panels for the 2D views, and a Surface Inspector button on the Panels toolbar.
- Drag lights directly in the 3D view.
- The texture browser shows alpha and texture sizes. The material list can be toggled, and a "display all textures" option was added.
- New app icon.

### Changed
- Redesigned the toolbar with new 48px art and regrouped bands. Toolbars are unlocked by default.
- Grid on faces now behaves like TrenchBroom's.
- Shortcut changes: Texture Lock is Shift+L, Layers is L, Find is Ctrl+Shift+F, Frame in 2D Views is Ctrl+F, and Drag Faces is F.
- Trigger brushes use a new color.
- Long text in dialogs now wraps.

### Removed
- Floating windows mode. Everything stays docked.
- The Cylinder button on the toolbar.
- The enhanced lighting build option.

### Fixed
- Scaling, layer and shading bugs.
- The 3D view now stays lit when lights are filtered out.
- Display issues in the beta 2 sandbox map.
- Tab and Shift+Tab view switching.
- Faster grid drawing on brushes.

## [0.9.b2] - 2026-12-07

### Added
- **Groups:** Group (Ctrl+G), Ungroup (Ctrl+Shift+G), Merge Groups, and Rename (Ctrl+Alt+G), with group names shown in the views.
- **Layers** in a new Level panel.
- **UV editor** in the Surface panel, with skew support and texture find and replace.
- **Generate menu:** Stairs, Bridge, Arch Bridge, Teleporter and Jumppad.
- **Gameplay helpers:** visualizers for doors, buttons, train paths and monster sight lines, Monster Hulls, and a `trigger_push` arc preview.
- **3D view:**
  - Animated textures, skies and models.
  - Light radius, light markers and light models.
  - Surface lights, sky lights and colored lights.
  - Enhanced 3D lighting (F5).
  - Fog, Game View and the Gray Box draw mode.
  - Show entities as boxes.
  - Render modes and a field of view setting.
- An animated 3D preview of the selected entity in the entity panel.
- Quake.fgd support.
- **Editing:**
  - Drop to Floor (Shift+D) and Drop Lift to Floor (Ctrl+Shift+D).
  - Isolate Selection (`/`).
  - Clip curve.
  - Inward slice extrude.
  - Clone direction and distance.
  - Drag blocks in the 3D view, and panning.
  - Working copy and paste, with Del to delete.
  - A right-click menu in the 3D view.
- Check Map, plus an optional automatic check on startup.
- Pointfile load and clear.
- Grid on faces.
- The camera position is saved per map.
- Viewport layouts: *3D + side panel*, *Four views*, and *3D + three views*.
- A Materials tab.
- WAD configuration and a WAD folder setting.
- Settings for logging, mouse speed and turn speed. Startup defaults are kept in a config file.
- Toolbar toggle buttons, hints, and the option to unlock toolbars and drag them to reorder.
- Quarry prefab browser (removed in b4).
- Clear Console.

### Changed
- New toolbar art and icons.
- Refreshed the preferences window.
- Renamed the remaining "QuakeEd" strings to eQuakEd.

### Fixed
- A white flash when pressing F9.
- Bugs in clone, startup, the UV tools and the preferences window.
- Replaced the SlabAllocator and the old MRU (recent files) code because of licensing concerns.

## [0.9.b1] - 2026-12-04

First beta, built on QuakeEd 3.2.

### Added
- A docked layout with synced views and a console toggle.
- Dark mode.
- 3D models of entities in the camera view (Show Models).
- Support for the Valve220 map format.
- TrenchBroom-style editing in the 3D viewport: move brushes, extrude, and drill.
- Build and Run (F9) and Build Settings (Shift+F9).
- A Show Skip filter.

### Changed
- Renamed the window presets.

### Fixed
- A crash related to light names.
