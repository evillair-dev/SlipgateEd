# Slipgate

Slipgate is a modernized Quake 1 level editor forked from Lunaran's Win32/OpenGL QuakeEd 3.2 (quaked3), itself descended from id Software's QuakeEd.

It keeps the speed and small footprint of classic QuakeEd and adds TrenchBroom-style 3D editing, Radiant selection tools, real-time lighting previews and a customizable dark dockable interface: roughly 150 new features on top of QuakeEd 3.2.

Windows (x64) only. Quake 1 only.

Website: https://evillair.net/SlipgateEd/

![Slipgate with Live Lighting, Layers and the Entity panel](docs/screenshots/SGE_01.jpg)

## Key features

### 3D viewport and rendering
- **Real-time lighting:** Live Lighting (F5) with optional shadows, light radius spheres, surface lights, sun and sky light with shadows, and colored lights, plus .LIT Preview (F6) to show the compiler's lightmaps, with the moving sky or the map's skybox. Drag lights directly in the 3D view.
- **Animated entity models** in the camera view, with an animation picker.
- **Visual modes and overlays:** TrenchBroom-style face grid, GrayBox blockout mode, Game View (hides editor overlays), monster hulls with facing arrows and sight cones, entity path helper ghosts.
- **Rendering options:** texture filtering presets (Pixelated, Retro, Smooth, Smooth + Mipmaps), anisotropic filtering, MSAA, FOV, distance fog, animated liquids and skies, alpha for fence textures.
- **Start from Here:** right-click in the 3D view to compile and spawn the player at the cursor, without touching your saved .map.

### Editing and geometry
- **3D brush tools:** TrenchBroom-style brush creation, face extrusion, drilling, bevel clipping, inward slice extrude.
- **Valve 220 and Standard .map**, lossless; decimal plane points; Texture Vertex Lock.
- **Groups and Layers:** TrenchBroom-compatible groups (Ctrl+G) and a Layers panel (L) with visibility, lock, compile omission and per-layer selection.
- **Radiant selection helpers:** Select Connected, Connected Faces Same Texture, Grow/Shrink Face Selection, Drop to Floor, Isolate Selection, CSG Hollow No Overlap.
- **Generators (Tools > Generate):** stairs, arch bridges, bridges between faces, doors, secret doors, lifts, platforms, teleporters, rocks, icosahedrons and jump pads with a draggable trajectory arc.

### UV, textures and entities
- **UV gizmo** in the Surface panel, and Find/Replace textures.
- **Texture browser** with search, usage/group filters, size scaling, automatic wad key syncing and fallback wads.
- **External textures:** .tga, .png and .jpg images in the `textures` folder are shown in place of the wad textures of the same name.
- **Full .fgd support:** works with TrenchBroom's Quake.fgd; ships a rewritten Quake.fgd with full key and flag help; live entity preview browser with drag-and-drop; target/targetname dropdowns; color picker.

### Interface and build pipeline
- **Dark dockable UI:** split panes with layout presets, linkable 2D views, optional floating panel window, customizable toolbar.
- **Compiler and map checker:** Build and Run (F9), Compile Only (F10), Check Map (leaks with pointfile viewer, off-grid points, solid entity checks with fixes).

### New in 1.0 RC1
- **Your own shortcuts:** Preferences > Shortcuts lists every command and lets you change its keys.
- **Toolbar on any side** of the window, and a Selection Sets window.
- **Skies:** the moving clouds or the map's skybox in .LIT Preview, sunlight through sky faces in Live Lighting.
- **External textures** in place of the wad images.

### Since 0.9.b5
- **Blocking out:** Repeat Transform (Ctrl+D), Clone Array, Random Scatter, working pivot (P), multi-face extrude, CSG Make Room and Intersect, grid down to 0.125.
- **Texturing:** Unwrap lays arches and pipes out as one strip; Convert To for tool textures and func_detail.
- **Finding your way:** Outliner (F3), named selection sets, 3D size readout.
- **Compiled maps:** BSP Reference, BSP Debugger (vis), Show Portals, Compile Region Only, Import .bsp, Export OBJ.

## Screenshots

| | |
|---|---|
| ![UV gizmo in the Surface panel](docs/screenshots/SGE_02.jpg) | ![4 Views + Panels layout with the texture browser](docs/screenshots/SGE_03.jpg) |
| UV gizmo in the Surface panel, face grid | 4 Views + Panels layout, texture browser |
| ![3D + Z view layout](docs/screenshots/SGE_04.jpg) | ![GrayBox mode with the floating panel window](docs/screenshots/SGE_05.jpg) |
| Camera, Top and Z views with the texture browser | GrayBox mode and the floating panel window |

## Quick reference

| Action | Shortcut |
|---|---|
| Build and Run / Compile Only | F9 / F10 |
| Build Settings | Shift+F9 |
| Outliner | F3 |
| Grid smaller / larger (down to 0.125) | - / + |
| Grid on faces | Shift+G |
| Rotate / Rotate 45 | R / Alt+R |
| Move / rotate gizmo (if enabled) | W |
| Extrude faces (3D) or an edge (2D) | Ctrl+Shift+drag |
| Live Lighting / .LIT Preview | F5 / F6 |
| Clone selection (toward cursor) | Space |
| Repeat the last move, rotate or clone | Ctrl+D |
| Clone Array (copies with move and turn) | Shift+Space |
| Working pivot under the mouse (Esc clears) | P |
| Group / Ungroup / Rename Group | Ctrl+G / Ctrl+Shift+G / Ctrl+Alt+G |
| Layers panel | L |
| Texture Lock | Shift+L |
| Auto Skip outside faces (camera inside the map) | F7 |
| Isolate Selection | / |
| Drop to Floor | Shift+D |
| Select Connected | Ctrl+Shift+E |
| Connected Faces (same texture) | Ctrl+Shift+T |
| Grow / Shrink face selection | = / - |
| Snap selection to grid | Alt+G |
| Paste at pointer | Ctrl+Shift+V |
| Frame in 2D views | Ctrl+F |
| Find entity / brush | Ctrl+Shift+F |

## Getting started

1. Download the latest .zip from the [Releases](../../releases) page and extract it anywhere.
2. Run `SlipgateEd.exe`. Set your Quake folder, wad folder and compilers (qbsp, vis, light; ericw-tools recommended) in Edit > Preferences.
3. Open a .map, or pick a layout under Window > Layouts and start building.

Settings are kept next to the exe in `sge.cfg`, per-map camera and browser state in `sge_maps.cfg`. Older eQuakEd `eqd*.cfg` files are migrated on first start.

## Building from source

See [BUILDING.md](BUILDING.md).

## History

id Software released the QuakeEd 4 source (Quake 2 Tools) under the GPL. Around 2007 Basil "eerie" Nikityuk back-ported it to Quake as QuakeEd 3.1. In 2008 "sikkpin" continued it, folding in code from QERadiant and from M. "Incubus" Milley's QuakeEd 5. From 2018 Lunaran rewrote much of it in C++ as QuakeEd 3.2. Slipgate continues from QuakeEd 3.2.

## Credits

- **id Software:** original QuakeEd / QuakeEd 4 (Quake 2 Tools source, GPL)
- **Basil "eerie" Nikityuk:** QuakeEd 3.1
- **sikkpin**, with code from **QERadiant** and **QuakeEd 5** (M. "Incubus" Milley)
- **Lunaran** (itslunaranyo): QuakeEd 3.2
- **autolycus**, **CZG** and others: the original Quake.fgd that Slipgate's Quake.fgd is based on
- **Slipgate:** Yves 'evillair' Allaire
- Development assisted by Claude (Anthropic)

Third-party libraries: Dear ImGui, stb, gl3w, GLEW, GLM and the Source Sans Pro font. See [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

## License

Slipgate is free software under the **GNU General Public License, version 2**, the license of id Software's original source release. See [LICENSE](LICENSE).

Bundled third-party components keep their own licenses (MIT, BSD, public domain, SIL OFL 1.1), all GPL-compatible. Their notices are in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt).

Quake is a trademark of id Software / ZeniMax Media. Slipgate is not affiliated with or endorsed by them, and ships no Quake game data: you need your own copy of Quake.
