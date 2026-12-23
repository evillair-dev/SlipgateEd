//==============================
//	WndMain_Toolbar.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "Log.h"
#include "WndMain.h"
#include "SelSets.h"

/*
===============================================================

	TOOLBAR

===============================================================
*/

HWND g_hwndToolbar[REBARBANDCOUNT];
HWND g_hwndRebar;


const char qe_bandRegKey[] = "QEBandLayout";	// the order and hidden bands (the old rebar layout key is no longer read)

// our own toolbar host: the bands are laid out here, left to right in order, wrapping when a row is full.
// no rebar control, so nothing but this code decides where a band goes
struct hostBand_t {
	int id;			// 0..REBARBANDCOUNT-1, the same as the index in g_hwndToolbar
	HWND tb;
	int width, height;
	bool hidden;
	RECT rect;		// where it sits now (host client coordinates), including its grip when unlocked
};
static std::vector<hostBand_t> s_bands;	// in on-screen order
static const int BAND_GRIP = 12;
static const char *s_bandNames[REBARBANDCOUNT] = { "File", "Edit", "Panels", "Transform", "Select", "CSG", "Edit Modes", "Entity", "Primitives", "Find/Replace Texture", "View", "Build", "Show / Hide", "Lighting", "Selection Sets: type a name + Enter to save the selection, arrow to pick a set (Shift adds it)" };
static HWND s_bandTips = NULL;	// a tooltip with the band's name over the grip and the gaps (the buttons keep their own)		// the grip strip at the left of each band while unlocked

struct qeBandSave_t {
	long nSize;
	long nCount;
	struct { int id; int hidden; } bands[REBARBANDCOUNT];
};

static int s_iconPercent = 100;	// what the toolbars were actually built with

// space left after each toolbar's buttons, so the groups read apart
static int WndMain_ToolbarGap() { return 0; }	// none now: the grips set the groups apart

static void WndMain_NotifyHeight()
{
	NMHDR nm = { g_hwndRebar, ID_REBAR, RBN_HEIGHTCHANGE };	// the main window re-docks its panels
	SendMessage(g_hwndMain, WM_NOTIFY, ID_REBAR, (LPARAM)&nm);
}

// shifts the visible bands in [from, to) right so their row sits left, centered or right (Toolbar Align); rowEnd is where the row's last gap ends
static void WndMain_CenterRow(size_t from, size_t to, int rowEnd, int width)
{
	const int room = (std::max)(0, width - (rowEnd - WndMain_ToolbarGap()));
	const int shift = g_cfgUI.ToolbarAlign == 0 ? 0 : g_cfgUI.ToolbarAlign == 2 ? room : room / 2;	// Preferences > Display: left, center, right
	for (size_t i = from; i < to; i++)
		if (!s_bands[i].hidden)
			OffsetRect(&s_bands[i].rect, shift, 0);
}

/*
==============
WndMain_PackRebar

lays every visible band out in its order and sizes the host to the rows, each row centered
==============
*/
void WndMain_PackRebar()
{
	if (!g_hwndRebar)
		return;
	RECT rc;
	GetClientRect(g_hwndRebar, &rc);
	const int width = rc.right - rc.left;
	if (width <= 0)
		return;
	const int grip = BAND_GRIP;	// every band has its grip: drag it there to reorder
	int x = 0, y = 0, rowH = 0;
	size_t rowStart = 0;
	for (hostBand_t &b : s_bands)
	{
		if (b.hidden)
		{
			ShowWindow(b.tb, SW_HIDE);
			SetRectEmpty(&b.rect);
			if (s_bandTips)
			{
				TOOLINFOA ti = { sizeof(ti) };
				ti.hwnd = g_hwndRebar;
				ti.uId = (UINT_PTR)b.id;
				SetRectEmpty(&ti.rect);
				SendMessageA(s_bandTips, TTM_NEWTOOLRECT, 0, (LPARAM)&ti);
			}
			continue;
		}
		const int w = grip + b.width, need = w + WndMain_ToolbarGap();
		if (x > 0 && x + need > width)
		{
			WndMain_CenterRow(rowStart, &b - s_bands.data(), x, width);
			rowStart = &b - s_bands.data();
			y += rowH;
			x = 0;
			rowH = 0;
		}
		b.rect = { x, y, x + w, y + b.height };
		x += need;
		rowH = (std::max)(rowH, b.height);
	}
	WndMain_CenterRow(rowStart, s_bands.size(), x, width);
	for (hostBand_t &b : s_bands)
	{
		if (b.hidden)
			continue;
		if (s_bandTips)
		{
			TOOLINFOA ti = { sizeof(ti) };
			ti.hwnd = g_hwndRebar;
			ti.uId = (UINT_PTR)b.id;
			ti.rect = b.rect;
			ti.rect.right += WndMain_ToolbarGap();
			SendMessageA(s_bandTips, TTM_NEWTOOLRECT, 0, (LPARAM)&ti);
		}
		SetWindowPos(b.tb, NULL, b.rect.left + grip, b.rect.top, b.width, b.height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
	const int total = y + rowH + 2;
	RECT wr;
	GetWindowRect(g_hwndRebar, &wr);
	if (wr.bottom - wr.top != total)
	{
		SetWindowPos(g_hwndRebar, NULL, 0, 0, width, total, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
		WndMain_NotifyHeight();
	}
	WndMain_RedrawRebar();
}

void WndMain_RedrawRebar()
{
	if (g_hwndRebar)
		RedrawWindow(g_hwndRebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static void WndMain_RestoreBandLayout()
{
	qeBandSave_t save;
	long l = sizeof(save);
	if (!Sys_RegistryLoadInfo(qe_bandRegKey, &save, &l) || save.nSize != l || save.nCount < 1 || save.nCount > REBARBANDCOUNT)
		return;
	std::vector<hostBand_t> ordered;
	std::vector<bool> used(REBARBANDCOUNT, false);
	for (int i = 0; i < save.nCount; i++)
	{
		const int id = save.bands[i].id;
		if (id < 0 || id >= REBARBANDCOUNT || used[id])
			continue;
		for (const hostBand_t &b : s_bands)
			if (b.id == id)
			{
				ordered.push_back(b);
				ordered.back().hidden = save.bands[i].hidden != 0;
				used[id] = true;
			}
	}
	for (const hostBand_t &b : s_bands)	// bands added since it was saved go at the end
	{
		if (used[b.id])
			continue;
		auto at = ordered.end();
		if (b.id == 14)	// Selection Sets: right after Select
			for (auto it = ordered.begin(); it != ordered.end(); ++it)
				if (it->id == 4)
				{
					at = it + 1;
					break;
				}
		ordered.insert(at, b);
	}
	s_bands = ordered;
}

void WndMain_SaveRebarPositions()
{
	qeBandSave_t save = {};
	save.nSize = sizeof(save);
	save.nCount = (long)s_bands.size();
	for (size_t i = 0; i < s_bands.size() && i < REBARBANDCOUNT; i++)
	{
		save.bands[i].id = s_bands[i].id;
		save.bands[i].hidden = s_bands[i].hidden ? 1 : 0;
	}
	Sys_RegistrySaveInfo(qe_bandRegKey, &save, sizeof(save));
}

// show or hide one band (View > Tool Bar)
void WndMain_ToggleToolbarBand(int id)
{
	for (hostBand_t &b : s_bands)
		if (b.id == id)
			b.hidden = !b.hidden;
	WndMain_PackRebar();
}

// the order the bands start in (and Reset Toolbar Order goes back to): Flip/Rotate, Select, then the daily group in the middle
// (Find/Replace Texture, Panels, Show/Hide, Build, Lighting, View), then Edit Modes. File, Edit, CSG, Entity and Primitives are no longer built
static int WndMain_DefaultRank(int id)
{
	static const int order[REBARBANDCOUNT] = { 3, 4, 14, 9, 2, 12, 11, 13, 10, 6, 0, 1, 5, 7, 8 };
	for (int i = 0; i < REBARBANDCOUNT; i++)
		if (order[i] == id)
			return i;
	return id;
}

// back to the starting order, all shown
void WndMain_ResetToolbarOrder()
{
	std::stable_sort(s_bands.begin(), s_bands.end(), [](const hostBand_t &a, const hostBand_t &b) { return WndMain_DefaultRank(a.id) < WndMain_DefaultRank(b.id); });
	for (hostBand_t &b : s_bands)
		b.hidden = false;
	WndMain_PackRebar();
}

// right click on the empty part of the toolbars: a small menu of its own
static void WndMain_ToolbarContextMenu(POINT pt)
{
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, MF_STRING, 2, "Reset Toolbar Order");
	int pick = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwndMain, NULL);
	DestroyMenu(menu);
	if (pick == 2)
		WndMain_ResetToolbarOrder();
}

// ---- the drag: grab a band, a bar shows where it lands, nothing moves until the button is let go ----
static int s_dragBand = -1;		// index in s_bands of the band being carried
static int s_dropTarget = -1;	// index in s_bands of the band it would land beside
static bool s_dropAfter = false;

static void WndMain_DropSpot(POINT pt)
{
	int best = -1, bestDist = 1 << 30;
	for (int i = 0; i < (int)s_bands.size(); i++)
	{
		const hostBand_t &b = s_bands[i];
		if (b.hidden || i == s_dragBand)
			continue;
		const RECT &r = b.rect;
		const int dy = pt.y < r.top ? r.top - pt.y : (pt.y >= r.bottom ? pt.y - r.bottom + 1 : 0);
		const int dx = pt.x < r.left ? r.left - pt.x : (pt.x >= r.right ? pt.x - r.right + 1 : 0);
		if (dy * 1000 + dx < bestDist)
		{
			bestDist = dy * 1000 + dx;
			best = i;
			s_dropAfter = pt.x > (r.left + r.right) / 2;
		}
	}
	s_dropTarget = best;
}

static void WndMain_DrawBandOverlay(HWND wnd, HDC dc)
{
	for (int i = 0; i < (int)s_bands.size(); i++)
	{
		const hostBand_t &b = s_bands[i];
		if (b.hidden)
			continue;
		const RECT &r = b.rect;
		for (int y = r.top + 4; y + 2 <= r.bottom - 4; y += 4)
			for (int c = 0; c < 2; c++)
			{
				RECT dot = { r.left + 3 + c * 3, y, r.left + 5 + c * 3, y + 2 };
				Theme::Fill(dc, dot, i == s_dragBand ? Theme::Accent : RGB(160, 160, 160));
			}
	}
	if (s_dragBand >= 0 && s_dropTarget >= 0 && s_dropTarget < (int)s_bands.size())
	{
		const RECT &r = s_bands[s_dropTarget].rect;
		RECT bar = s_dropAfter ? RECT{ r.right - 3, r.top, r.right + 1, r.bottom } : RECT{ r.left - 1, r.top, r.left + 3, r.bottom };
		Theme::Fill(dc, bar, Theme::Accent);
	}
}

static LRESULT CALLBACK WndMain_HostProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if (s_bandTips && (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP))
	{
		MSG relay = { wnd, msg, wParam, lParam };
		SendMessageA(s_bandTips, TTM_RELAYEVENT, 0, (LPARAM)&relay);
	}
	switch (msg)
	{
	case WM_COMMAND:	// the toolbars' buttons: the main window handles them
		return SendMessage(g_hwndMain, msg, wParam, lParam);
	case WM_NOTIFY:
		if (((NMHDR*)lParam)->code == NM_CUSTOMDRAW)
			break;	// drawn by the theme
		return SendMessage(g_hwndMain, msg, wParam, lParam);	// tooltips, hot items
	case WM_PAINT:
	{
		LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
		HDC dc = GetDC(wnd);
		WndMain_DrawBandOverlay(wnd, dc);
		ReleaseDC(wnd, dc);
		return r;
	}
	case WM_LBUTTONDOWN:
		{
			const POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			for (int i = 0; i < (int)s_bands.size(); i++)
				if (!s_bands[i].hidden && PtInRect(&s_bands[i].rect, pt) && pt.x < s_bands[i].rect.left + BAND_GRIP)	// the grip only
				{
					s_dragBand = i;
					s_dropTarget = -1;
					SetCapture(wnd);
					WndMain_RedrawRebar();
					return 0;
				}
		}
		break;
	case WM_SETCURSOR:	// a move cursor over the grips
		if (LOWORD(lParam) == HTCLIENT && s_dragBand < 0)
		{
			POINT pt;
			GetCursorPos(&pt);
			ScreenToClient(wnd, &pt);
			for (const hostBand_t &b : s_bands)
				if (!b.hidden && PtInRect(&b.rect, pt) && pt.x < b.rect.left + BAND_GRIP)
				{
					SetCursor(LoadCursor(NULL, IDC_SIZEALL));
					return TRUE;
				}
		}
		break;
	case WM_MOUSEMOVE:
		if (s_dragBand >= 0)
		{
			if (!(wParam & MK_LBUTTON))
			{	// let go somewhere unseen: drop the drag
				s_dragBand = s_dropTarget = -1;
				ReleaseCapture();
				WndMain_RedrawRebar();
				return 0;
			}
			const int old = s_dropTarget;
			const bool oldAfter = s_dropAfter;
			WndMain_DropSpot({ (short)LOWORD(lParam), (short)HIWORD(lParam) });
			if (old != s_dropTarget || oldAfter != s_dropAfter)
				WndMain_RedrawRebar();
			SetCursor(LoadCursor(NULL, IDC_SIZEALL));
			return 0;
		}
		break;
	case WM_LBUTTONUP:
		if (s_dragBand >= 0)
		{
			const int from = s_dragBand, to = s_dropTarget;
			const bool after = s_dropAfter;
			s_dragBand = s_dropTarget = -1;
			ReleaseCapture();
			if (to >= 0 && to < (int)s_bands.size() && to != from)
			{
				hostBand_t moving = s_bands[from];
				const int targetId = s_bands[to].id;
				s_bands.erase(s_bands.begin() + from);
				int at = 0;
				for (int i = 0; i < (int)s_bands.size(); i++)
					if (s_bands[i].id == targetId)
						at = after ? i + 1 : i;
				s_bands.insert(s_bands.begin() + at, moving);
				WndMain_SaveRebarPositions();
			}
			WndMain_PackRebar();
			return 0;
		}
		break;
	case WM_CAPTURECHANGED:
		if (s_dragBand >= 0)
		{
			s_dragBand = s_dropTarget = -1;
			WndMain_RedrawRebar();
		}
		break;
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE && s_dragBand >= 0)
		{
			s_dragBand = s_dropTarget = -1;
			ReleaseCapture();
			WndMain_RedrawRebar();
			return 0;
		}
		break;
	}
	return DefSubclassProc(wnd, msg, wParam, lParam);
}


// a right click on a filter icon runs its Convert To command: the icon's texture on the selection, or
// func_detail for the detail icon (Ctrl+Shift = func_group, that icon only). 0 for every other button
static int WndMain_FilterIconCommand(HWND wnd, int index)
{
	TBBUTTON b = {};
	if (index < 0 || !SendMessage(wnd, TB_GETBUTTON, (WPARAM)index, (LPARAM)&b))
		return 0;
	const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
	if (b.idCommand == ID_TOGGLE_HIDEDETAIL)
		return ctrl && shift ? ID_CONVERT_GROUP : ID_CONVERT_DETAIL;
	if (ctrl)
		return 0;
	switch (b.idCommand)
	{
	case ID_TOGGLE_HIDETRIGGERS:	return ID_CONVERT_TRIGGER;
	case ID_TOGGLE_HIDECLIP:		return ID_CONVERT_CLIP;
	case ID_TOGGLE_HIDEHINT:		return ID_CONVERT_HINT;
	case ID_TOGGLE_SHOWSKIP:		return ID_CONVERT_SKIP;
	}
	return 0;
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
	static int s_rightDown = -1;	// the button the right mouse button went down on
	if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK)
	{
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		s_rightDown = (int)SendMessage(wnd, TB_HITTEST, 0, (LPARAM)&pt);
	}
	if (msg == WM_RBUTTONUP)
	{
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		const int hit = (int)SendMessage(wnd, TB_HITTEST, 0, (LPARAM)&pt), down = s_rightDown;
		s_rightDown = -1;
		if (hit >= 0 && hit == down)
			if (int cmd = WndMain_FilterIconCommand(wnd, hit))
			{
				SendMessage(g_hwndMain, WM_COMMAND, cmd, 0);
				return 0;
			}
	}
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


static HIMAGELIST WndMain_ToolbarImages(HINSTANCE hInst, int iconSize, bool dimmed)
{
	return Theme::ToolbarIcons(hInst, IDR_TOOLBAR2, iconSize, IDB_TOOLBAR48, dimmed);
}

/*
==============
WndMain_CreateToolBar
==============
*/
HWND WndMain_CreateToolBar(HWND hWnd, HINSTANCE hInst, int nIndex, TBBUTTON* tbbuttons, int nButtons)
{
	HWND			hwndTB;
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
	static HIMAGELIST icons = WndMain_ToolbarImages(hInst, iconSize, false);
	SendMessage(hwndTB, TB_SETIMAGELIST, 0, (LPARAM)icons);
	static HIMAGELIST dimIcons = WndMain_ToolbarImages(hInst, iconSize, true);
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

	hostBand_t band = {};
	band.id = nIndex;
	band.tb = hwndTB;
	band.width = barSize;
	band.height = HIWORD(dwBtnSize);
	s_bands.push_back(band);
	return hwndTB;
}


/*
==============
WndMain_CreateReBar

(the name is old: this builds the toolbar host and its bands)
==============
*/
void WndMain_CreateReBar(HWND hWnd, HINSTANCE hInst)
{
	static bool registered = false;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = DefWindowProcA;
		wc.hInstance = hInst;
		wc.lpszClassName = "eqdToolbarHost";
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		RegisterClassA(&wc);
		registered = true;
	}
	HWND hwndRB = CreateWindowExA(0, "eqdToolbarHost", NULL, WS_CHILD | WS_CLIPCHILDREN | WS_VISIBLE,
		0, 0, 0, 0, hWnd, (HMENU)ID_REBAR, hInst, NULL);
	if (!hwndRB)
		return;
	g_hwndRebar = hwndRB;
	{
		RECT main;
		GetClientRect(hWnd, &main);
		SetWindowPos(hwndRB, NULL, 0, 0, main.right > 0 ? main.right : 800, 40, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	SetWindowSubclass(hwndRB, Theme::RebarProc, 1, 0);	// background, context menu, button drawing
	SetWindowSubclass(hwndRB, WndMain_HostProc, 2, 0);	// ours, runs first
	Theme::rebarContext = WndMain_ToolbarContextMenu;

	s_bandTips = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwndRB, NULL, hInst, NULL);
	if (s_bandTips)
		for (int i = 0; i < REBARBANDCOUNT; i++)
		{
			TOOLINFOA ti = { sizeof(ti) };
			ti.hwnd = hwndRB;
			ti.uId = (UINT_PTR)i;
			ti.lpszText = (LPSTR)s_bandNames[i];
			SetRectEmpty(&ti.rect);
			SendMessageA(s_bandTips, TTM_ADDTOOLA, 0, (LPARAM)&ti);
		}

	int tb = 0;

#define QEMAKETOOLBARBAND(x)	{ const int bandIndex = tb++; g_hwndToolbar[bandIndex] = WndMain_CreateToolBar(hwndRB, hInst, bandIndex, (x), (sizeof(x)/sizeof(TBBUTTON))); }
// a band that is no longer built keeps its index, so saved layouts, menu ids and g_hwndToolbar[n] stay put (its slot is NULL)
#define QESKIPTOOLBARBAND()	{ g_hwndToolbar[tb++] = NULL; }

	QESKIPTOOLBARBAND();	// 0: File (removed from the toolbar; the commands stay in the menus and shortcuts)

	QESKIPTOOLBARBAND();	// 1: Edit (removed from the toolbar; the commands stay in the menus and shortcuts)

	TBBUTTON tb_window[] = {	// 2
		{ 45, ID_VIEW_CONSOLE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 46, ID_VIEW_ENTITY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 47, ID_VIEW_TEXTURE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 44, ID_TEXTURES_INSPECTOR, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 42, ID_VIEW_LEVEL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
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

	QESKIPTOOLBARBAND();	// 5: CSG (removed from the toolbar; the commands stay in the menus and shortcuts)

	TBBUTTON tb_tools[] = {	// 6: Edit Modes
		{ 55, ID_SELECTION_DRAGVERTICES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 56, ID_SELECTION_DRAGEDGES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 57, ID_SELECTION_DRAGFACES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tools);

	QESKIPTOOLBARBAND();	// 7: Entity (Connect and Ungroup stay in the menus)

	QESKIPTOOLBARBAND();	// 8: Primitives (the 12/24-sided cylinders stay in the Primitive menu)

	TBBUTTON tb_tex[] = {	// 9
		{ 43, ID_TEXTURES_REPLACEALL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tex);

	TBBUTTON tb_view[] = {	// 10
		{ 59, ID_VIEW_FILTER_POPUP, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 49, ID_VIEW_CENTERONSELECTION, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 52, ID_VIEW_CUBICCLIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 53, ID_VIEW_CUBICCLIPNEARER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 54, ID_VIEW_CUBICCLIPFARTHER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_view);

	TBBUTTON tb_misc[] = {	// 11
		{ 70, ID_MISC_BUILD, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 71, ID_MISC_BUILDSETTINGS, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 67, ID_MISC_COMPILEONLY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_misc);

	TBBUTTON tb_toggle[] = {	// 12: on/off view filters
		{ 72, ID_TOGGLE_HIDETRIGGERS, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 73, ID_TOGGLE_HIDECLIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 69, ID_TOGGLE_HIDEHINT, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 74, ID_TOGGLE_SHOWSKIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// pressed = shown
		{ 75, ID_TOGGLE_HIDEDETAIL, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 68, ID_VIEW_GAMEVIEW, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// pressed = game view on (cell 68, the unused water icon, until a real one is drawn)
	};
	QEMAKETOOLBARBAND(tb_toggle);

	TBBUTTON tb_light[] = {	// 13: the two lightings (only one at a time)
		{ 50, ID_VIEW_LIGHTPREVIEW, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// sphere = Enhanced 3D Lighting
		{ 76, ID_VIEW_QUICKLIGHT, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },	// Quake cube = Quick Light (compiled)
	};
	QEMAKETOOLBARBAND(tb_light);

	{	// 14: the selection sets' name box, as tall as the buttons beside it
		hostBand_t band = {};
		band.id = tb++;
		band.height = s_bands.empty() ? 30 : s_bands[0].height;
		band.tb = SelSets::CreateBox(hwndRB, hInst, band.height, band.width);
		g_hwndToolbar[band.id] = band.tb;
		s_bands.push_back(band);
	}

	assert(tb == REBARBANDCOUNT);

	std::stable_sort(s_bands.begin(), s_bands.end(), [](const hostBand_t &x, const hostBand_t &y) { return WndMain_DefaultRank(x.id) < WndMain_DefaultRank(y.id); });
	WndMain_RestoreBandLayout();
	WndMain_PackRebar();
	WndMain_UpdateToggleBand();
}
