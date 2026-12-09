# eQuakEd b3 - Surface Inspector button moved

- One Surface Inspector button, at the end of the Panels band (console, entity, textures, surface), using cell 44 of toolbar48.bmp (Yves's redrawn blue grid).
- Removed the old cell-44 button from the Textures band (Replace All stays).
- Removed toolbar_surface48.bmp: its loading code (WndMain_Toolbar.cpp), its rc line (win_qe3.rc) and IDB_TB_SURFACE (resource.h). Delete toolbar_surface48.bmp from the repo.
- Theme::AddToolbarIcon is now unused but kept for future icons.
- Not shipped: toolbar48.bmp (use your own). toolbar2.bmp cell 44 still has the old small art, used only if the 48px strip fails to load.
