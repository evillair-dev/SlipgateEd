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

// our own toolbar host: the bands are laid out here in order, left to right along the top or bottom of the window or
// down its left or right side (Preferences > Display). it's always one row or
// column, and what doesn't fit is scrolled to (wheel, or drag the bar).
// no rebar control, so nothing but this code decides where a band goes
struct hostBand_t {
	int id;			// 0..REBARBANDCOUNT-1, the same as the index in g_hwndToolbar
	HWND tb;
	int width, height;		// lying down
	int widthV, heightV;	// standing up, one button wide
	bool hidden;
	RECT rect;		// where it sits now (host client coordinates), including its grip
};
static std::vector<hostBand_t> s_bands;	// in on-screen order
static const int BAND_GRIP = 12;
static const int BAND_SELSETS = 14;	// the selection sets' box: just an icon, always last, while the toolbar stands up
static bool s_vertical = false;		// how the bands are built now
static int s_scroll = 0, s_scrollMax = 0;	// how far the toolbar is scrolled, and can be (0 = it all fits)
static const char *s_bandNames[REBARBANDCOUNT] = { "File", "Edit", "Panels", "Transform", "Select", "CSG", "Edit Modes", "Entity", "Primitives", "Find/Replace Texture", "View", "Build", "Show / Hide", "Lighting", "Selection Sets: type a name + Enter to save the selection, arrow to pick a set (Shift adds it)" };
static HWND s_bandTips = NULL;	// a tooltip with the band's name over the grip and the gaps (the buttons keep their own)		// the grip strip at the left of each band while unlocked

struct qeBandSave_t {
	long nSize;
	long nCount;
	struct { int id; int hidden; } bands[REBARBANDCOUNT];
};

static int s_iconPercent = 100;	// what the toolbars were actually built with

static void WndMain_ClearHotIcons();

static void WndMain_NotifyHeight()
{
	NMHDR nm = { g_hwndRebar, ID_REBAR, RBN_HEIGHTCHANGE };	// the main window re-docks its panels
	SendMessage(g_hwndMain, WM_NOTIFY, ID_REBAR, (LPARAM)&nm);
}

int WndMain_ToolbarPos()
{
	const int pos = g_cfgUI.ToolbarPos;
	return pos >= TOOLBAR_TOP && pos <= TOOLBAR_RIGHT ? pos : TOOLBAR_TOP;
}

// the strip a band is dragged by: at its left, or at its top while the toolbar stands up
static RECT WndMain_BandGrip(const hostBand_t &b)
{
	RECT r = b.rect;
	if (!s_vertical)
		r.right = r.left + BAND_GRIP;
	else if (b.id == BAND_SELSETS)
		r.bottom = r.top;	// stays at the end
	else
		r.bottom = r.top + BAND_GRIP;
	return r;
}

/*
==============
WndMain_StandBand

one button per row while the toolbar is on the left or right, all in one row otherwise.
the line breaks are part of the buttons, so they are put in again with (or without) them
==============
*/
static void WndMain_StandBand(hostBand_t &b, bool vertical)
{
	if (b.id == BAND_SELSETS)
	{
		SelSets::SetCompact(vertical);
		return;
	}
	const int count = (int)SendMessage(b.tb, TB_BUTTONCOUNT, 0, 0);
	const LRESULT size = SendMessage(b.tb, TB_GETBUTTONSIZE, 0, 0);
	std::vector<TBBUTTON> buttons(count);
	for (int i = 0; i < count; i++)
		SendMessage(b.tb, TB_GETBUTTON, (WPARAM)i, (LPARAM)&buttons[i]);
	for (int i = 0; i < count; i++)
	{	// a separator ends the row of the button before it, its own size is the gap
		const bool sepNext = i + 1 < count && (buttons[i + 1].fsStyle & TBSTYLE_SEP);
		if (vertical && !sepNext)
			buttons[i].fsState |= TBSTATE_WRAP;
		else
			buttons[i].fsState &= ~TBSTATE_WRAP;
	}
	SendMessage(b.tb, WM_SETREDRAW, FALSE, 0);
	for (int i = count - 1; i >= 0; i--)
		SendMessage(b.tb, TB_DELETEBUTTON, (WPARAM)i, 0);
	SendMessage(b.tb, TB_ADDBUTTONS, (WPARAM)count, (LPARAM)buttons.data());
	SendMessage(b.tb, TB_SETBUTTONSIZE, 0, size);
	SendMessage(b.tb, WM_SETREDRAW, TRUE, 0);
	if (vertical)
	{
		RECT last = {};
		SendMessage(b.tb, TB_GETITEMRECT, (WPARAM)(count - 1), (LPARAM)&last);
		b.widthV = LOWORD(size);
		b.heightV = last.bottom;
	}
}

static void WndMain_SetBandTip(const hostBand_t &b)
{
	if (!s_bandTips)
		return;
	TOOLINFOA ti = { sizeof(ti) };
	ti.hwnd = g_hwndRebar;
	ti.uId = (UINT_PTR)b.id;
	ti.rect = b.rect;
	SendMessageA(s_bandTips, TTM_NEWTOOLRECT, 0, (LPARAM)&ti);
}

/*
==============
WndMain_PackRebar

lays every visible band out in its order, along the side of the window the toolbar is on, aligned as in
the preferences. when they're too long to fit it keeps the place it was scrolled to
==============
*/
void WndMain_PackRebar()
{
	if (!g_hwndRebar)
		return;
	RECT room;
	GetClientRect(g_hwndMain, &room);
	room.bottom -= WndMain_StatusHeight();
	if (room.right <= 0 || room.bottom <= 0)
		return;
	const int pos = WndMain_ToolbarPos();
	const bool vertical = pos == TOOLBAR_LEFT || pos == TOOLBAR_RIGHT;
	if (vertical != s_vertical)
	{
		s_vertical = vertical;
		for (hostBand_t &b : s_bands)
			WndMain_StandBand(b, vertical);
	}

	std::vector<hostBand_t*> shown;
	for (hostBand_t &b : s_bands)
	{
		if (!b.hidden)
			shown.push_back(&b);
		else
		{
			ShowWindow(b.tb, SW_HIDE);
			SetRectEmpty(&b.rect);
			WndMain_SetBandTip(b);
		}
	}
	if (vertical)
		std::stable_partition(shown.begin(), shown.end(), [](const hostBand_t *b) { return b->id != BAND_SELSETS; });

	// "along" runs with the toolbar, "across" is its thickness
	const int length = vertical ? room.bottom : room.right;
	const int across = vertical ? 1 : 0;
	int along = 0, thick = 0;
	for (hostBand_t *band : shown)
	{
		hostBand_t &b = *band;
		const int grip = vertical && b.id == BAND_SELSETS ? 0 : BAND_GRIP;	// every band has its grip: drag it there to reorder
		const int need = grip + (vertical ? b.heightV : b.width), deep = vertical ? b.widthV : b.height;
		b.rect = vertical ? RECT{ across, along, across + deep, along + need } : RECT{ along, across, along + need, across + deep };
		along += need;
		thick = (std::max)(thick, deep);
	}
	const int space = (std::max)(0, length - along);
	s_scrollMax = (std::max)(0, along - length);
	s_scroll = (std::min)(s_scroll, s_scrollMax);
	const int shift = (g_cfgUI.ToolbarAlign == 0 ? 0 : g_cfgUI.ToolbarAlign == 2 ? space : space / 2) - s_scroll;
	for (hostBand_t *b : shown)
		OffsetRect(&b->rect, vertical ? 0 : shift, vertical ? shift : 0);
	for (hostBand_t *b : shown)
	{
		WndMain_SetBandTip(*b);
		const RECT g = WndMain_BandGrip(*b);
		const int x = vertical ? b->rect.left : g.right, y = vertical ? g.bottom : b->rect.top;
		SetWindowPos(b->tb, NULL, x, y, b->rect.right - x, b->rect.bottom - y, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}

	const int total = across + thick + (vertical ? 1 : 2);
	RECT to = room;
	switch (pos)
	{
	case TOOLBAR_TOP:		to.bottom = total; break;
	case TOOLBAR_BOTTOM:	to.top = to.bottom - total; break;
	case TOOLBAR_LEFT:		to.right = total; break;
	case TOOLBAR_RIGHT:		to.left = to.right - total; break;
	}
	SetWindowPos(g_hwndRebar, NULL, to.left, to.top, to.right - to.left, to.bottom - to.top, SWP_NOZORDER | SWP_NOACTIVATE);
	static int s_total = -1, s_pos = -1;
	if (s_total != total || s_pos != pos)
	{
		s_total = total;
		s_pos = pos;
		WndMain_NotifyHeight();
	}
	WndMain_ClearHotIcons();
	WndMain_RedrawRebar();
}

void WndMain_RedrawRebar()
{
	if (g_hwndRebar)
		RedrawWindow(g_hwndRebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

// the bands moved under the mouse: an icon that isn't under it any more doesn't stay lit
static void WndMain_ClearHotIcons()
{
	POINT pt;
	GetCursorPos(&pt);
	const HWND under = WindowFromPoint(pt);
	for (const hostBand_t &b : s_bands)
		if (b.id != BAND_SELSETS && b.tb != under)
			SendMessage(b.tb, TB_SETHOTITEM, (WPARAM)-1, 0);
}

// scrolls a toolbar that doesn't fit on its side
static void WndMain_ScrollToolbar(int by)
{
	const int to = (std::max)(0, (std::min)(s_scroll + by, s_scrollMax));
	if (s_scroll == to)
		return;
	const int dx = s_vertical ? 0 : s_scroll - to, dy = s_vertical ? s_scroll - to : 0;
	s_scroll = to;
	for (hostBand_t &b : s_bands)
		if (!b.hidden)
		{
			OffsetRect(&b.rect, dx, dy);
			WndMain_SetBandTip(b);
		}
	ScrollWindowEx(g_hwndRebar, dx, dy, NULL, NULL, NULL, NULL, SW_SCROLLCHILDREN | SW_INVALIDATE | SW_ERASE);
	WndMain_ClearHotIcons();
	RedrawWindow(g_hwndRebar, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
}

// the wheel over the toolbar is its own while it has something to scroll to
bool WndMain_ToolbarTakesWheel(HWND under)
{
	return s_scrollMax > 0 && g_hwndRebar && (under == g_hwndRebar || IsChild(g_hwndRebar, under));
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
		if (b.id == BAND_SELSETS)	// Selection Sets: right after Select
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

// right click on a band's grip or its gaps: hide that band (Window > Tool Bar brings it back)
static void WndMain_ToolbarContextMenu(POINT pt)
{
	POINT client = pt;
	ScreenToClient(g_hwndRebar, &client);
	int id = -1;
	for (const hostBand_t &b : s_bands)
		if (!b.hidden && PtInRect(&b.rect, client))
			id = b.id;
	if (id < 0)
		return;
	const std::string text = std::string("Hide ") + (id == BAND_SELSETS ? "Selection Sets" : s_bandNames[id]) + " Bar";
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, MF_STRING, 1, text.c_str());
	int pick = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwndMain, NULL);
	DestroyMenu(menu);
	if (pick == 1)
	{
		WndMain_ToggleToolbarBand(id);
		WndMain_SaveRebarPositions();
	}
}

// ---- moving a toolbar that doesn't fit by hand: drag the gaps or the icons, or the middle button anywhere ----
static bool s_panning = false;
static int s_panAt = 0;			// where the mouse was last (screen)
static int s_pressAt = 0;		// where the left button went down on an icon
static bool s_pressed = false;
static int s_pressCmd = 0;		// that icon, and its state before the click
static LRESULT s_pressState = 0;
static const int PAN_START = 6;	// this far with the button down is a drag, not a click

// the mouse along the toolbar (screen)
static int WndMain_MouseAlong()
{
	POINT pt;
	GetCursorPos(&pt);
	return s_vertical ? pt.y : pt.x;
}

static HCURSOR WndMain_PanCursor()
{
	return LoadCursor(NULL, s_vertical ? IDC_SIZENS : IDC_SIZEWE);
}

static bool WndMain_StartPan()
{
	if (!s_scrollMax)
		return false;
	s_panAt = WndMain_MouseAlong();
	SetCapture(g_hwndRebar);
	s_panning = true;
	SetCursor(WndMain_PanCursor());
	return true;
}

// ---- the drag: grab a band, a bar shows where it lands, nothing moves until the button is let go ----
static int s_dragBand = -1;		// index in s_bands of the band being carried
static int s_dropTarget = -1;	// index in s_bands of the band it would land beside
static bool s_dropAfter = false;
static const UINT_PTR DRAG_TIMER = 1;	// scrolls the toolbar while a band is held near its end

static void WndMain_DropSpot(POINT pt)
{
	int best = -1, bestDist = 1 << 30;
	for (int i = 0; i < (int)s_bands.size(); i++)
	{
		const hostBand_t &b = s_bands[i];
		if (b.hidden || i == s_dragBand || (s_vertical && b.id == BAND_SELSETS))
			continue;
		const RECT &r = b.rect;
		const int dy = pt.y < r.top ? r.top - pt.y : (pt.y >= r.bottom ? pt.y - r.bottom + 1 : 0);
		const int dx = pt.x < r.left ? r.left - pt.x : (pt.x >= r.right ? pt.x - r.right + 1 : 0);
		const int dist = s_vertical ? dx * 10000 + dy : dy * 10000 + dx;	// the row or column under the mouse first
		if (dist < bestDist)
		{
			bestDist = dist;
			best = i;
			s_dropAfter = s_vertical ? pt.y > (r.top + r.bottom) / 2 : pt.x > (r.left + r.right) / 2;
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
		const RECT r = WndMain_BandGrip(b);
		const int end = s_vertical ? r.right : r.bottom;
		if (IsRectEmpty(&r))
			continue;
		for (int at = (s_vertical ? r.left : r.top) + 4; at + 2 <= end - 4; at += 4)
			for (int c = 0; c < 2; c++)
			{
				const int x = s_vertical ? at : r.left + 3 + c * 3, y = s_vertical ? r.top + 4 + c * 3 : at;
				RECT dot = { x, y, x + 2, y + 2 };
				Theme::Fill(dc, dot, i == s_dragBand ? Theme::Accent : RGB(160, 160, 160));
			}
	}
	if (s_dragBand >= 0 && s_dropTarget >= 0 && s_dropTarget < (int)s_bands.size())
	{
		const RECT &r = s_bands[s_dropTarget].rect;
		RECT bar = s_vertical ? (s_dropAfter ? RECT{ r.left, r.bottom - 3, r.right, r.bottom + 1 } : RECT{ r.left, r.top - 1, r.right, r.top + 3 })
			: s_dropAfter ? RECT{ r.right - 3, r.top, r.right + 1, r.bottom } : RECT{ r.left - 1, r.top, r.left + 3, r.bottom };
		Theme::Fill(dc, bar, Theme::Accent);
	}
}

// the toolbar moves under a band being carried: where it lands moves with it
static void WndMain_ScrollDrag(int by)
{
	const int old = s_scroll;
	WndMain_ScrollToolbar(by);
	if (old == s_scroll)
		return;
	POINT pt;
	GetCursorPos(&pt);
	ScreenToClient(g_hwndRebar, &pt);
	WndMain_DropSpot(pt);
	WndMain_RedrawRebar();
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
	case WM_MOUSEWHEEL:
	{
		static int carry = 0;	// fine-grained wheels send less than a notch at a time
		carry += GET_WHEEL_DELTA_WPARAM(wParam) * 60;	// two icons a notch
		const int by = carry / WHEEL_DELTA;
		carry -= by * WHEEL_DELTA;
		if (s_dragBand >= 0)
			WndMain_ScrollDrag(-by);
		else
			WndMain_ScrollToolbar(-by);
		return 0;
	}
	case WM_TIMER:
		if (wParam == DRAG_TIMER)
		{
			if (s_dragBand < 0)
			{
				KillTimer(wnd, DRAG_TIMER);
				return 0;
			}
			POINT pt;
			RECT area;
			GetCursorPos(&pt);
			ScreenToClient(wnd, &pt);
			GetClientRect(wnd, &area);
			const int at = s_vertical ? pt.y : pt.x, end = s_vertical ? area.bottom : area.right;
			if (at < 16)
				WndMain_ScrollDrag(-8);
			else if (at >= end - 16)
				WndMain_ScrollDrag(8);
			return 0;
		}
		break;
	case WM_MBUTTONDOWN:
		if (s_dragBand < 0 && WndMain_StartPan())
			return 0;
		break;
	case WM_LBUTTONDOWN:
		{
			const POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			for (int i = 0; i < (int)s_bands.size(); i++)
			{
				const RECT grip = WndMain_BandGrip(s_bands[i]);
				if (!s_bands[i].hidden && PtInRect(&grip, pt))	// the grip only
				{
					s_dragBand = i;
					s_dropTarget = -1;
					SetCapture(wnd);
					if (s_scrollMax)
						SetTimer(wnd, DRAG_TIMER, 30, NULL);
					WndMain_RedrawRebar();
					return 0;
				}
			}
			if (WndMain_StartPan())
				return 0;
		}
		break;
	case WM_SETCURSOR:	// a move cursor over the grips
		if (LOWORD(lParam) == HTCLIENT && s_dragBand < 0)
		{
			POINT pt;
			GetCursorPos(&pt);
			ScreenToClient(wnd, &pt);
			for (const hostBand_t &b : s_bands)
			{
				const RECT grip = WndMain_BandGrip(b);
				if (!b.hidden && PtInRect(&grip, pt))
				{
					SetCursor(LoadCursor(NULL, IDC_SIZEALL));
					return TRUE;
				}
			}
		}
		break;
	case WM_MOUSEMOVE:
		if (s_panning)
		{
			if (!(wParam & (MK_LBUTTON | MK_MBUTTON)))
			{	// let go somewhere unseen
				ReleaseCapture();
				return 0;
			}
			const int at = WndMain_MouseAlong();
			WndMain_ScrollToolbar(s_panAt - at);
			s_panAt = at;
			SetCursor(WndMain_PanCursor());
			return 0;
		}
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
	case WM_MBUTTONUP:
		if (s_panning)
		{
			ReleaseCapture();
			return 0;
		}
		break;
	case WM_LBUTTONUP:
		if (s_panning)
		{
			ReleaseCapture();
			return 0;
		}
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
		s_panning = false;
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
over each instead (across the gap between two buttons while the toolbar stands up)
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
	if (msg == WM_MBUTTONDOWN && WndMain_StartPan())
		return 0;
	if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
	{
		POINT pt = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if ((int)SendMessage(wnd, TB_HITTEST, 0, (LPARAM)&pt) < 0)
		{	// between the icons
			if (WndMain_StartPan())
				return 0;
		}
		else if (s_scrollMax)
		{
			TBBUTTON b = {};
			SendMessage(wnd, TB_GETBUTTON, (WPARAM)SendMessage(wnd, TB_HITTEST, 0, (LPARAM)&pt), (LPARAM)&b);
			s_pressCmd = b.idCommand;
			s_pressState = SendMessage(wnd, TB_GETSTATE, (WPARAM)s_pressCmd, 0);
			s_pressAt = WndMain_MouseAlong();
			s_pressed = true;
		}
	}
	if (msg == WM_LBUTTONUP || (msg == WM_MOUSEMOVE && !(wParam & MK_LBUTTON)))
		s_pressed = false;
	if (msg == WM_MOUSEMOVE && s_pressed)
	{
		if (abs(WndMain_MouseAlong() - s_pressAt) >= PAN_START)
		{	// moving the toolbar, not a click: the icon is let go outside of it, which does nothing
			s_pressed = false;
			DefSubclassProc(wnd, WM_LBUTTONUP, 0, MAKELPARAM(-100, -100));
			SendMessage(wnd, TB_SETSTATE, (WPARAM)s_pressCmd, MAKELPARAM(s_pressState & ~TBSTATE_PRESSED, 0));	// an on/off icon can come out flipped
			WndMain_StartPan();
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
			if (s_vertical)
			{
				RECT above, below;
				if (!SendMessage(wnd, TB_GETITEMRECT, (WPARAM)(i - 1), (LPARAM)&above) || !SendMessage(wnd, TB_GETITEMRECT, (WPARAM)(i + 1), (LPARAM)&below))
					continue;
				GetClientRect(wnd, &r);
				r.top = above.bottom;
				r.bottom = below.top;
				Theme::Fill(dc, r, Theme::Panel);
				const int y = (r.top + r.bottom) / 2;
				RECT line = { r.left + 3, y, r.right - 3, y + 1 };
				Theme::Fill(dc, line, Theme::Edge);
				continue;
			}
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
		band.height = band.heightV = s_bands.empty() ? 30 : s_bands[0].height;
		band.widthV = s_bands.empty() ? 31 : LOWORD(SendMessage(s_bands[0].tb, TB_GETBUTTONSIZE, 0, 0));
		band.tb = SelSets::CreateBox(hwndRB, hInst, band.widthV, band.height, band.width);
		g_hwndToolbar[band.id] = band.tb;
		s_bands.push_back(band);
	}

	assert(tb == REBARBANDCOUNT);

	std::stable_sort(s_bands.begin(), s_bands.end(), [](const hostBand_t &x, const hostBand_t &y) { return WndMain_DefaultRank(x.id) < WndMain_DefaultRank(y.id); });
	WndMain_RestoreBandLayout();
	WndMain_PackRebar();
	WndMain_UpdateToggleBand();
}
