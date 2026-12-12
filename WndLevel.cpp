//==============================
//	WndLevel.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "select.h"
#include "Layers.h"
#include "WndLevel.h"
#include "Theme.h"
#include "Window.h"
#include <vector>
#include <cmath>

HWND g_hwndLevel;
static HWND g_hwndLevelFloat;
static HWND g_hwndRename;		// the inline rename field, while it's open
static HWND g_hwndRenameOwner;
static int	g_renameIndex = -1;
static int	g_levelSel = 0;		// highlighted row
static int	g_levelScroll = 0;	// pixels scrolled off the top of the list

#define LEVEL_HEAD	24		// "Layers" heading
#define LEVEL_ROW	24
#define LEVEL_BAR	18		// + - up down buttons under the list, slim like TrenchBroom's
#define LEVEL_BTN	20
enum { LBTN_ADD, LBTN_REMOVE, LBTN_UP, LBTN_DOWN, LBTN_TOLAYER, LBTN_COUNT };


static const char *LEVEL_CLASS = "EqdLevelPanel";

/*
========================================================================

LAYOUT

========================================================================
*/

// only the docked side-panel copy draws its own "Layers" heading (it carries the fold
// triangle); the pane/floating copy already has "Layers" in its header
static int Level_Head(HWND wnd) { return wnd == g_hwndLevel ? LEVEL_HEAD : 0; }

static RECT Level_ListRect(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	const int head = Level_Head(wnd);
	RECT r = { c.left, c.top + head, c.right, max((int)c.top + head, (int)c.bottom - LEVEL_BAR) };
	return r;
}

static RECT Level_RowRect(HWND wnd, int i)
{
	RECT l = Level_ListRect(wnd);
	int top = l.top + i * LEVEL_ROW - g_levelScroll;
	RECT r = { l.left, top, l.right, top + LEVEL_ROW };
	return r;
}

// one line per layer: active dot, name and count, then omit, eye and freeze icons
static RECT Level_IconRect(const RECT &row, int slot)	// 0 rightmost
{
	int cy = (row.top + row.bottom) / 2;
	RECT r = { row.right - 30 - slot * 26, cy - 11, row.right - 6 - slot * 26, cy + 11 };
	return r;
}

static RECT Level_RadioRect(const RECT &row)
{
	int cy = (row.top + row.bottom) / 2;
	RECT r = { row.left + 8, cy - 6, row.left + 20, cy + 6 };
	return r;
}

static RECT Level_LockRect(const RECT &row) { return Level_IconRect(row, 0); }
static RECT Level_EyeRect(const RECT &row) { return Level_IconRect(row, 1); }
// TrenchBroom's circle: filled when the layer is left out of compiles
static RECT Level_OmitRect(const RECT &row) { return Level_IconRect(row, 2); }

static RECT Level_NameRect(const RECT &row)
{
	RECT r = { row.left + 26, row.top + 1, row.right - 88, row.bottom - 1 };
	return r;
}

static RECT Level_ButtonRect(HWND wnd, int b)
{
	RECT c;
	GetClientRect(wnd, &c);
	// the [+] sits right after the down arrow, a little apart
	int gap = b == LBTN_TOLAYER ? 6 : 0;
	RECT r = { c.left + 4 + gap + b * LEVEL_BTN, c.bottom - LEVEL_BAR, c.left + 4 + gap + (b + 1) * LEVEL_BTN, c.bottom };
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
	case LBTN_TOLAYER:	return Selection::HasBrushes() && g_levelSel >= 0 && g_levelSel < n;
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

/*
layer icons: drawn 4x with GDI into a bitmap, then averaged down, so the edges come
out smooth like the ImGui panels. sizes below are in screen pixels from the icon's middle
*/
#define LVL_SS 4
struct lvlPen_t { HDC dc; float ox, oy; };

static POINT Lvl_P(const lvlPen_t &p, float x, float y)
{
	POINT pt = { (LONG)lroundf(p.ox + x * LVL_SS), (LONG)lroundf(p.oy + y * LVL_SS) };
	return pt;
}

static void Lvl_Line(const lvlPen_t &p, const POINT *pts, int n, COLORREF ink, float width)
{
	LOGBRUSH lb = { BS_SOLID, ink, 0 };
	int w = (int)lroundf(width * LVL_SS);
	HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND, w > 1 ? w : 1, &lb, 0, NULL);
	HGDIOBJ old = SelectObject(p.dc, pen);
	Polyline(p.dc, pts, n);
	SelectObject(p.dc, old);
	DeleteObject(pen);
}

// filled round rect (rad 0..) or disc (rad = half the size)
static void Lvl_Fill(const lvlPen_t &p, float l, float t, float r, float b, float rad, COLORREF ink)
{
	HBRUSH br = CreateSolidBrush(ink);
	HGDIOBJ oldPen = SelectObject(p.dc, GetStockObject(NULL_PEN));
	HGDIOBJ oldBr = SelectObject(p.dc, br);
	POINT a = Lvl_P(p, l, t), z = Lvl_P(p, r, b);
	int d = (int)lroundf(rad * 2 * LVL_SS);
	RoundRect(p.dc, a.x, a.y, z.x + 1, z.y + 1, d, d);	// a null pen leaves out the right and bottom edge
	SelectObject(p.dc, oldBr);
	SelectObject(p.dc, oldPen);
	DeleteObject(br);
}

static void Lvl_Disc(const lvlPen_t &p, float x, float y, float rad, COLORREF ink)
{
	Lvl_Fill(p, x - rad, y - rad, x + rad, y + rad, rad, ink);
}

// top half of a circle, as a polyline (for the padlock's shackle)
static void Lvl_Arch(const lvlPen_t &p, float cx, float cy, float rad, float legL, float legR, COLORREF ink, float width)
{
	POINT pts[19];
	int n = 0;
	pts[n++] = Lvl_P(p, cx - rad, cy + legL);
	for (int i = 0; i <= 16; i++)
	{
		float a = 3.14159265f * (1.0f + i / 16.0f);	// left, over the top, to the right
		pts[n++] = Lvl_P(p, cx + rad * cosf(a), cy + rad * sinf(a));
	}
	pts[n++] = Lvl_P(p, cx + rad, cy + legR);
	Lvl_Line(p, pts, n, ink, width);
}

template<class F> static void Level_SmoothIcon(HDC dc, const RECT &r, COLORREF bg, F draw)
{
	const int w = r.right - r.left, h = r.bottom - r.top;
	if (w <= 0 || h <= 0)
		return;
	const int W = w * LVL_SS, H = h * LVL_SS;
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = W;
	bi.bmiHeader.biHeight = -H;	// top down
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	bi.bmiHeader.biCompression = BI_RGB;
	void *bits = nullptr;
	HDC mem = CreateCompatibleDC(dc);
	HBITMAP bmp = mem ? CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
	if (!bmp || !bits)
	{
		if (bmp) DeleteObject(bmp);
		if (mem) DeleteDC(mem);
		return;
	}
	HGDIOBJ oldBmp = SelectObject(mem, bmp);
	RECT all = { 0, 0, W, H };
	HBRUSH bgBr = CreateSolidBrush(bg);
	FillRect(mem, &all, bgBr);
	DeleteObject(bgBr);
	lvlPen_t p = { mem, W * 0.5f, H * 0.5f };
	draw(p);
	GdiFlush();

	std::vector<DWORD> out((size_t)w * h);
	const DWORD *in = (const DWORD *)bits;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			unsigned rs = 0, gs = 0, bs = 0;
			for (int sy = 0; sy < LVL_SS; sy++)
			{
				const DWORD *row = in + (size_t)(y * LVL_SS + sy) * W + x * LVL_SS;
				for (int sx = 0; sx < LVL_SS; sx++)
				{
					rs += (row[sx] >> 16) & 255;
					gs += (row[sx] >> 8) & 255;
					bs += row[sx] & 255;
				}
			}
			const unsigned n = LVL_SS * LVL_SS;
			out[(size_t)y * w + x] = ((rs / n) << 16) | ((gs / n) << 8) | (bs / n);
		}
	BITMAPINFO bo = bi;
	bo.bmiHeader.biWidth = w;
	bo.bmiHeader.biHeight = -h;
	SetDIBitsToDevice(dc, r.left, r.top, w, h, 0, 0, 0, h, out.data(), &bo, DIB_RGB_COLORS);

	SelectObject(mem, oldBmp);
	DeleteObject(bmp);
	DeleteDC(mem);
}

// eye: an almond with a round pupil; a closed lid with lashes when the layer is hidden
static void Level_DrawEye(HDC dc, const RECT &r, bool open, COLORREF bg)
{
	COLORREF ink = open ? Theme::Text : RGB(110, 112, 114);
	Level_SmoothIcon(dc, r, bg, [&](const lvlPen_t &p) {
		const float hw = 8.0f, hh = 5.0f;	// half width, lid height
		POINT upper[17], lower[17];
		for (int i = 0; i < 17; i++)
		{
			float t = -1.0f + i / 8.0f;	// -1..1 across the eye
			float dy = hh * (1.0f - t * t);
			upper[i] = Lvl_P(p, t * hw, -dy);
			lower[i] = Lvl_P(p, t * hw, dy);
		}
		if (open)
		{
			Lvl_Line(p, upper, 17, ink, 1.5f);
			Lvl_Line(p, lower, 17, ink, 1.5f);
			Lvl_Disc(p, 0, 0, 2.75f, ink);
		}
		else
		{
			// the closed lid: the lower curve, a little higher, with three lashes under it
			for (int i = 0; i < 17; i++)
			{
				float t = -1.0f + i / 8.0f;
				lower[i] = Lvl_P(p, t * hw, -1.5f + hh * 0.7f * (1.0f - t * t));
			}
			Lvl_Line(p, lower, 17, ink, 1.5f);
			const float lt[3] = { -0.55f, 0.0f, 0.55f };
			for (float tt : lt)
			{
				float y = -1.5f + hh * 0.7f * (1.0f - tt * tt);
				POINT lash[2] = { Lvl_P(p, tt * hw, y), Lvl_P(p, tt * hw * 1.3f, y + 2.5f) };
				Lvl_Line(p, lash, 2, ink, 1.25f);
			}
		}
	});
}

// padlock: rounded body with a keyhole; shackle closed when frozen, lifted open when not
static void Level_DrawLock(HDC dc, const RECT &r, bool locked, COLORREF bg)
{
	COLORREF ink = locked ? Theme::Accent : RGB(150, 152, 154);
	Level_SmoothIcon(dc, r, bg, [&](const lvlPen_t &p) {
		const float rad = 3.5f;
		if (locked)
			Lvl_Arch(p, 0, -3.0f, rad, 3.5f, 3.5f, ink, 1.75f);
		else
			Lvl_Arch(p, 0, -5.0f, rad, 1.5f, 5.5f, ink, 1.75f);	// left leg free, right one still in the body
		Lvl_Fill(p, -6.0f, 0.0f, 6.0f, 7.5f, 1.75f, ink);
		Lvl_Disc(p, 0, 3.0f, 1.25f, bg);	// keyhole
		Lvl_Fill(p, -0.6f, 3.0f, 0.6f, 5.5f, 0.0f, bg);
	});
}

// TrenchBroom's circle: an open ring, filled when the layer is left out of compiles
static void Level_DrawOmit(HDC dc, const RECT &r, bool omit, COLORREF bg)
{
	COLORREF ink = omit ? Theme::Accent : RGB(150, 152, 154);
	Level_SmoothIcon(dc, r, bg, [&](const lvlPen_t &p) {
		Lvl_Disc(p, 0, 0, 6.0f, ink);
		if (!omit)
			Lvl_Disc(p, 0, 0, 4.5f, bg);
	});
}

static void Level_DrawButton(HDC dc, const RECT &r, int b, bool on)
{
	COLORREF ink = on ? Theme::Text : RGB(110, 112, 114);
	int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
	RECT bar;
	switch (b)
	{
	case LBTN_ADD:
		bar = { cx - 4, cy - 1, cx + 5, cy + 1 }; Theme::Fill(dc, bar, ink);
		bar = { cx - 1, cy - 4, cx + 1, cy + 5 }; Theme::Fill(dc, bar, ink);
		break;
	case LBTN_REMOVE:
		bar = { cx - 4, cy - 1, cx + 5, cy + 1 }; Theme::Fill(dc, bar, ink);
		break;
	case LBTN_TOLAYER:
	{
		// [+]: a small box with a plus in it
		RECT box = { cx - 6, cy - 6, cx + 7, cy + 7 };
		Theme::Frame(dc, box, ink);
		bar = { cx - 3, cy, cx + 4, cy + 1 }; Theme::Fill(dc, bar, ink);
		bar = { cx, cy - 3, cx + 1, cy + 4 }; Theme::Fill(dc, bar, ink);
		break;
	}
	default:
	{
		POINT tri[3];
		if (b == LBTN_UP)
		{
			tri[0] = { cx - 4, cy + 2 }; tri[1] = { cx + 4, cy + 2 }; tri[2] = { cx, cy - 2 };
		}
		else
		{
			tri[0] = { cx - 4, cy - 2 }; tri[1] = { cx + 4, cy - 2 }; tri[2] = { cx, cy + 2 };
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

	// fold triangle (docked only): pointing down when open, right when folded
	bool docked = wnd == g_hwndLevel;
	bool folded = docked && WndMain_LayersFolded();
	RECT head = { c.left + (docked ? 26 : 10), c.top, c.right, c.top + LEVEL_HEAD };
	if (docked)
	{
		int tx = c.left + 13, ty = c.top + LEVEL_HEAD / 2;
		POINT tri[3];
		if (folded)
		{
			tri[0] = { tx - 3, ty - 5 }; tri[1] = { tx + 3, ty }; tri[2] = { tx - 3, ty + 5 };
		}
		else
		{
			tri[0] = { tx - 5, ty - 2 }; tri[1] = { tx + 5, ty - 2 }; tri[2] = { tx, ty + 4 };
		}
		HPEN pen = CreatePen(PS_SOLID, 1, Theme::Text);
		HGDIOBJ oldPen = SelectObject(dc, pen), oldBrush = SelectObject(dc, Theme::Brush(Theme::Text));
		Polygon(dc, tri, 3);
		SelectObject(dc, oldBrush);
		SelectObject(dc, oldPen);
		DeleteObject(pen);
	}
	SetTextColor(dc, Theme::Text);
	if (docked)
		DrawText(dc, "Layers", -1, &head, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	if (folded)
	{
		SelectObject(dc, oldFont);
		return;
	}

	RECT list = Level_ListRect(wnd);
	Theme::Fill(dc, list, Theme::Field);
	std::vector<int> counts = Layers::CountAll();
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

		// active layer: orange dot, the others a dim one
		RECT radio = Level_RadioRect(row);
		bool act = l.id == Layers::active;
		RECT dot = { radio.left + 2, radio.top + 2, radio.right - 2, radio.bottom - 2 };
		const COLORREF rowBg = i == g_levelSel ? Theme::Button : Theme::Field;
		Theme::RoundFill(dc, dot, (dot.right - dot.left) / 2, act ? Theme::Accent : RGB(105, 107, 109), rowBg);	// smooth edges

		COLORREF ink = (l.hidden || l.locked) ? RGB(130, 132, 134) : Theme::Text;
		RECT name = Level_NameRect(row);
		SelectObject(dc, Theme::UIFont());
		SetTextColor(dc, ink);
		RECT measured = name;
		DrawTextA(dc, l.name.c_str(), -1, &measured, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_CALCRECT);
		int countW = 44;
		if (measured.right > name.right - countW)
			measured.right = name.right - countW;
		RECT nameDraw = { name.left, name.top, measured.right, name.bottom };
		DrawTextA(dc, l.name.c_str(), -1, &nameDraw, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

		std::string count = std::to_string(i < (int)counts.size() ? counts[i] : 0);
		RECT sub = { measured.right + 8, name.top, name.right, name.bottom };
		SetTextColor(dc, RGB(140, 142, 144));
		DrawTextA(dc, count.c_str(), -1, &sub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

		Level_DrawEye(dc, Level_EyeRect(row), !l.hidden, rowBg);
		Level_DrawLock(dc, Level_LockRect(row), l.locked, rowBg);
		if (i > 0)	// the default layer always compiles
			Level_DrawOmit(dc, Level_OmitRect(row), l.omit, rowBg);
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

// the selected part of the rename box, drawn again in orange with white text
static void Level_RenameSelection(HWND wnd)
{
	DWORD a = 0, b = 0;
	SendMessage(wnd, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
	char text[256];
	int len = GetWindowTextA(wnd, text, sizeof(text));
	if (a >= b || len <= 0)
		return;
	b = min((int)b, len);
	HDC dc = GetDC(wnd);
	HGDIOBJ old = SelectObject(dc, (HFONT)SendMessage(wnd, WM_GETFONT, 0, 0));
	auto xOf = [&](int c) -> int {
		if (c < len)
			return (short)LOWORD(SendMessage(wnd, EM_POSFROMCHAR, c, 0));
		SIZE sz;	// past the last letter: its left edge plus its width
		GetTextExtentPoint32A(dc, text + len - 1, 1, &sz);
		return (short)LOWORD(SendMessage(wnd, EM_POSFROMCHAR, len - 1, 0)) + sz.cx;
	};
	RECT cr;
	GetClientRect(wnd, &cr);
	TEXTMETRICA tm;
	GetTextMetricsA(dc, &tm);
	// just the text line, where the edit draws (and later clears) its own selection; below it nothing
	// would paint the orange away again
	const int top = (short)HIWORD(SendMessage(wnd, EM_POSFROMCHAR, 0, 0));
	RECT sel = { xOf((int)a), top, xOf((int)b), top + tm.tmHeight };
	IntersectRect(&sel, &sel, &cr);
	HideCaret(wnd);
	Theme::Fill(dc, sel, Theme::Accent);
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, RGB(255, 255, 255));
	IntersectClipRect(dc, sel.left, sel.top, sel.right, sel.bottom);
	TextOutA(dc, sel.left, top, text + a, (int)(b - a));
	ShowCaret(wnd);
	SelectObject(dc, old);
	ReleaseDC(wnd, dc);
}

static LRESULT CALLBACK Level_RenameProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
{
	switch (msg)
	{
	case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK: case WM_MOUSEMOVE: case WM_KEYUP: case WM_CHAR:
	case EM_SETSEL: case WM_SETFOCUS:
	{	// the edit draws selection changes straight away, in blue: draw ours over it after each
		if (msg == WM_CHAR && (wParam == '\r' || wParam == 27))
			return 0;	// no beep
		LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
		if (msg != WM_MOUSEMOVE || (wParam & MK_LBUTTON))
			Level_RenameSelection(wnd);
		return r;
	}
	case WM_GETDLGCODE:
		return DLGC_WANTALLKEYS;
	case WM_KEYDOWN:
		if (wParam == VK_RETURN || wParam == VK_ESCAPE)
		{
			Level_EndRename(wParam == VK_RETURN);
			return 0;
		}
		{
			LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
			Level_RenameSelection(wnd);	// Shift+arrows, Ctrl+A
			return r;
		}
	case WM_PAINT:
	{	// the edit paints its selection in the system's blue: paint it over in orange
		LRESULT r = DefSubclassProc(wnd, msg, wParam, lParam);
		Level_RenameSelection(wnd);
		return r;
	}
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
			if (Theme::Message(g_hwndMain, q.c_str(), "SlipgateEd", MB_YESNO | MB_ICONQUESTION) != IDYES)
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
	case LBTN_TOLAYER:
		Layers::MoveSelectionTo(g_levelSel);
		break;
	}
	WndLevel_Refresh();
}

enum { LMENU_ACTIVE = 1, LMENU_SELECT, LMENU_MOVEHERE, LMENU_HIDE, LMENU_FREEZE, LMENU_OMIT, LMENU_RENAME, LMENU_DELETE };

static void Level_RowMenu(HWND wnd, int i, POINT screen)
{
	const Layers::Layer &l = Layers::list[i];
	auto on = [](bool b) { return (UINT)(MF_STRING | (b ? MF_ENABLED : MF_GRAYED)); };
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, on(l.id != Layers::active), LMENU_ACTIVE, "Make Active");
	AppendMenuA(menu, on(!l.hidden && !l.locked), LMENU_SELECT, "Select Objects");
	AppendMenuA(menu, on(Selection::HasBrushes()), LMENU_MOVEHERE, "Move Selection Here");
	AppendMenuA(menu, MF_SEPARATOR, 0, NULL);
	AppendMenuA(menu, MF_STRING, LMENU_HIDE, l.hidden ? "Show" : "Hide");
	AppendMenuA(menu, MF_STRING | (l.locked ? MF_CHECKED : 0), LMENU_FREEZE, "Freeze");
	AppendMenuA(menu, on(i > 0) | (l.omit ? MF_CHECKED : 0), LMENU_OMIT, "Omit Layer from Compile");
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
	case LMENU_OMIT:		Layers::SetOmit(i, !Layers::list[i].omit); break;
	case LMENU_SELECT:		Layers::SelectObjects(i); break;
	case LMENU_FREEZE:		Layers::SetLocked(i, !Layers::list[i].locked); break;
	case LMENU_RENAME:		Level_BeginRename(wnd, i); return;
	case LMENU_DELETE:		Level_Button(wnd, LBTN_REMOVE); return;
	}
	WndLevel_Refresh();
}

static void Level_Click(HWND wnd, POINT p, bool dbl)
{
	if (wnd == g_hwndLevel && p.y < LEVEL_HEAD)
	{
		WndMain_FoldLayers(!WndMain_LayersFolded());	// the heading folds the list
		return;
	}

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
	RECT radio = Level_RadioRect(row), eye = Level_EyeRect(row), omit = Level_OmitRect(row), lock = Level_LockRect(row);
	InflateRect(&radio, 4, 4);
	if (PtInRect(&lock, p))
		Layers::SetLocked(i, !Layers::list[i].locked);
	else if (i > 0 && PtInRect(&omit, p))
		Layers::SetOmit(i, !Layers::list[i].omit);
	else if (PtInRect(&eye, p))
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

TOOLTIPS

one tool covers the whole panel; its text depends on what's under the mouse

========================================================================
*/

enum { LTIP_NONE, LTIP_ACTIVE, LTIP_OMIT, LTIP_EYE, LTIP_LOCK, LTIP_ADD, LTIP_REMOVE, LTIP_UP, LTIP_DOWN, LTIP_TOLAYER };

static int Level_TipAt(HWND wnd, POINT p)
{
	for (int b = 0; b < LBTN_COUNT; b++)
	{
		RECT r = Level_ButtonRect(wnd, b);
		if (PtInRect(&r, p))
			return LTIP_ADD + b;
	}
	int i = Level_RowAt(wnd, p);
	if (i < 0)
		return LTIP_NONE;
	RECT row = Level_RowRect(wnd, i);
	RECT radio = Level_RadioRect(row), eye = Level_EyeRect(row), omit = Level_OmitRect(row), lock = Level_LockRect(row);
	InflateRect(&radio, 4, 4);
	if (PtInRect(&lock, p))		return LTIP_LOCK;
	if (PtInRect(&radio, p))	return LTIP_ACTIVE;
	if (i > 0 && PtInRect(&omit, p))	return LTIP_OMIT;
	if (PtInRect(&eye, p))		return LTIP_EYE;
	return LTIP_NONE;
}

static const char *Level_TipText(int tip)
{
	switch (tip)
	{
	case LTIP_ACTIVE:	return "Active layer: new brushes go here";
	case LTIP_OMIT:		return "Omit layer from compile";
	case LTIP_EYE:		return "Show or hide layer";
	case LTIP_ADD:		return "Add layer";
	case LTIP_REMOVE:	return "Delete layer";
	case LTIP_UP:		return "Move layer up";
	case LTIP_DOWN:		return "Move layer down";
	case LTIP_LOCK:		return "Freeze layer: drawn darker, can't be selected";
	case LTIP_TOLAYER:	return "Move the selection to the highlighted layer";
	}
	return NULL;
}

static void Level_CreateTip(HWND wnd)
{
	HWND tip = CreateWindowExA(WS_EX_TOPMOST, TOOLTIPS_CLASSA, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, wnd, NULL, g_qeglobals.d_hInstance, NULL);
	TOOLINFOA ti = { sizeof(ti) };
	ti.uFlags = TTF_SUBCLASS;
	ti.hwnd = wnd;
	ti.uId = 1;
	ti.lpszText = LPSTR_TEXTCALLBACKA;
	GetClientRect(wnd, &ti.rect);
	SendMessageA(tip, TTM_ADDTOOLA, 0, (LPARAM)&ti);
	SetWindowLongPtr(wnd, GWLP_USERDATA, (LONG_PTR)tip);
}

static void Level_TipResize(HWND wnd)
{
	HWND tip = (HWND)GetWindowLongPtr(wnd, GWLP_USERDATA);
	if (!tip)
		return;
	TOOLINFOA ti = { sizeof(ti) };
	ti.hwnd = wnd;
	ti.uId = 1;
	GetClientRect(wnd, &ti.rect);
	SendMessageA(tip, TTM_NEWTOOLRECTA, 0, (LPARAM)&ti);
}

/*
========================================================================

WINDOW

========================================================================
*/

static LRESULT CALLBACK Level_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	static int hotTip = LTIP_NONE;
	switch (msg)
	{
	case WM_CREATE:
		Level_CreateTip(wnd);
		return 0;
	case WM_MOUSEMOVE:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		int tip = Level_TipAt(wnd, p);
		if (tip != hotTip)
		{
			hotTip = tip;
			HWND tipWnd = (HWND)GetWindowLongPtr(wnd, GWLP_USERDATA);
			if (tipWnd)
				SendMessage(tipWnd, TTM_POP, 0, 0);	// show the new text on the next hover
		}
		return 0;
	}
	case WM_NOTIFY:
	{
		NMHDR *nm = (NMHDR*)lParam;
		if (nm->code == TTN_GETDISPINFOA)
		{
			POINT p;
			GetCursorPos(&p);
			ScreenToClient(wnd, &p);
			const char *text = Level_TipText(Level_TipAt(wnd, p));
			((NMTTDISPINFOA*)lParam)->lpszText = (LPSTR)(text ? text : "");
			return 0;
		}
		break;
	}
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
		Level_TipResize(wnd);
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
	{
		const COLORREF bg = Theme::Field;
		SetTextColor((HDC)wParam, Theme::Text);
		SetBkColor((HDC)wParam, bg);
		return (LRESULT)Theme::Brush(bg);
	}
	case WM_MOVING:
		if (wnd == g_hwndLevelFloat && !(GetWindowLong(wnd, GWL_STYLE) & WS_CHILD))
			WndMain_SnapFloating(wnd, (RECT*)lParam, 0);
		return TRUE;
	case WM_SIZING:
		if (wnd == g_hwndLevelFloat && !(GetWindowLong(wnd, GWL_STYLE) & WS_CHILD))
			WndMain_SnapFloating(wnd, (RECT*)lParam, (int)wParam);
		return TRUE;
	case WM_NCRBUTTONUP:
		if (WndMain_CaptionMenu(wnd, wParam, lParam))
			return 0;
		break;
	case WM_CONTEXTMENU:
		if (wnd == g_hwndLevelFloat && WndMain_FrameContextMenu(wnd, lParam))
			return 0;
		break;
	case WM_NCHITTEST:
		if (wnd == g_hwndLevelFloat)
			if (int hit = WndMain_FloatHitTest(wnd, lParam))
				return hit;
		break;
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
		{
			if (!(GetWindowLong(wnd, GWL_STYLE) & WS_CHILD))
			{
				RECT rc;
				GetWindowRect(wnd, &rc);
				Sys_RegistrySaveInfo("LevelFloatPos", &rc, sizeof(rc));	// where it floats next time
			}
			g_hwndLevelFloat = NULL;
		}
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
		if (IsWindowVisible(g_hwndLevelFloat) && !IsIconic(g_hwndLevelFloat))
		{
			SendMessage(g_hwndLevelFloat, WM_CLOSE, 0, 0);	// L again closes it, like the other panels
			return;
		}
		ShowWindow(g_hwndLevelFloat, SW_SHOWNORMAL);
		SetForegroundWindow(g_hwndLevelFloat);
		return;
	}
	Level_Register();
	RECT m, rc;
	GetWindowRect(g_hwndMain, &m);
	long size = sizeof(rc);
	bool saved = Sys_RegistryLoadInfo("LevelFloatPos", &rc, &size) && size == sizeof(rc) && MonitorFromRect(&rc, MONITOR_DEFAULTTONULL)
		&& rc.right - rc.left >= 100 && rc.bottom - rc.top >= 80;
	if (!saved)
		rc = { m.right - 340, m.top + 120, m.right - 40, m.top + 540 };
	// same frame as the other floating panels (a tool window gets the small red-filled close box)
	g_hwndLevelFloat = CreateWindowExA(QE3_FLOAT_EXSTYLE | WS_EX_CONTROLPARENT, LEVEL_CLASS, "Level",
		QE3_FLOAT_STYLE,
		rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	Window::DarkTitleBar(g_hwndLevelFloat);	// dark caption like the other panels
	ShowWindow(g_hwndLevelFloat, SW_SHOWNORMAL);
}

HWND WndLevel_FloatHwnd() { return g_hwndLevelFloat; }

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
