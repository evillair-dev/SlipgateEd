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
HWND g_hwndModCombo;	// the project dropdown in the last part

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
		g_map.numBrushes, g_map.numEntities, g_map.CountTextures());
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

	sprintf(gridstatus, "Grid Size: %g\tGrid Snap: %s\tTool: %s\tTexture Lock: %s\tCubic Clip: %d",
		g_qeglobals.d_nGridSize,
		g_qeglobals.bGridSnap ? "On" : "OFF",
		Tool::stack.back()->modal ? Tool::stack.back()->name : "None",
		g_qeglobals.d_bTextureLock ? "On" : "Off",
		g_cfgEditor.CubicClip ? (int)g_cfgEditor.CubicScale * 64 : 0
		);
	WndMain_Status(gridstatus, 1);
}

// the dropdown sits after the "Mod:" label, as tall as the bar allows
static void ModCombo_Layout(HWND bar)
{
	RECT r, bc;
	GetClientRect(bar, &bc);
	// on a narrow window the parts before it give way, so the dropdown always shows
	int partsize[5] = { 256, 800, 1100, 1400, -1 };
	for (int i = 3; i >= 0; i--)
		partsize[i] = max(1, min(partsize[i], (int)bc.right - 230 - (3 - i)));
	SendMessage(bar, SB_SETPARTS, 5, (LPARAM)partsize);
	if (!g_hwndModCombo || !SendMessage(bar, SB_GETRECT, 4, (LPARAM)&r))
		return;
	SIZE label = { 28, 0 };
	if (HDC dc = GetDC(bar))
	{
		HGDIOBJ old = SelectObject(dc, Theme::UIFont());
		GetTextExtentPoint32A(dc, "Mod:", 4, &label);
		SelectObject(dc, old);
		ReleaseDC(bar, dc);
	}
	const int x = r.left + 4 + label.cx + 6;
	const int w = min(170, (int)bc.right - x - 18);	// clear of the window's size grip
	const int h = bc.bottom - 5;		// the bar's lines stay visible
	if (w < 40 || h < 8)
	{
		ShowWindow(g_hwndModCombo, SW_HIDE);
		return;
	}
	SetWindowPos(g_hwndModCombo, NULL, x, 3, w, 200, SWP_NOZORDER | SWP_NOACTIVATE);
	int item = (int)SendMessage(g_hwndModCombo, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
	for (int pass = 0; pass < 3; pass++)
	{	// a combo box takes its height from its item height plus a frame of its own: step to the right one
		RECT cr;
		GetWindowRect(g_hwndModCombo, &cr);
		const int off = (cr.bottom - cr.top) - h;
		if (!off || item - off < 6)
			break;
		item -= off;
		SendMessage(g_hwndModCombo, CB_SETITEMHEIGHT, (WPARAM)-1, item);
	}
	ShowWindow(g_hwndModCombo, SW_SHOWNA);
}

static LRESULT CALLBACK StatusSizeProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
	if (msg == WM_SIZE)
		ModCombo_Layout(wnd);
	return r;
}

// opens the project menu in place of the box's own list, and never takes the keyboard from the views
static LRESULT CALLBACK ModComboProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	switch (msg)
	{
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		RECT r;
		GetWindowRect(wnd, &r);
		Mods::ShowMenu(g_hwndMain, r);
		return 0;
	}
	case WM_MOUSEWHEEL:
		return 0;
	case WM_NCDESTROY:
		g_hwndModCombo = NULL;
		break;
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
		QE3_STATUSBAR_STYLE | WS_CLIPCHILDREN,	// window styles
		"Ready", 				// text for first pane 
		hWnd, 					// parent window
		ID_STATUSBAR);			// window ID


	SendMessage(hwndSB, SB_SETPARTS, 5, (LPARAM)partsize); // EER
	SetWindowSubclass(hwndSB, Theme::StatusProc, 1, 0);
	SetWindowSubclass(hwndSB, StatusSizeProc, 2, 0);
	SendMessage(hwndSB, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	SendMessage(hwndSB, SB_SETTEXT, 4, (LPARAM)"Mod:");

	g_hwndModCombo = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | CBS_DROPDOWNLIST,
		0, 0, 10, 200, hwndSB, NULL, g_qeglobals.d_hInstance, NULL);
	SendMessage(g_hwndModCombo, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
	Theme::DarkChild(g_hwndModCombo, 0);
	SetWindowSubclass(g_hwndModCombo, ModComboProc, 1, 0);

	g_hwndStatus = hwndSB;
	ModCombo_Layout(hwndSB);
	Mods::UpdateStatus();
}



