//==============================
//	WndTexList.h
//==============================
#ifndef __WNDTEXLIST_H__
#define __WNDTEXLIST_H__

#include <map>

// the Textures tab's left column: a preview size slider and the texture sets,
// GTK Radiant style. picking one shows only it in the browser on the right

extern HWND g_hwndTexList;
extern bool g_texListHidden;	// eye menu > Show Wad List off: the browser takes the whole width

void	WndTexList_Create();
void	WndTexList_Refresh();
int		WndTexList_Width(int sideWidth, int wanted);	// wanted: dragged width, 0 for the default

// the control strip across the top of the Textures tab: view menu, find/replace,
// reload, the browser's sort/filter toggles, preview size and search
#define TEXSTRIP_H	32
extern HWND g_hwndTexStrip;
// the search bar under the browser, across the whole tab; its top edge ends the browser
#define TEXSEARCH_H	34
extern HWND g_hwndTexSearchBar;
void	WndTexStrip_Create();
void	WndTexStrip_Refresh();

// per map: preview size, Fixed Size, Usage, Group, Used, Show all .wads, the picked wad
void	WndTexList_GetMapState(std::map<std::string, std::string> &kv);
void	WndTexList_SetMapState(const std::map<std::string, std::string> &kv);

#endif
