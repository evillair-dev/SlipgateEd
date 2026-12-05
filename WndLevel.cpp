//==============================
//	WndLevel.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "select.h"
#include "Layers.h"
#include "WndLevel.h"
#include "Theme.h"

HWND g_hwndLevel;
static HWND g_hwndLevelFloat;
static HWND g_hwndRename;		// the inline rename field, while it's open
static HWND g_hwndRenameOwner;
static int	g_renameIndex = -1;
static int	g_levelSel = 0;		// highlighted row
static int	g_levelScroll = 0;	// pixels scrolled off the top of the list

#define LEVEL_HEAD	26		// "Layers" heading
#define LEVEL_ROW	40
#define LEVEL_BAR	26		// + - up down buttons under the list
#define LEVEL_BTN	26
enum { LBTN_ADD, LBTN_REMOVE, LBTN_UP, LBTN_DOWN, LBTN_COUNT };

static const char *LEVEL_CLASS = "EqdLevelPanel";

/*
========================================================================

LAYOUT

========================================================================
*/

static RECT Level_ListRect(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT r = { c.left, c.top + LEVEL_HEAD, c.right, max((int)c.top + LEVEL_HEAD, (int)c.bottom - LEVEL_BAR) };
	return r;
}

static RECT Level_RowRect(HWND wnd, int i)
{
	RECT l = Level_ListRect(wnd);
	int top = l.top + i * LEVEL_ROW - g_levelScroll;
	RECT r = { l.left, top, l.right, top + LEVEL_ROW };
	return r;
}

static RECT Level_RadioRect(const RECT &row)
{
	int cy = (row.top + row.bottom) / 2;
	RECT r = { row.left + 10, cy - 7, row.left + 24, cy + 7 };
	return r;
}

static RECT Level_EyeRect(const RECT &row)
{
	int cy = (row.top + row.bottom) / 2;
	RECT r = { row.right - 34, cy - 10, row.right - 10, cy + 10 };
	return r;
}

static RECT Level_NameRect(const RECT &row)
{
	RECT r = { row.left + 34, row.top + 3, row.right - 40, row.top + LEVEL_ROW / 2 + 1 };
	return r;
}

static RECT Level_ButtonRect(HWND wnd, int b)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT r = { c.left + 4 + b * LEVEL_BTN, c.bottom - LEVEL_BAR, c.left + 4 + (b + 1) * LEVEL_BTN, c.bottom };
	return r;
}

static int Level_RowAt(HWND wnd, POINT p)
{
	RECT l = Level_ListRect(wnd);
	if (!PtInRect(&l, p))
		return -1;
	int i = (p.y - l.top + g_levelScroll) / LEVEL_ROW;
	return i < (int)Layers::list.size() ? i : -1;
}

static void Level_ClampScroll(HWND wnd)
{
	RECT l = Level_ListRect(wnd);
	int most = max(0, (int)Layers::list.size() * LEVEL_ROW - (int)(l.bottom - l.top));
	g_levelScroll = max(0, min(g_levelScroll, most));
}

static bool Level_ButtonOn(int b)
{
	int n = (int)Layers::list.size();
	switch (b)
	{
	case LBTN_REMOVE:	return g_levelSel > 0;
	case LBTN_UP:		return g_levelSel > 1;
	case LBTN_DOWN:		return g_levelSel > 0 && g_levelSel < n - 1;
	}
	return true;
}

/*
========================================================================

PAINTING

========================================================================
*/

static HFONT Level_BoldFont()
{
	static HFONT bold;
	if (!bold)
	{
		LOGFONT lf;
		GetObject(Theme::UIFont(), sizeof(lf), &lf);
		lf.lfWeight = FW_BOLD;
		bold = CreateFontIndirect(&lf);
	}
	return bold;
}

static void Level_Ellipse(HDC dc, const RECT &r, COLORREF line, COLORREF fill, bool filled)
{
	HPEN pen = CreatePen(PS_SOLID, 1, line);
	HGDIOBJ oldPen = SelectObject(dc, pen);
	HGDIOBJ oldBrush = SelectObject(dc, filled ? Theme::Brush(fill) : GetStockObject(NULL_BRUSH));
	Ellipse(dc, r.left, r.top, r.right, r.bottom);
	SelectObject(dc, oldBrush);
	SelectObject(dc, oldPen);
	DeleteObject(pen);
}

static void Level_DrawEye(HDC dc, const RECT &r, bool open)
{
	COLORREF ink = open ? Theme::Text : RGB(110, 112, 114);
	int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
	HPEN pen = CreatePen(PS_SOLID, 2, ink);
	HGDIOBJ oldPen = SelectObject(dc, pen);
	HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
	// lids: two shallow arcs meeting at the corners
	Arc(dc, cx - 9, cy - 9, cx + 9, cy + 13, cx + 8, cy - 1, cx - 8, cy - 1);
	Arc(dc, cx - 9, cy - 13, cx + 9, cy + 9, cx - 8, cy + 1, cx + 8, cy + 1);
	if (open)
	{
		RECT pupil = { cx - 3, cy - 3, cx + 4, cy + 4 };
		SelectObject(dc, Theme::Brush(ink));
		Ellipse(dc, pupil.left, pupil.top, pupil.right, pupil.bottom);
	}
	else
	{
		MoveToEx(dc, cx - 8, cy + 7, NULL);
		LineTo(dc, cx + 9, cy - 8);
	}
	SelectObject(dc, oldBrush);
	SelectObject(dc, oldPen);
	DeleteObject(pen);
}

static void Level_DrawButton(HDC dc, const RECT &r, int b, bool on)
{
	COLORREF ink = on ? Theme::Text : RGB(110, 112, 114);
	int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
	RECT bar;
	switch (b)
	{
	case LBTN_ADD:
		bar = { cx - 5, cy - 1, cx + 6, cy + 1 }; Theme::Fill(dc, bar, ink);
		bar = { cx - 1, cy - 5, cx + 1, cy + 6 }; Theme::Fill(dc, bar, ink);
		break;
	case LBTN_REMOVE:
		bar = { cx - 5, cy - 1, cx + 6, cy + 1 }; Theme::Fill(dc, bar, ink);
		break;
	default:
	{
		POINT tri[3];
		if (b == LBTN_UP)
		{
			tri[0] = { cx - 5, cy + 3 }; tri[1] = { cx + 5, cy + 3 }; tri[2] = { cx, cy - 3 };
		}
		else
		{
			tri[0] = { cx - 5, cy - 3 }; tri[1] = { cx + 5, cy - 3 }; tri[2] = { cx, cy + 3 };
		}
		HPEN pen = CreatePen(PS_SOLID, 1, ink);
		HGDIOBJ oldPen = SelectObject(dc, pen), oldBrush = SelectObject(dc, Theme::Brush(ink));
		Polygon(dc, tri, 3);
		SelectObject(dc, oldBrush);
		SelectObject(dc, oldPen);
		DeleteObject(pen);
	}
	}
}

static void Level_Paint(HWND wnd, HDC dc)
{
	RECT c;
	GetClientRect(wnd, &c);
	Theme::Fill(dc, c, Theme::Panel);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Level_BoldFont());

	RECT head = { c.left + 10, c.top, c.right, c.top + LEVEL_HEAD };
	SetTextColor(dc, Theme::Text);
	DrawText(dc, "Layers", -1, &head, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

	RECT list = Level_ListRect(wnd);
	Theme::Fill(dc, list, Theme::Field);
	int saved = SaveDC(dc);
	IntersectClipRect(dc, list.left, list.top, list.right, list.bottom);
	for (int i = 0; i < (int)Layers::list.size(); i++)
	{
		const Layers::Layer &l = Layers::list[i];
		RECT row = Level_RowRect(wnd, i);
		if (row.bottom < list.top || row.top > list.bottom)
			continue;
		if (i == g_levelSel)
		{
			Theme::Fill(dc, row, Theme::Button);
			RECT mark = { row.left, row.top, row.left + 3, row.bottom };
			Theme::Fill(dc, mark, Theme::Accent);
		}
		RECT under = { row.left, row.bottom - 1, row.right, row.bottom };
		Theme::Fill(dc, under, Theme::Panel);

		// active layer: filled radio dot
		RECT radio = Level_RadioRect(row);
		bool act = l.id == Layers::active;
		Level_Ellipse(dc, radio, act ? Theme::Accent : RGB(130, 132, 134), 0, false);
		if (act)
		{
			RECT dot = { radio.left + 4, radio.top + 4, radio.right - 4, radio.bottom - 4 };
			Level_Ellipse(dc, dot, Theme::Accent, Theme::Accent, true);
		}

		COLORREF ink = l.hidden ? RGB(130, 132, 134) : Theme::Text;
		RECT name = Level_NameRect(row);
		SelectObject(dc, act ? Level_BoldFont() : Theme::UIFont());
		SetTextColor(dc, ink);
		DrawTextA(dc, l.name.c_str(), -1, &name, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

		int n = Layers::Count(l.id);
		std::string count = std::to_string(n) + (n == 1 ? " object" : " objects");
		RECT sub = { name.left, name.bottom - 2, name.right, row.bottom - 3 };
		SelectObject(dc, Theme::UIFont());
		SetTextColor(dc, RGB(140, 142, 144));
		DrawTextA(dc, count.c_str(), -1, &sub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

		Level_DrawEye(dc, Level_EyeRect(row), !l.hidden);
	}
	RestoreDC(dc, saved);

	RECT bar = { c.left, c.bottom - LEVEL_BAR, c.right, c.bottom };
	Theme::Fill(dc, bar, Theme::Panel);
	RECT line = { bar.left, bar.top, bar.right, bar.top + 1 };
	Theme::Fill(dc, line, Theme::Edge);
	for (int b = 0; b < LBTN_COUNT; b++)
		Level_DrawButton(dc, Level_ButtonRect(wnd, b), b, Level_ButtonOn(b));

	SelectObject(dc, oldFont);
}

/*
========================================================================

RENAMING

an edit field over the layer name: Enter or clicking away keeps it, Esc doesn't

========================================================================
*/

static void Level_EndRename(bool keep)
{
	if (!g_hwndRename)
		return;
	HWND edit = g_hwndRename;
	g_hwndRename = NULL;	// before anything can send a kill focus again
	if (keep)
	{
		char text[256] = "";
		GetWindowTextA(edit, text, sizeof(text));
		Layers::Rename(g_renameIndex, text);
	}
	g_renameIndex = -1;
	DestroyWindow(edit);
	SetFocus(g_hwndMain);
	WndLevel_Refresh();
}

static LRESULT CALLBACK Level_RenameProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
	switch (msg)
	{
	case WM_GETDLGCODE:
		return DLGC_WANTALLKEYS;
	case WM_KEYDOWN:
		if (wParam == VK_RETURN || wParam == VK_ESCAPE)
		{
			Level_EndRename(wParam == VK_RETURN);
			return 0;
		}
		break;
	case WM_CHAR:
		if (wParam == '\r' || wParam == 27)
			return 0;	// no beep
		break;
	case WM_KILLFOCUS:
		if (g_hwndRename == wnd)
			Level_EndRename(true);
		break;
	case WM_NCDESTROY:
		RemoveWindowSubclass(wnd, Level_RenameProc, id);
		break;
	}
	return DefSubclassProc(wnd, msg, wParam, lParam);
}

static void Level_BeginRename(HWND wnd, int index)
{
	Level_EndRename(true);
	if (index < 0 || index >= (int)Layers::list.size())
		return;
	RECT name = Level_NameRect(Level_RowRect(wnd, index));
	name.left -= 4;
	g_renameIndex = index;
	g_hwndRenameOwner = wnd;
	g_hwndRename = CreateWindowExA(0, "EDIT", Layers::list[index].name.c_str(),
		WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, name.left, name.top, name.right - name.left, name.bottom - name.top + 2,
		wnd, NULL, g_qeglobals.d_hInstance, NULL);
	SendMessage(g_hwndRename, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
	SetWindowSubclass(g_hwndRename, Level_RenameProc, 1, 0);
	SendMessage(g_hwndRename, EM_SETSEL, 0, -1);
	SetFocus(g_hwndRename);
}

/*
========================================================================

ACTIONS

========================================================================
*/

static void Level_Button(HWND wnd, int b)
{
	if (!Level_ButtonOn(b))
		return;
	switch (b)
	{
	case LBTN_ADD:
		g_levelSel = Layers::Add(Layers::NewName());
		Level_ClampScroll(wnd);
		WndLevel_Refresh();
		Level_BeginRename(wnd, g_levelSel);
		return;
	case LBTN_REMOVE:
	{
		const Layers::Layer &l = Layers::list[g_levelSel];
		int n = Layers::Count(l.id);
		if (n)
		{
			std::string q = "Delete layer \"" + l.name + "\"?\n\nIts " + std::to_string(n) +
				(n == 1 ? " object moves" : " objects move") + " to the Default Layer.";
			if (Theme::Message(g_hwndMain, q.c_str(), "eQuaked", MB_YESNO | MB_ICONQUESTION) != IDYES)
				return;
		}
		Layers::Remove(g_levelSel);
		g_levelSel = min(g_levelSel, (int)Layers::list.size() - 1);
		break;
	}
	case LBTN_UP:
		Layers::Move(g_levelSel, -1);
		g_levelSel--;
		break;
	case LBTN_DOWN:
		Layers::Move(g_levelSel, 1);
		g_levelSel++;
		break;
	}
	WndLevel_Refresh();
}

enum { LMENU_ACTIVE = 1, LMENU_MOVEHERE, LMENU_HIDE, LMENU_RENAME, LMENU_DELETE };

static void Level_RowMenu(HWND wnd, int i, POINT screen)
{
	const Layers::Layer &l = Layers::list[i];
	auto on = [](bool b) { return (UINT)(MF_STRING | (b ? MF_ENABLED : MF_GRAYED)); };
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, on(l.id != Layers::active), LMENU_ACTIVE, "Make Active");
	AppendMenuA(menu, on(Selection::HasBrushes()), LMENU_MOVEHERE, "Move Selection Here");
	AppendMenuA(menu, MF_STRING, LMENU_HIDE, l.hidden ? "Show" : "Hide");
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(menu, MF_STRING, LMENU_RENAME, "Rename");
	AppendMenuA(menu, on(i > 0), LMENU_DELETE, "Delete");
	int cmd = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, screen.x, screen.y, 0, wnd, NULL);
	DestroyMenu(menu);
	switch (cmd)
	{
	case LMENU_ACTIVE:		Layers::SetActive(i); break;
	case LMENU_MOVEHERE:	Layers::MoveSelectionTo(i); break;
	case LMENU_HIDE:		Layers::SetHidden(i, !Layers::list[i].hidden); break;
	case LMENU_RENAME:		Level_BeginRename(wnd, i); return;
	case LMENU_DELETE:		Level_Button(wnd, LBTN_REMOVE); return;
	}
	WndLevel_Refresh();
}

static void Level_Click(HWND wnd, POINT p, bool dbl)
{
	for (int b = 0; b < LBTN_COUNT; b++)
	{
		RECT r = Level_ButtonRect(wnd, b);
		if (PtInRect(&r, p))
		{
			Level_Button(wnd, b);
			return;
		}
	}

	int i = Level_RowAt(wnd, p);
	if (i < 0)
		return;
	RECT row = Level_RowRect(wnd, i);
	RECT radio = Level_RadioRect(row), eye = Level_EyeRect(row);
	InflateRect(&radio, 4, 4);
	if (PtInRect(&eye, p))
		Layers::SetHidden(i, !Layers::list[i].hidden);
	else if (PtInRect(&radio, p))
		Layers::SetActive(i);
	else if (dbl)
	{
		// double click a name to rename it, anywhere else in the row to make it active
		RECT name = Level_NameRect(row);
		if (PtInRect(&name, p))
		{
			g_levelSel = i;
			Level_BeginRename(wnd, i);
			return;
		}
		Layers::SetActive(i);
	}
	g_levelSel = i;
	WndLevel_Refresh();
}

/*
========================================================================

WINDOW

========================================================================
*/

static LRESULT CALLBACK Level_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		RECT c;
		GetClientRect(wnd, &c);
		// draw offscreen so rows don't flicker while the counts change
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, max(1, (int)c.right), max(1, (int)c.bottom));
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		Level_Paint(wnd, mem);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_SIZE:
		Level_EndRename(true);
		Level_ClampScroll(wnd);
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		bool renaming = g_hwndRename != NULL;
		Level_EndRename(true);
		if (!renaming || msg == WM_LBUTTONDOWN)
			Level_Click(wnd, p, msg == WM_LBUTTONDBLCLK);
		if (!g_hwndRename)
			SetFocus(g_hwndMain);	// hotkeys keep working
		return 0;
	}
	case WM_RBUTTONUP:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		Level_EndRename(true);
		int i = Level_RowAt(wnd, p);
		if (i < 0)
			return 0;
		g_levelSel = i;
		WndLevel_Refresh();
		ClientToScreen(wnd, &p);
		Level_RowMenu(wnd, i, p);
		return 0;
	}
	case WM_MOUSEWHEEL:
		Level_EndRename(true);
		g_levelScroll -= GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA * LEVEL_ROW;
		Level_ClampScroll(wnd);
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	case WM_CTLCOLOREDIT:
		SetTextColor((HDC)wParam, Theme::Text);
		SetBkColor((HDC)wParam, Theme::Field);
		return (LRESULT)Theme::Brush(Theme::Field);
	case WM_CLOSE:
		if (wnd == g_hwndLevelFloat)
		{
			DestroyWindow(wnd);
			return 0;
		}
		break;
	case WM_DESTROY:
		if (g_hwndRenameOwner == wnd)
			Level_EndRename(false);
		if (wnd == g_hwndLevelFloat)
			g_hwndLevelFloat = NULL;
		if (wnd == g_hwndLevel)
			g_hwndLevel = NULL;
		break;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

static void Level_Register()
{
	static bool done;
	if (done)
		return;
	done = true;
	WNDCLASSA wc = {};
	wc.style = CS_DBLCLKS;
	wc.lpfnWndProc = Level_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = LEVEL_CLASS;
	RegisterClassA(&wc);
}

/*
==================
WndLevel_Create
==================
*/
void WndLevel_Create()
{
	if (g_hwndLevel)
		return;
	Level_Register();
	g_hwndLevel = CreateWindowExA(WS_EX_CONTROLPARENT, LEVEL_CLASS, "Level",
		WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 100, 100,
		g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	if (Layers::list.empty())
		Layers::Reset();
}

/*
==================
WndLevel_ShowFloating
==================
*/
void WndLevel_ShowFloating()
{
	if (g_hwndLevelFloat)
	{
		ShowWindow(g_hwndLevelFloat, SW_SHOWNORMAL);
		SetForegroundWindow(g_hwndLevelFloat);
		return;
	}
	Level_Register();
	RECT m;
	GetWindowRect(g_hwndMain, &m);
	g_hwndLevelFloat = CreateWindowExA(WS_EX_TOOLWINDOW, LEVEL_CLASS, "Level",
		WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
		m.right - 340, m.top + 120, 300, 420, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	ShowWindow(g_hwndLevelFloat, SW_SHOWNORMAL);
}

/*
==================
WndLevel_Refresh
==================
*/
void WndLevel_Refresh()
{
	if (g_levelSel >= (int)Layers::list.size())
		g_levelSel = max(0, (int)Layers::list.size() - 1);
	if (g_hwndLevel && IsWindowVisible(g_hwndLevel))
		InvalidateRect(g_hwndLevel, NULL, FALSE);
	if (g_hwndLevelFloat)
		InvalidateRect(g_hwndLevelFloat, NULL, FALSE);
}

/*
==================
WndLevel_AddToLayerMenu

"Add to layer" for the right-click menus: every layer, then a new one
==================
*/
void WndLevel_AddToLayerMenu(HMENU menu, UINT flags)
{
	HMENU sub = CreatePopupMenu();
	for (int i = 0; i < (int)Layers::list.size() && i < CTX_LAYER_NEW - CTX_LAYER_FIRST; i++)
	{
		const Layers::Layer &l = Layers::list[i];
		std::string name = l.name;
		for (size_t at = name.find('&'); at != std::string::npos; at = name.find('&', at + 2))
			name.insert(at, "&");	// a lone & would underline the next letter
		AppendMenuA(sub, MF_STRING, CTX_LAYER_FIRST + i, name.c_str());
	}
	AppendMenuA(sub, MF_SEPARATOR, 0, NULL);
	AppendMenuA(sub, MF_STRING, CTX_LAYER_NEW, "New Layer...");
	AppendMenuA(menu, MF_POPUP | flags, (UINT_PTR)sub, "Add to Layer");
}

bool WndLevel_MenuCommand(int cmd)
{
	if (cmd == CTX_LAYER_NEW)
	{
		int i = Layers::Add(Layers::NewName());
		Layers::MoveSelectionTo(i);
		g_levelSel = i;
		WndLevel_Refresh();
		// name it right away where the list can be seen
		HWND wnd = g_hwndLevelFloat ? g_hwndLevelFloat : (g_hwndLevel && IsWindowVisible(g_hwndLevel) ? g_hwndLevel : NULL);
		if (wnd)
			Level_BeginRename(wnd, i);
		return true;
	}
	if (cmd >= CTX_LAYER_FIRST && cmd < CTX_LAYER_NEW)
	{
		Layers::MoveSelectionTo(cmd - CTX_LAYER_FIRST);
		return true;
	}
	return false;
}
