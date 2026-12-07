//==============================
//	WndMain_Toolbar.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "WndMain.h"

/*
===============================================================

	TOOLBAR

===============================================================
*/

HWND g_hwndToolbar[REBARBANDCOUNT];
HWND g_hwndRebar;

const char qe_rebarRegKey[] = "QERebarLayout";

// one entry per band, in on-screen order
struct rebarBand_t {
	UINT id;
	UINT width;
	BOOL newRow;
	BOOL hidden;
};

struct qeRebarLayout_t {
	long nSize;
	long nCount;
	int iconSize;	// band widths only apply to the icon size they were saved at
	rebarBand_t bands[REBARBANDCOUNT];
};

static int s_iconPercent = 100;	// what the toolbars were actually built with

// space left after each toolbar's buttons, so the groups read apart
static int WndMain_ToolbarGap() { return 12 * s_iconPercent / 100; }

/*
==============
WndMain_RestoreRebarLayout
==============
*/
static void WndMain_RestoreRebarLayout()
{
	qeRebarLayout_t layout;
	long l = sizeof(layout);
	// a layout saved before a band was added is shorter: it still says which of
	// the bands it knew were hidden, and the new ones start out shown
	const long head = (long)offsetof(qeRebarLayout_t, bands);
	if (!Sys_RegistryLoadInfo(qe_rebarRegKey, &layout, &l) || l < head ||
		layout.nSize != l || layout.nCount < 1 || layout.nCount > REBARBANDCOUNT ||
		l != head + layout.nCount * (long)sizeof(rebarBand_t))
		return;

	// the saved order first (toolbars can be moved while unlocked), then which ones are hidden;
	// widths and rows are worked out again by the packing
	for (int i = 0, pos = 0; i < layout.nCount; i++)
	{
		int at = (int)SendMessage(g_hwndRebar, RB_IDTOINDEX, (WPARAM)layout.bands[i].id, 0);
		if (at < 0)
			continue;
		if (at != pos && pos < REBARBANDCOUNT)
			SendMessage(g_hwndRebar, RB_MOVEBAND, (WPARAM)at, (LPARAM)pos);
		at = pos++;

		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)at, (LPARAM)&band))
			continue;

		band.fStyle &= ~(RBBS_BREAK | RBBS_HIDDEN);
		if (layout.bands[i].hidden)
			band.fStyle |= RBBS_HIDDEN;
		SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)at, (LPARAM)&band);
	}
}

bool g_bToolbarsUnlocked = false;

// right click on the empty part of the toolbars: a small menu of its own
static void WndMain_ToolbarContextMenu(POINT pt)
{
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, MF_STRING, 1, g_bToolbarsUnlocked ? "Lock Toolbars" : "Unlock Toolbars");
	AppendMenuA(menu, MF_STRING, 2, "Reset Toolbar Order");
	int pick = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwndMain, NULL);
	DestroyMenu(menu);
	if (pick == 1)
		WndMain_LockToolbars(g_bToolbarsUnlocked);	// unlocked -> lock, locked -> unlock
	else if (pick == 2)
		WndMain_ResetToolbarOrder();
}

/*
==============
WndMain_RelayoutRebar

after a band moved: touch every band's style (that is what makes the rebar lay itself out
again, the same thing locking the toolbars does), then pack the rows and repaint
==============
*/
static void WndMain_RelayoutRebar()
{
	if (!g_hwndRebar)
		return;
	int count = (int)SendMessage(g_hwndRebar, RB_GETBANDCOUNT, 0, 0);
	for (int i = 0; i < count; i++)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band))
			continue;
		// setting the same style again changes nothing, so the rebar keeps its old rows. flip the
		// grip flag and back (what locking and unlocking does), which does make it lay out again
		const DWORD style = band.fStyle;
		band.fStyle = style ^ RBBS_NOGRIPPER;
		SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)i, (LPARAM)&band);
		band.fStyle = style;
		SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)i, (LPARAM)&band);
	}
	WndMain_PackRebar();
	RECT rc;
	GetClientRect(g_hwndRebar, &rc);
	SendMessage(g_hwndRebar, RB_SIZETORECT, 0, (LPARAM)&rc);
	WndMain_RedrawRebar();
	UpdateWindow(g_hwndRebar);
}

/*
==============
WndMain_LockToolbars

unlocked: the bands get grippers and can be dragged into another order. the order is
saved when the editor closes, and the packing lays the rows out again after a drop
==============
*/
void WndMain_LockToolbars(bool lock)
{
	g_bToolbarsUnlocked = !lock;
	Theme::rebarGrippers = !lock;
	Theme::rebarMoved = WndMain_RelayoutRebar;
	if (!g_hwndRebar)
		return;
	LONG_PTR style = GetWindowLongPtr(g_hwndRebar, GWL_STYLE);
	style = lock ? (style | RBS_FIXEDORDER) : (style & ~(LONG_PTR)RBS_FIXEDORDER);
	SetWindowLongPtr(g_hwndRebar, GWL_STYLE, style);
	int count = (int)SendMessage(g_hwndRebar, RB_GETBANDCOUNT, 0, 0);
	for (int i = 0; i < count; i++)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band))
			continue;
		band.fStyle = lock ? (band.fStyle | RBBS_NOGRIPPER) : (band.fStyle & ~(RBBS_NOGRIPPER | RBBS_FIXEDSIZE));
		SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)i, (LPARAM)&band);
	}
	WndMain_PackRebar();
	WndMain_RedrawRebar();
}

// back to the order they came in
void WndMain_ResetToolbarOrder()
{
	if (!g_hwndRebar)
		return;
	for (int p = 0; p < REBARBANDCOUNT; p++)
	{
		int at = (int)SendMessage(g_hwndRebar, RB_IDTOINDEX, (WPARAM)(ID_TOOLBAR + p), 0);
		if (at >= 0 && at != p)
			SendMessage(g_hwndRebar, RB_MOVEBAND, (WPARAM)at, (LPARAM)p);
	}
	WndMain_PackRebar();
	WndMain_RedrawRebar();
}

/*
==============
WndMain_RedrawRebar

transparent toolbars leave trails when bands move unless the whole strip repaints
==============
*/
void WndMain_RedrawRebar()
{
	if (g_hwndRebar)
		RedrawWindow(g_hwndRebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

/*
	The rebar hands any spare width in a row to whichever band it likes, which
	left the last toolbars stuck at the right edge. So lay the rows out here:
	bands go left to right at their own width plus the gap, a band that doesn't
	fit starts a new row, and the last band of each row is given exactly the
	rest of the row, leaving the rebar nothing to hand out.
*/
void WndMain_PackRebar()
{
	static bool packing;
	if (!g_hwndRebar || packing)
		return;
	RECT rc;
	GetClientRect(g_hwndRebar, &rc);
	int width = rc.right - rc.left;
	if (width <= 0)
		return;
	packing = true;

	struct slot_t { int index; int want; bool brk; };
	std::vector<slot_t> slots;
	int count = (int)SendMessage(g_hwndRebar, RB_GETBANDCOUNT, 0, 0);
	int x = 0;
	for (int i = 0; i < count; i++)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE | RBBIM_IDEALSIZE | RBBIM_CHILDSIZE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band) || (band.fStyle & RBBS_HIDDEN))
			continue;
		RECT edge = {};
		SendMessage(g_hwndRebar, RB_GETBANDBORDERS, (WPARAM)i, (LPARAM)&edge);
		int want = edge.left + edge.right + (int)(band.cxIdeal ? band.cxIdeal : band.cxMinChild) + WndMain_ToolbarGap();
		bool brk = x > 0 && x + want > width;
		if (brk)
			x = 0;
		x += want;
		slots.push_back({ i, want, brk });
	}

	SendMessage(g_hwndRebar, WM_SETREDRAW, FALSE, 0);
	for (auto &s : slots)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE;
		SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)s.index, (LPARAM)&band);
		DWORD style = s.brk ? (band.fStyle | RBBS_BREAK) : (band.fStyle & ~RBBS_BREAK);
		if (style != band.fStyle)
		{
			band.fStyle = style;
			SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)s.index, (LPARAM)&band);
		}
	}
	for (int pass = 0; pass < 2; pass++)	// the second settles anything the first nudged
	{
		size_t rowStart = 0;
		for (size_t i = 0; i < slots.size(); i++)
		{
			bool last = i + 1 == slots.size() || slots[i + 1].brk;
			int cx = slots[i].want;
			if (last)
			{
				int used = 0;
				for (size_t j = rowStart; j < i; j++)
					used += slots[j].want;
				cx = (std::max)(cx, width - used);
				rowStart = i + 1;
			}
			REBARBANDINFO band = {};
			band.cbSize = REBARBANDINFO_V3_SIZE;
			band.fMask = RBBIM_SIZE;
			band.cx = cx;
			SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)slots[i].index, (LPARAM)&band);
		}
	}
	SendMessage(g_hwndRebar, WM_SETREDRAW, TRUE, 0);
	WndMain_RedrawRebar();
	packing = false;
}

void WndMain_ShowRebarBand(int index)
{
	if (!g_hwndRebar || index < 0)
		return;
	SendMessage(g_hwndRebar, RB_SHOWBAND, (WPARAM)index, (LPARAM)TRUE);
	WndMain_PackRebar();
}

/*
==============
WndMain_ToolbarProc

classic toolbars draw their separators as white etched lines: draw a dark one
over each instead
==============
*/
static LRESULT CALLBACK WndMain_ToolbarProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if (msg == WM_RBUTTONUP || msg == WM_CONTEXTMENU)
	{	// a right click beside the buttons is a right click on the toolbars
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		POINT client = pt;
		if (msg == WM_RBUTTONUP)
			ClientToScreen(wnd, &pt);
		else
		{
			if (pt.x == -1 && pt.y == -1)
				GetCursorPos(&pt);
			client = pt;
			ScreenToClient(wnd, &client);
		}
		if ((int)SendMessage(wnd, TB_HITTEST, 0, (LPARAM)&client) < 0)
		{
			Theme::rebarContext(pt);
			return 0;
		}
	}
	// unlocked: the buttons are out of the way, the whole band is a drag handle (the rebar gets the mouse)
	if (msg == WM_NCHITTEST && Theme::rebarGrippers)
		return HTTRANSPARENT;
	LRESULT result = DefSubclassProc(wnd, msg, wParam, lParam);
	if (msg == WM_PAINT)
	{
		HDC dc = GetDC(wnd);
		int count = (int)SendMessage(wnd, TB_BUTTONCOUNT, 0, 0);
		for (int i = 0; i < count; i++)
		{
			TBBUTTON b = {};
			if (!SendMessage(wnd, TB_GETBUTTON, (WPARAM)i, (LPARAM)&b) || !(b.fsStyle & TBSTYLE_SEP) || (b.fsState & TBSTATE_HIDDEN))
				continue;
			RECT r;
			if (!SendMessage(wnd, TB_GETITEMRECT, (WPARAM)i, (LPARAM)&r))
				continue;
			Theme::Fill(dc, r, Theme::Panel);
			int x = (r.left + r.right) / 2;
			RECT line = { x, r.top + 3, x + 1, r.bottom - 3 };
			Theme::Fill(dc, line, Theme::Edge);
		}
		ReleaseDC(wnd, dc);
	}
	return result;
}

/*
==============
WndMain_SaveRebarPositions
==============
*/
void WndMain_SaveRebarPositions()
{
	qeRebarLayout_t layout = {};
	layout.nSize = sizeof(layout);
	layout.nCount = REBARBANDCOUNT;
	layout.iconSize = s_iconPercent;

	for (int i = 0; i < REBARBANDCOUNT; i++)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE | RBBIM_ID | RBBIM_SIZE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band))
			return;		// keep the last good layout

		layout.bands[i].id = band.wID;
		layout.bands[i].width = band.cx;
		layout.bands[i].newRow = !!(band.fStyle & RBBS_BREAK);
		layout.bands[i].hidden = !!(band.fStyle & RBBS_HIDDEN);
	}

	Sys_RegistrySaveInfo(qe_rebarRegKey, &layout, sizeof(layout));
}

/*
==============
WndMain_CreateToolBar
==============
*/
HWND WndMain_CreateToolBar(HWND hWnd, HINSTANCE hInst, int nIndex, TBBUTTON* tbbuttons, int nButtons)
{
	HWND			hwndTB;
	REBARBANDINFO	rbBand;
	DWORD			dwBtnSize;
	int				barSize;

	hwndTB = CreateToolbarEx(hWnd,	// Handle to the parent window 
		QE3_TOOLBAR_STYLE,			// Styles
		ID_TOOLBAR,					// Control identifier
		nButtons,					// Number of button images 
		(HINSTANCE)hInst,			// Module instance 
		IDR_TOOLBAR2,				// Resource identifier for the bitmap resource
		(LPCTBBUTTON)tbbuttons,		// Address of an array of TBBUTTON 
		nButtons,					// Number of buttons to add to toolbar
		0, 0,						// width & height of buttons
		0, 0,						// width & height of bitmaps
		sizeof(TBBUTTON));			// Size of a TBBUTTON structure

	// dark theme: flat classic toolbar with recolored icons
	SetWindowTheme(hwndTB, L"", L"");
	SetWindowSubclass(hwndTB, WndMain_ToolbarProc, 1, 0);
	SetWindowLong(hwndTB, GWL_STYLE, GetWindowLong(hwndTB, GWL_STYLE) | TBSTYLE_FLAT | TBSTYLE_TRANSPARENT);
	int percent = 150;	// toolbar icons are fixed at 150% (24px); the 48px art is scaled down for sharpness
	int iconSize = 16 * percent / 100;
	s_iconPercent = percent;
	static HIMAGELIST icons = Theme::ToolbarIcons(hInst, IDR_TOOLBAR2, iconSize, IDB_TOOLBAR48);
	SendMessage(hwndTB, TB_SETIMAGELIST, 0, (LPARAM)icons);
	static HIMAGELIST dimIcons = Theme::ToolbarIcons(hInst, IDR_TOOLBAR2, iconSize, IDB_TOOLBAR48, true);
	SendMessage(hwndTB, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)dimIcons);
	if (percent != 100)
	{
		SendMessage(hwndTB, TB_SETBITMAPSIZE, 0, MAKELPARAM(iconSize, iconSize));
		SendMessage(hwndTB, TB_SETBUTTONSIZE, 0, MAKELPARAM(iconSize + 7, iconSize + 6));
		SendMessage(hwndTB, TB_AUTOSIZE, 0, 0);
	}

	// Get the height of the toolbar buttons.
	dwBtnSize = SendMessage(hwndTB, TB_GETBUTTONSIZE, 0, 0);

	barSize = 4;
	for (int i = 0; i < nButtons; i++)
	{
		if (tbbuttons[i].fsStyle == TBSTYLE_SEP)
			barSize += 10;
		else
			barSize += LOWORD(dwBtnSize);
	}

	// Initialize REBARBANDINFO for all coolbar bands.
	rbBand.cbSize = REBARBANDINFO_V3_SIZE;// sizeof(REBARBANDINFO);
	rbBand.fMask = RBBIM_STYLE |		// fStyle is valid
		RBBIM_CHILD |		// hwndChild is valid
		RBBIM_CHILDSIZE |	// cxMinChild and cyMinChild are valid
		RBBIM_SIZE |		// cx is valid
		RBBIM_IDEALSIZE |	// cxIdeal is valid
		RBBIM_ID |			// wID is valid
		RBBIM_COLORS;		// clrFore/clrBack are valid
	rbBand.clrFore = Theme::Text;
	rbBand.clrBack = Theme::Panel;
	rbBand.fStyle = RBBS_CHILDEDGE | RBBS_NOGRIPPER;
	rbBand.hwndChild = hwndTB;
	rbBand.cxMinChild = barSize;
	rbBand.cyMinChild = HIWORD(dwBtnSize);
	rbBand.cx = barSize + WndMain_ToolbarGap();
	rbBand.cxIdeal = barSize;
	rbBand.wID = ID_TOOLBAR + nIndex;

	// Insert band into rebar.
	if (!SendMessage(hWnd, RB_INSERTBAND, (WPARAM)nIndex, (LPARAM)(LPREBARBANDINFO)&rbBand))
	{
		return NULL;
	}
	return hwndTB;
}


/*
==============
WndMain_CreateReBar
==============
*/
void WndMain_CreateReBar(HWND hWnd, HINSTANCE hInst)
{
	HWND		hwndRB;
	REBARINFO	rbi;
	INITCOMMONCONTROLSEX icex;

	// Ensure that the common control DLL is loaded. 
	InitCommonControls();
	icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
	icex.dwICC = ICC_COOL_CLASSES | ICC_BAR_CLASSES;
	InitCommonControlsEx(&icex);

	hwndRB = CreateWindowEx(
		WS_EX_TOOLWINDOW,	// extended window style
		REBARCLASSNAME,		// registered class name
		NULL,				// window name
		QE3_REBAR_STYLE,	// window style
		0, 0, 0, 0,			// window position and size
		hWnd,				// parent or owner window
		(HMENU)ID_REBAR,	// menu or child-window identifier
		hInst,				// application instance
		NULL);				// window-creation data

	if (!hwndRB)
		return;

	SetWindowTheme(hwndRB, L"", L"");
	SetWindowSubclass(hwndRB, Theme::RebarProc, 1, 0);
	Theme::rebarContext = WndMain_ToolbarContextMenu;
	SendMessage(hwndRB, RB_SETBKCOLOR, 0, (LPARAM)Theme::Panel);
	COLORSCHEME scheme = { sizeof(COLORSCHEME), Theme::Hot, Theme::Edge };
	SendMessage(hwndRB, RB_SETCOLORSCHEME, 0, (LPARAM)&scheme);

	// Initialize and send the REBARINFO structure.
	rbi.cbSize = sizeof(REBARINFO);	// Required when using this struct.
	rbi.fMask = 0;
	rbi.himl = (HIMAGELIST)NULL;
	if (!SendMessage(hwndRB, RB_SETBARINFO, 0, (LPARAM)&rbi))
		return;

	int tb = 0;

#define QEMAKETOOLBARBAND(x)	g_hwndToolbar[tb++] = WndMain_CreateToolBar(hwndRB, hInst, tb, (x), (sizeof(x)/sizeof(TBBUTTON)))

	TBBUTTON tb_file[] = {	// 0
		// bitmap, command, state, style, data, string
		{ 0, ID_FILE_NEW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 1, ID_FILE_OPEN, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 2, ID_FILE_SAVE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 3, ID_FILE_SAVEAS, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_file);

	TBBUTTON tb_edit[] = {	// 1
		{ 6, ID_EDIT_CUT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 7, ID_EDIT_COPY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 8, ID_EDIT_PASTE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 14, ID_EDIT_FINDBRUSH, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 9, ID_SELECTION_CLONE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 10, ID_SELECTION_INVERT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 11, ID_SELECTION_DELETE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 12, ID_EDIT_UNDO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 13, ID_EDIT_REDO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_edit);

	TBBUTTON tb_window[] = {	// 2
		{ 45, ID_VIEW_CONSOLE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 46, ID_VIEW_ENTITY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 47, ID_VIEW_TEXTURE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 16, ID_EDIT_MAPINFO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 17, ID_EDIT_ENTITYINFO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 15, ID_EDIT_PREFERENCES, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_window);

	TBBUTTON tb_trans[] = {	// 3
		{ 18, ID_SELECTION_FLIPX, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 19, ID_SELECTION_ROTATEX, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 20, ID_SELECTION_FLIPY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 21, ID_SELECTION_ROTATEY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 22, ID_SELECTION_FLIPZ, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 23, ID_SELECTION_ROTATEZ, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_trans);

	TBBUTTON tb_sel[] = {	// 4
		{ 24, ID_SELECTION_SELECTCOMPLETETALL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 25, ID_SELECTION_SELECTTOUCHING, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 26, ID_SELECTION_SELECTPARTIALTALL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 27, ID_SELECTION_SELECTINSIDE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_sel);

	TBBUTTON tb_csg[] = {	// 5
		{ 28, ID_SELECTION_CSGHOLLOW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 29, ID_SELECTION_CSGSUBTRACT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 30, ID_SELECTION_CSGMERGE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_csg);

	TBBUTTON tb_tools[] = {	// 6
		{ 58, ID_TOOLS_DRAWBRUSHESTOOL, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 31, ID_SELECTION_CLIPPER, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 32, ID_SELECTION_DRAGEDGES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 33, ID_SELECTION_DRAGVERTICES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 57, ID_SELECTION_DRAGFACES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tools);

	TBBUTTON tb_ent[] = {	// 7
		{ 37, ID_SELECTION_UNGROUPENTITY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 38, ID_SELECTION_CONNECT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_ent);

	TBBUTTON tb_czg[] = {	// 8
		{ 40, ID_PRIMITIVES_CZGCYLINDER1, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 41, ID_PRIMITIVES_CZGCYLINDER2, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_czg);

	TBBUTTON tb_tex[] = {	// 9
		{ 43, ID_TEXTURES_REPLACEALL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 44, ID_TEXTURES_INSPECTOR, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tex);

	TBBUTTON tb_view[] = {	// 10
		{ 59, ID_VIEW_FILTER_POPUP, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 48, ID_VIEW_NEXTVIEW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 49, ID_VIEW_CENTERONSELECTION, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 51, ID_VIEW_CAMSPEED, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 52, ID_VIEW_CUBICCLIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 53, ID_VIEW_CUBICCLIPNEARER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 54, ID_VIEW_CUBICCLIPFARTHER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_view);

	TBBUTTON tb_misc[] = {	// 11
		{ 70, ID_MISC_BUILD, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 71, ID_MISC_BUILDSETTINGS, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_misc);

	TBBUTTON tb_toggle[] = {	// 12: on/off view filters
		{ 72, ID_TOGGLE_HIDETRIGGERS, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 73, ID_TOGGLE_HIDECLIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 69, ID_TOGGLE_HIDEHINT, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 74, ID_TOGGLE_SHOWSKIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// pressed = shown
		{ 75, ID_TOGGLE_HIDEDETAIL, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 50, ID_VIEW_LIGHTPREVIEW, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// pressed = enhanced lighting on
		{ 76, ID_VIEW_GAMEVIEW, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// pressed = game view on
	};
	QEMAKETOOLBARBAND(tb_toggle);

	assert(tb == REBARBANDCOUNT);

	g_hwndRebar = hwndRB;

	for (int i = 0; i < REBARBANDCOUNT; i++)
		SendMessage(g_hwndRebar, RB_SHOWBAND, (WPARAM)i, (LPARAM)TRUE);
	WndMain_RestoreRebarLayout();
	WndMain_PackRebar();
	WndMain_UpdateToggleBand();
}

