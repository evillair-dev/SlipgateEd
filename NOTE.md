# App icon on panels + floating Textures = docked layout (eQuakEd 3.3 b3)

Files: Window.h, Window.cpp, WndMain.cpp, WndMain.h, WndMain_Menu.cpp. Drop in, Rebuild Solution.
Goes on top of eQuakEd_b3_layers_surface_toggles.zip (WndMain_Menu.cpp includes the earlier menu changes).

Panel icons
- Every window with the dark title bar now shows the eQuakEd icon (IDI_ICON1): floating Entities, Textures, Layers, Surface Inspector, grid/camera views and the themed dialogs. Done once in Window::DarkTitleBar (new Window::AppIcon).

Floating Textures (4-view layouts)
- Now a "Textures" frame holding the very same parts as the docked Textures tab: control strip (view menu, find, reload, Usage/Group/Used/Size), wad list on the left with the draggable gap, browser, search bar at the bottom. One layout function (WndMain_LayoutTexPanel) is used by both.
- The old bottom bar (orange Usage/Group buttons) is no longer used there.
- T / Panels button / Window > Texture View toggle it. Size and visibility are remembered (TexFloatPos); first time it takes the old floating browser's place.
- Wad list width is shared with the docked tab.
- Switching between layout C and A/B moves the parts between the side panel and the frame.
- Checked: MinGW syntax pass (also without -fpermissive for WndMain.cpp / Window.cpp). Not built with MSVC or run here, so layout switching and the first open are the things to try.
