//==============================
//	WndTexList.h
//==============================
#ifndef __WNDTEXLIST_H__
#define __WNDTEXLIST_H__

// the Textures tab's left column: a preview size slider and the texture sets,
// GTK Radiant style. picking one shows only it in the browser on the right

extern HWND g_hwndTexList;

void	WndTexList_Create();
void	WndTexList_Refresh();
int		WndTexList_Width(int sideWidth, int wanted);	// wanted: dragged width, 0 for the default

// the control strip across the top of the Textures tab: view menu, find/replace,
// reload, the browser's sort/filter toggles, preview size and search
#define TEXSTRIP_H	32
extern HWND g_hwndTexStrip;
void	WndTexStrip_Create();
void	WndTexStrip_Refresh();

#endif
