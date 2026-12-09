# eQuakEd b3 - toolbar cleanup and centering

Includes the earlier Surface button move. Commands, menus and shortcuts are unchanged; only toolbar buttons went.

Removed buttons: New/Open/Save/Save As, Cut/Copy/Paste/Find, Clone/Invert/Delete, Undo/Redo, Map Info, Entity Info, Hollow/Subtract/Merge, Draw Brush, Clipper, Drag Edges, Drag Vertices, Ungroup, Camera Speed.

Bands: File, Edit, CSG and Entity are gone (also from Window > Tool Bar). Connect moved into Tools (now Drag Faces + Connect). "Flip / Rotate" renamed "Transform".
Default order: Transform, Select | Textures, Panels, Show/Hide, Build, Lighting, View | Tools, Primitives. Each row is centered.
A saved layout overrides the default order: right-click the toolbar > Reset Toolbar Order to see it.
Removed bands keep their index (slot NULL), so the registry layout, menu ids and g_hwndToolbar[n] still line up.
