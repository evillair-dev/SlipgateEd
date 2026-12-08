# Gray Box selection wireframe v2 (eQuakEd 3.3 b2)

Files: CameraRenderer.cpp, CameraRenderer.h, cfgvars.h, ColorTable.h (drop in, Rebuild Solution).
Replaces eQuakEd_b2_graybox_selection_wireframe.zip.

- Gray Box selection wireframe is now 1 px (was 2 px).
- Two colours, both in Prefs > Colors > Gray Box:
  - Brush selection (key graySelBrush), default orange like Selection.
  - Face selection (key graySelFace), default white.
- Edges in sight are solid. Edges behind geometry are faint (25%).
- Old cfg files and colour presets without these keys get the defaults.
- Checked: MinGW syntax pass on CameraRenderer.cpp. Not built with MSVC or run here.
