//==============================
//	WndMain_Status.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "WndMain.h"
#include "map.h"
#include "Tool.h"
#include "Mods.h"

/*
===============================================================

	STATUS BAR

===============================================================
*/

HWND g_hwndStatus;

/*
0: help/mouseover/etc
1: grid
2: brush
3: selection
*/

/*
==============
WndMain_Status
==============
*/
void WndMain_Status(const char *psz, int part)
{
	SendMessage(g_hwndStatus, SB_SETTEXT, part, (LPARAM)psz);
}

/*
==============
WndMain_UpdateBrushStatusBar
==============
*/
void WndMain_UpdateBrushStatusBar()
{
	char		numbrushbuffer[128] = "";

	sprintf(numbrushbuffer, "Brushes: %d\tEntities: %d\tTextures: %d",
		g_map.numBrushes, g_map.numEntities, g_map.numTextures);
	WndMain_Status(numbrushbuffer, 2);
}

/*
==============
WndMain_UpdateGridStatusBar
==============
*/
void WndMain_UpdateGridStatusBar()
{
	char gridstatus[128] = "";

	sprintf(gridstatus, "Grid Size: %d\tGrid Snap: %s\tTool: %s\tTexture Lock: %s\tCubic Clip: %d",
		g_qeglobals.d_nGridSize,
		g_qeglobals.bGridSnap ? "On" : "OFF",
		Tool::stack.back()->modal ? Tool::stack.back()->name : "None",
		g_qeglobals.d_bTextureLock ? "On" : "Off",
		g_cfgEditor.CubicClip ? (int)g_cfgEditor.CubicScale * 64 : 0
		);
	WndMain_Status(gridstatus, 1);
}

// a click on the mod field (the last one) opens the mod menu
static LRESULT CALLBACK ModClickProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if (msg == WM_LBUTTONUP)
	{
		RECT r;
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (SendMessage(wnd, SB_GETRECT, 4, (LPARAM)&r) && PtInRect(&r, pt))
		{
			Mods::ShowMenu(GetParent(wnd));
			return 0;
		}
	}
	return DefSubclassProc(wnd, msg, wParam, lParam);
}

/*
==============
WndMain_CreateStatusBar
==============
*/
void WndMain_CreateStatusBar(HWND hWnd)
{
	HWND hwndSB;
	int partsize[5] = { 256, 800, 1100, 1400, -1 };	// room for the field dividers; the last one is the mod

	hwndSB = CreateStatusWindow(
		QE3_STATUSBAR_STYLE,	// window styles
		"Ready", 				// text for first pane 
		hWnd, 					// parent window
		ID_STATUSBAR);			// window ID


	SendMessage(hwndSB, SB_SETPARTS, 5, (LPARAM)partsize); // EER
	SetWindowSubclass(hwndSB, Theme::StatusProc, 1, 0);
	SetWindowSubclass(hwndSB, ModClickProc, 2, 0);
	SendMessage(hwndSB, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);

	g_hwndStatus = hwndSB;
	Mods::UpdateStatus();
}



