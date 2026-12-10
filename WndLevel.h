//==============================
//	WndLevel.h
//==============================
#ifndef __WNDLEVEL_H__
#define __WNDLEVEL_H__

// the "Level" panel: layers now, map wide settings later. it docks as a side
// panel tab in the "3D + side panel" layout, and floats in the others

extern HWND g_hwndLevel;		// the docked one, a hidden child of the main window

void	WndLevel_Create();
void	WndLevel_Refresh();
void	WndLevel_ShowFloating();	// open the floating one, or close it if it's showing
HWND	WndLevel_FloatHwnd();		// the floating one, NULL when closed
void	WndLevel_AddToLayerMenu(HMENU menu, UINT flags);	// "Add to layer" submenu
bool	WndLevel_MenuCommand(int cmd);	// true if it was one of that submenu's

#define CTX_LAYER_FIRST	52000	// + layer index, for the "Add to layer" submenu
#define CTX_LAYER_NEW	52999

#endif
